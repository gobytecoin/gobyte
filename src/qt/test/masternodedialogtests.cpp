// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/test/masternodedialogtests.h>

#include <evo/deterministicmns.h>
#include <evo/providertx.h>
#include <evo/providertx_service.h>
#include <evo/specialtx.h>
#include <interfaces/node.h>
#include <key_io.h>
#include <masternode/masternode-sync.h>
#include <messagesigner.h>
#include <net.h>
#include <netbase.h>
#include <qt/clientmodel.h>
#include <qt/masternodedialogs.h>
#include <qt/masternodelist.h>
#include <qt/masternodewidgets.h>
#include <qt/optionsmodel.h>
#include <qt/qvalidatedlineedit.h>
#include <qt/walletmodel.h>
#include <test/test_gobyte.h>
#include <txmempool.h>
#include <validation.h>
#include <validationinterface.h>
#include <wallet/wallet.h>

#include <QAction>
#include <QApplication>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTimer>

namespace {
const char* const PASSPHRASE = "test";

/** Answers all message boxes with "Yes" or "OK", or with "Cancel", and collects their texts */
class MessageBoxes : public QObject
{
public:
    QStringList texts;

    explicit MessageBoxes(bool cancel = false)
    {
        connect(&m_timer, &QTimer::timeout, this, [this, cancel] {
            QMessageBox* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            texts << box->text();
            QAbstractButton* button = box->button(cancel ? QMessageBox::Cancel : QMessageBox::Yes);
            if (!button) button = box->button(QMessageBox::Ok);
            button->click();
        });
        m_timer.start(10);
    }

private:
    QTimer m_timer;
};

struct TestMasternode {
    uint256 pro_tx_hash;
    CKey owner_key;
    CBLSSecretKey operator_key;
    CKeyID payout;
};

QString ToQString(const CTxDestination& dest)
{
    return QString::fromStdString(EncodeDestination(dest));
}

QString ToQString(const CBLSSecretKey& key)
{
    return QString::fromStdString(key.ToString());
}
} // namespace

/** A chain with masternodes, and an encrypted wallet with coins on one address */
struct MasternodeDialogTestSetup {
    TestChainDIP3Setup chain;
    std::shared_ptr<CWallet> wallet;
    std::unique_ptr<interfaces::Node> node;
    std::unique_ptr<OptionsModel> options_model;
    std::unique_ptr<ClientModel> client_model;
    std::unique_ptr<WalletModel> wallet_model;
    CKeyID funds;

    TestMasternode banned;  //!< Has a new operator key, so it can be brought back
    TestMasternode revoked; //!< Has no operator key
    TestMasternode enabled; //!< Has a reward for the operator

    MasternodeDialogTestSetup()
    {
        funds = chain.coinbaseKey.GetPubKey().GetID();
        // A database in memory can't be encrypted, so this one is in the temporary folder of the test
        const WalletLocation location("masternodes");
        wallet = std::make_shared<CWallet>(location, WalletDatabase::Create(location.GetPath()));
        AddWallet(wallet);
        bool first_run;
        wallet->LoadWallet(first_run);
        {
            LOCK(wallet->cs_wallet);
            wallet->SetAddressBook(funds, "", "receive");
            wallet->AddKeyPubKey(chain.coinbaseKey, chain.coinbaseKey.GetPubKey());
        }
        {
            LOCK(cs_main);
            WalletRescanReserver reserver(wallet.get());
            reserver.reserve();
            wallet->ScanForWalletTransactions(chainActive.Genesis(), nullptr, reserver, true);
        }
        wallet->SetBroadcastTransactions(true);
        payTxFee = CFeeRate(10000);
        RegisterValidationInterface(wallet.get());

        banned = Register(1, 0);
        revoked = Register(2, 0);
        enabled = Register(3, 500);
        Revoke(revoked);
        ChangeOperatorKey(banned);

        node = interfaces::MakeNode();
        options_model.reset(new OptionsModel(*node));
        client_model.reset(new ClientModel(*node, options_model.get()));
        wallet_model.reset(new WalletModel(std::move(node->getWallets()[0]), *node, options_model.get()));
    }

    ~MasternodeDialogTestSetup()
    {
        wallet_model.reset();
        client_model.reset();
        options_model.reset();
        SyncWithValidationInterfaceQueue();
        UnregisterValidationInterface(wallet.get());
        RemoveWallet(wallet);
        wallet->Flush(true);
        mempool.clear();
        masternodeSync.Reset(true, false);
        payTxFee = CFeeRate(0);
    }

    CKeyID NewKey(CKey& key)
    {
        key.MakeNewKey(true);
        LOCK(wallet->cs_wallet);
        wallet->AddKeyPubKey(key, key.GetPubKey());
        return key.GetPubKey().GetID();
    }

    void Mine(const std::vector<CMutableTransaction>& txs)
    {
        const int height = chainActive.Height();
        chain.CreateAndProcessBlock(txs, chain.coinbaseKey);
        QCOMPARE(chainActive.Height(), height + 1);
        deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
        SyncWithValidationInterfaceQueue();
        if (client_model) client_model->refreshMasternodeList();
    }

    void Fund(CMutableTransaction& tx)
    {
        ProviderTxError error;
        QVERIFY2(FundSpecialTx(*wallet, tx, funds, error), error.message.c_str());
    }

    void SignAndMine(CMutableTransaction& tx)
    {
        ProviderTxError error;
        QVERIFY2(SignSpecialTx(*wallet, tx, error), error.message.c_str());
        Mine({tx});
    }

    void Send(const CTxDestination& dest, CAmount amount)
    {
        CMutableTransaction tx;
        tx.vout.emplace_back(amount, GetScriptForDestination(dest));
        Fund(tx);
        SignAndMine(tx);
    }

    TestMasternode Register(int port, uint16_t operator_reward)
    {
        TestMasternode mn;
        CKey collateral_key, payout_key;
        mn.payout = NewKey(payout_key);
        mn.operator_key.MakeNewKey();

        CProRegTx payload;
        payload.addr = LookupNumeric("1.1.1.1", port);
        payload.keyIDOwner = payload.keyIDVoting = NewKey(mn.owner_key);
        payload.pubKeyOperator = mn.operator_key.GetPublicKey();
        payload.nOperatorReward = operator_reward;
        payload.scriptPayout = GetScriptForDestination(mn.payout);

        CMutableTransaction tx;
        tx.nVersion = 3;
        tx.nType = TRANSACTION_PROVIDER_REGISTER;
        const CTxOut collateral(1000 * COIN, GetScriptForDestination(NewKey(collateral_key)));
        tx.vout.push_back(collateral);
        SetTxPayload(tx, payload);
        Fund(tx);
        payload.inputsHash = CalcTxInputsHash(tx);
        payload.collateralOutpoint.n = std::find(tx.vout.begin(), tx.vout.end(), collateral) - tx.vout.begin();
        SetTxPayload(tx, payload);
        SignAndMine(tx);
        mn.pro_tx_hash = tx.GetHash();
        return mn;
    }

    void ChangeOperatorKey(TestMasternode& mn)
    {
        mn.operator_key.MakeNewKey();
        CProUpRegTx payload;
        payload.proTxHash = mn.pro_tx_hash;
        payload.pubKeyOperator = mn.operator_key.GetPublicKey();
        payload.keyIDVoting = mn.owner_key.GetPubKey().GetID();
        payload.scriptPayout = GetScriptForDestination(mn.payout);
        payload.vchSig.resize(65);

        CMutableTransaction tx;
        tx.nVersion = 3;
        tx.nType = TRANSACTION_PROVIDER_UPDATE_REGISTRAR;
        SetTxPayload(tx, payload);
        Fund(tx);
        payload.inputsHash = CalcTxInputsHash(tx);
        payload.vchSig.clear();
        QVERIFY(CHashSigner::SignHash(::SerializeHash(payload), mn.owner_key, payload.vchSig));
        SetTxPayload(tx, payload);
        SignAndMine(tx);
    }

    void Revoke(const TestMasternode& mn)
    {
        CProUpRevTx payload;
        payload.proTxHash = mn.pro_tx_hash;

        CMutableTransaction tx;
        tx.nVersion = 3;
        tx.nType = TRANSACTION_PROVIDER_UPDATE_REVOKE;
        SetTxPayload(tx, payload);
        Fund(tx);
        SignSpecialTxPayloadByHash(tx, payload, mn.operator_key);
        SetTxPayload(tx, payload);
        SignAndMine(tx);
    }

    /** Mine the transactions that were sent */
    void MineMempool()
    {
        std::vector<CMutableTransaction> txs;
        for (const TxMempoolInfo& info : mempool.infoAll()) {
            txs.emplace_back(*info.tx);
        }
        Mine(txs);
    }

    CDeterministicMNCPtr Get(const TestMasternode& mn) const
    {
        return deterministicMNManager->GetListAtChainTip().GetMN(mn.pro_tx_hash);
    }

    /** Dialog with valid values, which pays the fee from the address with the coins */
    std::unique_ptr<UpdateServiceDialog> MakeDialog(const TestMasternode& mn, const QString& address)
    {
        std::unique_ptr<UpdateServiceDialog> dialog(new UpdateServiceDialog(wallet_model.get(), Get(mn), "Node"));
        dialog->findChild<QLineEdit*>("serverAddress")->setText(address);
        dialog->findChild<QLineEdit*>("operatorKey")->setText(ToQString(mn.operator_key));
        SelectFeeSource(*dialog, funds);
        return dialog;
    }

    static void SelectFeeSource(UpdateServiceDialog& dialog, const CTxDestination& dest)
    {
        FeeSourcePicker* picker = dialog.findChild<FeeSourcePicker*>("feeSource");
        const int index = picker->findData(ToQString(dest));
        QVERIFY(index > 0);
        picker->setCurrentIndex(index);
    }
};

MasternodeDialogTests::MasternodeDialogTests() {}
MasternodeDialogTests::~MasternodeDialogTests() {}

void MasternodeDialogTests::initTestCase()
{
    m_setup.reset(new MasternodeDialogTestSetup());
    // The state after a revocation is the same as in the issue: banned, without a key and without an address
    QVERIFY(m_setup->Get(m_setup->revoked)->pdmnState->IsBanned());
    QVERIFY(!HasOperatorKey(*m_setup->Get(m_setup->revoked)));
    QVERIFY(m_setup->Get(m_setup->banned)->pdmnState->IsBanned());
    QVERIFY(HasOperatorKey(*m_setup->Get(m_setup->banned)));
    QVERIFY(!m_setup->Get(m_setup->enabled)->pdmnState->IsBanned());
}

void MasternodeDialogTests::cleanupTestCase()
{
    m_setup.reset();
}

void MasternodeDialogTests::operatorSecretValidation()
{
    OperatorSecretWidget widget;
    QVERIFY(!widget.isValid());

    CBLSSecretKey key, other_key, parsed;
    key.MakeNewKey();
    other_key.MakeNewKey();
    QLineEdit* edit = widget.findChild<QLineEdit*>();
    QCOMPARE(edit->echoMode(), QLineEdit::Password);
    edit->setText(ToQString(key));
    QVERIFY(widget.isValid());
    QVERIFY(widget.matches(key.GetPublicKey()));
    QVERIFY(!widget.matches(other_key.GetPublicKey()));
    QVERIFY(!widget.matches(CBLSPublicKey()));
    QVERIFY(widget.takeSecret(parsed));
    QVERIFY(parsed == key);
    QVERIFY(edit->text().isEmpty());
    QVERIFY(!edit->isUndoAvailable());
    QVERIFY(!widget.isValid());

    // The line of the configuration file, with spaces
    edit->setText(" masternodeblsprivkey=" + ToQString(key) + " ");
    QVERIFY(widget.matches(key.GetPublicKey()));

    for (const QString& text : {QString("not-a-secret"), QString(64, '0'), QString(64, 'x'), ToQString(key).mid(1), ToQString(key) + "00"}) {
        edit->setText(text);
        QVERIFY2(!widget.isValid(), qPrintable(text));
        QVERIFY(!widget.takeSecret(parsed));
        QVERIFY(edit->text().isEmpty());
    }
}

void MasternodeDialogTests::serviceRequestConstruction()
{
    MasternodeDialogTestSetup& s = *m_setup;
    ProviderUpdateServiceRequest request;
    QString error;

    // All current values are filled in
    UpdateServiceDialog dialog(s.wallet_model.get(), s.Get(s.enabled), "");
    QCOMPARE(dialog.windowTitle(), QString("Update service"));
    QVERIFY2(dialog.buildRequest(request, error), qPrintable(error));
    QVERIFY(request.pro_tx_hash == s.enabled.pro_tx_hash);
    QVERIFY(request.addr == LookupNumeric("1.1.1.1", 3));
    QVERIFY(!request.operator_payout);
    QVERIFY(!request.fee_source);

    // The key is missing
    QPushButton* send = dialog.findChild<QPushButton*>("buttonSend");
    QVERIFY(!send->isEnabled());
    dialog.findChild<QLineEdit*>("operatorKey")->setText(ToQString(s.enabled.operator_key));
    QVERIFY(send->isEnabled());

    QLineEdit* address = dialog.findChild<QLineEdit*>("serverAddress");
    for (const QString& text : {"", "example.com:13455", "1.2.3.4.5", "0.0.0.0:1"}) {
        address->setText(text);
        QVERIFY2(!dialog.buildRequest(request, error), qPrintable(text));
        QVERIFY(!send->isEnabled());
    }
    address->setText(" 1.2.3.4:5 ");
    QVERIFY(dialog.buildRequest(request, error));
    QVERIFY(request.addr == LookupNumeric("1.2.3.4", 5));
    address->setText("1.2.3.4");
    QVERIFY(dialog.buildRequest(request, error));
    QCOMPARE(int(request.addr.GetPort()), Params().GetDefaultPort());

    // The operator has a reward, so the payout address can be changed
    QValidatedLineEdit* payout = dialog.findChild<QValidatedLineEdit*>("operatorPayout");
    payout->setText("nonsense");
    QVERIFY(!dialog.buildRequest(request, error));
    QVERIFY(!send->isEnabled());
    payout->setText(ToQString(s.funds));
    QVERIFY(dialog.buildRequest(request, error));
    QVERIFY(request.operator_payout && *request.operator_payout == CTxDestination(s.funds));

    // Without a reward, a payout address is not allowed. The address is empty after the operator key was changed.
    UpdateServiceDialog banned_dialog(s.wallet_model.get(), s.Get(s.banned), "Node");
    QCOMPARE(banned_dialog.windowTitle(), QString("Bring it back"));
    QCOMPARE(banned_dialog.findChild<QPushButton*>("buttonSend")->text(), QString("Bring it back"));
    QVERIFY(!banned_dialog.findChild<QValidatedLineEdit*>("operatorPayout"));
    QVERIFY(banned_dialog.findChild<QLineEdit*>("serverAddress")->text().isEmpty());
}

void MasternodeDialogTests::automaticFeeSource()
{
    MasternodeDialogTestSetup& s = *m_setup;
    FeeSourcePicker picker;
    QCOMPARE(picker.count(), 1);
    QCOMPARE(picker.currentText(), QString("Automatic (recommended)"));
    QVERIFY(picker.selectedAddress().isEmpty());

    // Neither the collaterals nor empty addresses can pay
    const std::map<CTxDestination, CAmount> balances = FeeSourcePicker::getBalances(s.wallet_model->wallet());
    QVERIFY(balances.count(s.funds));
    QVERIFY(!balances.count(s.banned.payout));
    picker.setWalletModel(s.wallet_model.get());
    QCOMPARE(picker.count(), int(balances.size()) + 1);
    QVERIFY(picker.selectedAddress().isEmpty());
    picker.setCurrentIndex(picker.findData(ToQString(s.funds)));
    QCOMPARE(picker.selectedAddress(), ToQString(s.funds));
    QVERIFY(picker.hasCoins(s.funds));

    // The default is the payout address of the operator, or else the payout address
    UpdateServiceDialog dialog(s.wallet_model.get(), s.Get(s.enabled), "Node");
    QLabel* label = dialog.findChild<QLabel*>("labelFee");
    QVERIFY(dialog.feeAddress() == CTxDestination(s.enabled.payout));
    QVERIFY(label->text().contains("no coins on " + ToQString(s.enabled.payout)));
    dialog.findChild<QValidatedLineEdit*>("operatorPayout")->setText(ToQString(s.funds));
    QVERIFY(dialog.feeAddress() == CTxDestination(s.funds));
    QVERIFY(label->text().contains("paid from " + ToQString(s.funds)));
    dialog.findChild<QValidatedLineEdit*>("operatorPayout")->clear();
    s.SelectFeeSource(dialog, s.funds);
    ProviderUpdateServiceRequest request;
    QString error;
    QVERIFY(dialog.buildRequest(request, error));
    QVERIFY(request.fee_source && *request.fee_source == CTxDestination(s.funds));
}

void MasternodeDialogTests::masternodePage()
{
    MasternodeDialogTestSetup& s = *m_setup;
    // Refresh the list before the page listens. In the program, the page is notified from another thread, without the
    // lock of the list held.
    s.client_model->refreshMasternodeList();
    MasternodeList page;
    page.setClientModel(s.client_model.get());
    page.setWalletModel(s.wallet_model.get());
    QMetaObject::invokeMethod(&page, "updateDIP3ListScheduled");
    QTableWidget* table = page.findChild<QTableWidget*>("tableWidgetMasternodesDIP3");
    QCOMPARE(table->rowCount(), 3);

    const auto select = [table](const TestMasternode& mn) {
        for (int row = 0; row < table->rowCount(); ++row) {
            if (table->item(row, MasternodeList::COLUMN_PROTX_HASH)->text() == QString::fromStdString(mn.pro_tx_hash.ToString())) table->selectRow(row);
        }
    };
    QLabel* text = page.findChild<QLabel*>("labelDetailsText");
    QPushButton* button = page.findChild<QPushButton*>("buttonUpdateService");
    QAction* action = page.findChild<QAction*>("actionUpdateService");

    select(s.banned);
    QVERIFY(!button->isHidden() && action->isVisible());
    QCOMPARE(button->text(), QString("Bring it back"));
    QCOMPARE(action->text(), QString("Bring it back"));
    QVERIFY(!text->text().contains("protx"));

    // An update of the service doesn't help here, so it is not offered
    select(s.revoked);
    QVERIFY(button->isHidden() && !action->isVisible());
    QVERIFY(text->text().contains("protx update_registrar"));
    QVERIFY(!text->text().contains("protx update_service"));
    button->click();
    QVERIFY(!page.findChild<UpdateServiceDialog*>());

    select(s.enabled);
    QVERIFY(!button->isHidden() && action->isVisible());
    QCOMPARE(button->text(), QString("Update service"));
    QCOMPARE(action->text(), QString("Update service"));
    button->click();
    QPointer<UpdateServiceDialog> dialog = page.findChild<UpdateServiceDialog*>();
    QVERIFY(dialog && dialog->isVisible());
    // It belongs to the page and is deleted when it is closed
    dialog->reject();
    QTRY_VERIFY(!dialog);
}

void MasternodeDialogTests::errorsBeforeSending()
{
    MasternodeDialogTestSetup& s = *m_setup;
    std::unique_ptr<UpdateServiceDialog> dialog = s.MakeDialog(s.banned, "1.1.1.1:4");
    QLabel* status = dialog->findChild<QLabel*>("labelStatus");
    QLineEdit* key = dialog->findChild<QLineEdit*>("operatorKey");
    QPushButton* send = dialog->findChild<QPushButton*>("buttonSend");
    QVERIFY(status->isHidden());

    // The masternode list can be outdated
    masternodeSync.Reset(true, false);
    send->click();
    QVERIFY(!status->isHidden() && status->text().contains("not synced"));
    while (!masternodeSync.IsBlockchainSynced()) masternodeSync.SwitchToNextAsset(*g_connman);

    // The key of another masternode
    key->setText(ToQString(s.enabled.operator_key));
    QVERIFY(status->isHidden());
    send->click();
    QVERIFY(!status->isHidden() && status->text().contains("doesn't belong"));
    QVERIFY(key->text().isEmpty());

    // The payout address has no coins
    key->setText(ToQString(s.banned.operator_key));
    dialog->findChild<FeeSourcePicker*>("feeSource")->setCurrentIndex(0);
    send->click();
    QVERIFY(!status->isHidden() && status->text().contains("no coins"));

    // Nothing was used yet, so the key is still there
    s.SelectFeeSource(*dialog, s.funds);
    {
        MessageBoxes boxes(/* cancel */ true);
        send->click();
        QCOMPARE(boxes.texts.size(), 1);
        QVERIFY(boxes.texts.at(0).contains("1.1.1.1:4"));
        QVERIFY(boxes.texts.at(0).contains(ToQString(s.funds)));
        QVERIFY(!boxes.texts.at(0).contains(ToQString(s.banned.operator_key)));
    }
    QVERIFY(status->isHidden());
    QVERIFY(!key->text().isEmpty());

    // The user doesn't enter the passphrase
    QVERIFY(s.wallet_model->setWalletEncrypted(true, PASSPHRASE));
    QCOMPARE(s.wallet_model->getEncryptionStatus(), WalletModel::Locked);
    {
        MessageBoxes boxes;
        send->click();
    }
    QVERIFY(!status->isHidden() && status->text().contains("locked"));
    QVERIFY(!key->text().isEmpty());
    QVERIFY(!dialog->m_runner->isBusy());
    QCOMPARE(mempool.size(), 0ul);

    // From here on, the passphrase is entered when it is needed
    WalletModel* wallet_model = s.wallet_model.get();
    connect(wallet_model, &WalletModel::requireUnlock, wallet_model, [wallet_model] { wallet_model->setWalletLocked(false, PASSPHRASE); });
}

void MasternodeDialogTests::bringBackBannedMasternode()
{
    MasternodeDialogTestSetup& s = *m_setup;
    std::unique_ptr<UpdateServiceDialog> dialog = s.MakeDialog(s.banned, "1.1.1.1:4");
    QSignalSpy accepted(dialog.get(), &QDialog::accepted);
    MessageBoxes boxes;
    dialog->findChild<QPushButton*>("buttonSend")->click();
    QTRY_COMPARE_WITH_TIMEOUT(accepted.count(), 1, 10000);
    QCOMPARE(mempool.size(), 1ul);
    QCOMPARE(boxes.texts.size(), 2);
    QVERIFY(boxes.texts.at(1).contains("was sent"));
    QVERIFY(dialog->findChild<QLineEdit*>("operatorKey")->text().isEmpty());
    QCOMPARE(s.wallet_model->getEncryptionStatus(), WalletModel::Locked);

    QVERIFY(s.Get(s.banned)->pdmnState->IsBanned());
    s.MineMempool();
    const CDeterministicMNCPtr dmn = s.Get(s.banned);
    QVERIFY(!dmn->pdmnState->IsBanned());
    QVERIFY(dmn->pdmnState->addr == LookupNumeric("1.1.1.1", 4));
}

void MasternodeDialogTests::errorsWhileSending()
{
    MasternodeDialogTestSetup& s = *m_setup;
    MessageBoxes boxes;

    // Another masternode has this address
    std::unique_ptr<UpdateServiceDialog> dialog = s.MakeDialog(s.enabled, "1.1.1.1:4");
    QLabel* status = dialog->findChild<QLabel*>("labelStatus");
    QLineEdit* key = dialog->findChild<QLineEdit*>("operatorKey");
    QPushButton* send = dialog->findChild<QPushButton*>("buttonSend");
    send->click();
    QTRY_VERIFY_WITH_TIMEOUT(!status->isHidden(), 10000);
    QVERIFY2(status->text().contains("already uses"), qPrintable(status->text()));
    QCOMPARE(s.wallet_model->getEncryptionStatus(), WalletModel::Locked);
    // The key has to be entered again
    QVERIFY(key->text().isEmpty());
    QVERIFY(!send->isEnabled());
    QVERIFY(key->isEnabled());

    // The coins on the payout address are not enough for the fee
    {
        const WalletModel::UnlockContext unlock(s.wallet_model->requestUnlock());
        s.Send(s.enabled.payout, 1000);
    }
    dialog = s.MakeDialog(s.enabled, "1.1.1.1:5");
    dialog->findChild<FeeSourcePicker*>("feeSource")->setCurrentIndex(0);
    status = dialog->findChild<QLabel*>("labelStatus");
    dialog->findChild<QPushButton*>("buttonSend")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!status->isHidden(), 10000);
    QVERIFY2(status->text().contains("not enough coins"), qPrintable(status->text()));
    QCOMPARE(mempool.size(), 0ul);

    // Each known reason has its own text
    ProviderTxError error;
    error.code = ProviderTxErrorCode::CONSENSUS_REJECTED;
    QSet<QString> texts;
    for (const char* reason : {"bad-protx-dup-addr", "bad-protx-ipaddr", "bad-protx-ipaddr-port", "bad-something"}) {
        error.reject_reason = error.message = reason;
        texts << MasternodeOperationRunner::errorText(error);
    }
    QCOMPARE(texts.size(), 4);
    QVERIFY(MasternodeOperationRunner::errorText(error).contains("bad-something"));
}

void MasternodeDialogTests::dialogLifecycleAndSubmissionStates()
{
    MasternodeDialogTestSetup& s = *m_setup;

    // It can't be closed or used while the transaction is being sent
    std::unique_ptr<UpdateServiceDialog> dialog = s.MakeDialog(s.enabled, "1.1.1.1:6");
    QPushButton* send = dialog->findChild<QPushButton*>("buttonSend");
    dialog->findChild<QValidatedLineEdit*>("operatorPayout")->setText(ToQString(s.funds));
    dialog->show();
    QSignalSpy rejected(dialog.get(), &QDialog::rejected);
    {
        MessageBoxes boxes;
        send->click();
        QVERIFY(dialog->m_runner->isBusy());
        QVERIFY(!send->isEnabled());
        QVERIFY(!dialog->findChild<QLineEdit*>("serverAddress")->isEnabled());
        dialog->reject();
        dialog->close();
        QCOMPARE(rejected.count(), 0);
        QVERIFY(dialog->isVisible());
        QVERIFY(!dialog->m_runner->updateMasternodeService(ProviderUpdateServiceRequest(), [](const MasternodeOperationRunner::Result&) {}));
        QTRY_VERIFY_WITH_TIMEOUT(!dialog->m_runner->isBusy(), 10000);
        QTRY_VERIFY(!dialog->isVisible());
    }
    QCOMPARE(mempool.size(), 1ul);
    s.MineMempool();
    mempool.clear();
    QVERIFY(s.Get(s.enabled)->pdmnState->addr == LookupNumeric("1.1.1.1", 6));
    QVERIFY(s.Get(s.enabled)->pdmnState->scriptOperatorPayout == GetScriptForDestination(s.funds));

    // An empty field keeps the payout address of the operator, and the question shows this address
    dialog = s.MakeDialog(s.enabled, "1.1.1.1:7");
    dialog->findChild<FeeSourcePicker*>("feeSource")->setCurrentIndex(0);
    dialog->findChild<QValidatedLineEdit*>("operatorPayout")->clear();
    QVERIFY(dialog->feeAddress() == CTxDestination(s.funds));
    {
        MessageBoxes boxes(/* cancel */ true);
        dialog->findChild<QPushButton*>("buttonSend")->click();
        QCOMPARE(boxes.texts.size(), 1);
        QVERIFY2(boxes.texts.at(0).contains("Payout address of the operator: " + ToQString(s.funds)), qPrintable(boxes.texts.at(0)));
    }

    // The wallet is unloaded while the question is open
    {
        QPointer<UpdateServiceDialog> unloaded = s.MakeDialog(s.enabled, "1.1.1.1:7").release();
        QTimer::singleShot(50, unloaded.data(), [unloaded] { delete unloaded.data(); });
        unloaded->findChild<QPushButton*>("buttonSend")->click();
        QVERIFY(!unloaded);
        QVERIFY(!QApplication::activeModalWidget());
        QCOMPARE(mempool.size(), 0ul);
    }

    // If the wallet is closed while the transaction is being sent, wait for it, lock the wallet again and don't show anything
    dialog = s.MakeDialog(s.enabled, "1.1.1.1:7");
    {
        MessageBoxes boxes;
        dialog->findChild<QPushButton*>("buttonSend")->click();
        QVERIFY(dialog->m_runner->isBusy());
        QCOMPARE(s.wallet_model->getEncryptionStatus(), WalletModel::Unlocked);
        dialog.reset();
        QApplication::processEvents();
        QCOMPARE(boxes.texts.size(), 1);
    }
    QCOMPARE(s.wallet_model->getEncryptionStatus(), WalletModel::Locked);
    QCOMPARE(mempool.size(), 1ul);
}
