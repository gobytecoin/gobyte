#if defined(HAVE_CONFIG_H)
#include <config/gobyte-config.h> /* for USE_QRCODE */
#endif

#include <qt/test/wallettests.h>

#include <coinjoin/coinjoin-client.h>
#include <interfaces/node.h>
#include <key_io.h>
#include <qt/addressbookpage.h>
#include <qt/addressespage.h>
#include <qt/addresstablemodel.h>
#include <qt/bitcoinamountfield.h>
#include <qt/coinjoinpage.h>
#include <qt/callback.h>
#include <qt/clientmodel.h>
#include <qt/guiutil.h>
#include <qt/masternodecard.h>
#include <qt/masternodedialogs.h>
#include <qt/masternodelist.h>
#include <qt/modaloverlay.h>
#include <qt/optionsmodel.h>
#include <qt/overviewpage.h>
#include <qt/qvalidatedlineedit.h>
#include <qt/receivecoinsdialog.h>
#include <qt/receiverequestdialog.h>
#include <qt/recentrequeststablemodel.h>
#include <qt/sendcoinsdialog.h>
#include <qt/sendcoinsentry.h>
#include <qt/transactiontablemodel.h>
#include <qt/transactionview.h>
#include <qt/walletmodel.h>
#include <test/test_gobyte.h>
#include <validation.h>
#include <wallet/wallet.h>

#include <memory>

#include <QAbstractButton>
#include <QAbstractProxyModel>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTableWidget>
#include <QSlider>
#include <QTableView>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
//! Press "Ok" button in message box dialog.
void ConfirmMessage(QString* text = nullptr)
{
    QTimer::singleShot(0, makeCallback([text](Callback* callback) {
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            if (widget->inherits("QMessageBox")) {
                QMessageBox* messageBox = qobject_cast<QMessageBox*>(widget);
                if (text) *text = messageBox->text();
                messageBox->defaultButton()->click();
            }
        }
        delete callback;
    }),
        SLOT(call()));
}

//! Press "Yes" or "Cancel" buttons in modal send confirmation dialog.
void ConfirmSend(QString* text = nullptr, bool cancel = false)
{
    QTimer::singleShot(0, makeCallback([text, cancel](Callback* callback) {
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            if (widget->inherits("SendConfirmationDialog")) {
                SendConfirmationDialog* dialog = qobject_cast<SendConfirmationDialog*>(widget);
                if (text) *text = dialog->text();
                QAbstractButton* button = dialog->button(cancel ? QMessageBox::Cancel : QMessageBox::Yes);
                button->setEnabled(true);
                button->click();
            }
        }
        delete callback;
    }),
        SLOT(call()));
}

//! Send coins to address and return txid.
uint256 SendCoins(CWallet& wallet, SendCoinsDialog& sendCoinsDialog, const CTxDestination& address, CAmount amount)
{
    QVBoxLayout* entries = sendCoinsDialog.findChild<QVBoxLayout*>("entries");
    SendCoinsEntry* entry = qobject_cast<SendCoinsEntry*>(entries->itemAt(0)->widget());
    entry->findChild<QValidatedLineEdit*>("payTo")->setText(QString::fromStdString(EncodeDestination(address)));
    entry->findChild<BitcoinAmountField*>("payAmount")->setValue(amount);
    uint256 txid;
    boost::signals2::scoped_connection c(wallet.NotifyTransactionChanged.connect([&txid](CWallet*, const uint256& hash, ChangeType status) {
        if (status == CT_NEW) txid = hash;
    }));
    ConfirmSend();
    QMetaObject::invokeMethod(&sendCoinsDialog, "on_sendButton_clicked");
    return txid;
}

//! Describe all widgets of the pages: which there are, if they can be seen and used, and what was entered.
QStringList GetWidgetStates(const std::vector<QWidget*>& pages)
{
    QStringList states;
    for (QWidget* page : pages) {
        for (QWidget* widget : page->findChildren<QWidget*>()) {
            // Qt creates its own helper widgets when they are needed, for example for scroll bars
            if (widget->objectName().isEmpty() || widget->objectName().startsWith("qt_")) continue;
            QStringList state{page->metaObject()->className(), widget->metaObject()->className(), widget->objectName()};
            state << (widget->isHidden() ? "hidden" : "shown") << (widget->isEnabled() ? "enabled" : "disabled");
            if (const QLineEdit* edit = qobject_cast<QLineEdit*>(widget)) state << edit->text();
            if (const QAbstractButton* button = qobject_cast<QAbstractButton*>(widget)) state << button->text() << (button->isChecked() ? "checked" : "");
            if (const QSlider* slider = qobject_cast<QSlider*>(widget)) state << QString::number(slider->value());
            if (const QComboBox* box = qobject_cast<QComboBox*>(widget)) state << box->currentText();
            states << state.join(" ");
        }
    }
    return states;
}

//! Find index of txid in transaction list.
QModelIndex FindTx(const QAbstractItemModel& model, const uint256& txid)
{
    QString hash = QString::fromStdString(txid.ToString());
    int rows = model.rowCount({});
    for (int row = 0; row < rows; ++row) {
        QModelIndex index = model.index(row, 0, {});
        if (model.data(index, TransactionTableModel::TxHashRole) == hash) {
            return index;
        }
    }
    return {};
}

//! Simple qt wallet tests.
//
// Test widgets can be debugged interactively calling show() on them and
// manually running the event loop, e.g.:
//
//     sendCoinsDialog.show();
//     QEventLoop().exec();
//
// This also requires overriding the default minimal Qt platform:
//
//     src/qt/test/test_gobyte-qt -platform xcb      # Linux
//     src/qt/test/test_gobyte-qt -platform windows  # Windows
//     src/qt/test/test_gobyte-qt -platform cocoa    # macOS
void TestGUI()
{
    // Set up wallet and chain with 105 blocks (5 mature blocks for spending).
    TestChain100Setup test;
    for (int i = 0; i < 5; ++i) {
        test.CreateAndProcessBlock({}, GetScriptForRawPubKey(test.coinbaseKey.GetPubKey()));
    }
    std::shared_ptr<CWallet> wallet = std::make_shared<CWallet>(WalletLocation(), WalletDatabase::CreateMock());
    AddWallet(wallet);
    bool firstRun;
    wallet->LoadWallet(firstRun);
    {
        LOCK(wallet->cs_wallet);
        wallet->SetAddressBook(test.coinbaseKey.GetPubKey().GetID(), "", "receive");
        wallet->AddKeyPubKey(test.coinbaseKey, test.coinbaseKey.GetPubKey());
    }
    {
        LOCK(cs_main);
        WalletRescanReserver reserver(wallet.get());
        reserver.reserve();
        wallet->ScanForWalletTransactions(chainActive.Genesis(), nullptr, reserver, true);
    }
    wallet->SetBroadcastTransactions(true);

    // Create widgets for sending coins and listing transactions.
    SendCoinsDialog sendCoinsDialog;
    TransactionView transactionView;
    auto node = interfaces::MakeNode();
    OptionsModel optionsModel(*node);
    ClientModel clientModel(*node, &optionsModel);
    WalletModel walletModel(std::move(node->getWallets()[0]), *node, &optionsModel);
    ;
    sendCoinsDialog.setModel(&walletModel);
    transactionView.setModel(&walletModel);

    // Send two transactions, and verify they are added to transaction list.
    TransactionTableModel* transactionTableModel = walletModel.getTransactionTableModel();
    QCOMPARE(transactionTableModel->rowCount({}), 105);
    uint256 txid1 = SendCoins(*wallet.get(), sendCoinsDialog, CKeyID(), 5 * COIN);
    uint256 txid2 = SendCoins(*wallet.get(), sendCoinsDialog, CKeyID(), 10 * COIN);
    QCOMPARE(transactionTableModel->rowCount({}), 107);
    QVERIFY(FindTx(*transactionTableModel, txid1).isValid());
    QVERIFY(FindTx(*transactionTableModel, txid2).isValid());

    // Transactions of older versions can contain a payment request. Their details are still shown.
    {
        LOCK(wallet->cs_wallet);
        wallet->mapWallet.at(txid1).vOrderForm = {{"PaymentRequest", std::string("\x12\x00\x78\x01", 4)}, {"Message", "TEST_MESSAGE"}};
    }
    const QString description = FindTx(*transactionTableModel, txid1).data(TransactionTableModel::LongDescriptionRole).toString();
    QVERIFY(description.contains(QString::fromStdString(txid1.ToString())));
    QVERIFY(description.contains("TEST_MESSAGE"));

    // The slider goes from slow to fast, and its target is used for the fee
    QSlider* confTargetSlider = sendCoinsDialog.findChild<QSlider*>("confTargetSlider");
    QLabel* confTargetLabel = sendCoinsDialog.findChild<QLabel*>("labelConfTarget");
    confTargetSlider->setValue(confTargetSlider->minimum());
    QVERIFY(confTargetLabel->text().contains("(1008 blocks)"));
    confTargetSlider->setValue(confTargetSlider->maximum());
    QVERIFY(confTargetLabel->text().contains("(2 blocks)"));

    // The page for transactions shows short texts, but searching, copying and exporting use the full values
    QAbstractItemModel* transactionList = transactionView.findChild<QTableView*>("transactionView")->model();
    QCOMPARE(transactionList->rowCount(), 107);
    const QModelIndex listed = qobject_cast<QAbstractProxyModel*>(transactionList)->mapFromSource(FindTx(*transactionTableModel, txid1));
    QVERIFY(listed.isValid());
    QCOMPARE(listed.sibling(listed.row(), TransactionTableModel::Status).data().toString(), QString("Unconfirmed"));
    QCOMPARE(listed.sibling(listed.row(), TransactionTableModel::Type).data().toString(), QString("Sent"));
    QCOMPARE(listed.sibling(listed.row(), TransactionTableModel::Type).data(Qt::EditRole).toString(), QString("Sent to"));
    QCOMPARE(listed.data(TransactionTableModel::TxHashRole).toString(), QString::fromStdString(txid1.ToString()));
    QVERIFY(listed.data(TransactionTableModel::FormattedAmountRole).toString().startsWith("-5.0"));
    int mined{0};
    for (int row = 0; row < transactionList->rowCount(); ++row) {
        if (transactionList->index(row, TransactionTableModel::Type).data().toString() == "Mined") ++mined;
    }
    QCOMPARE(mined, 105);

    // The page with the addresses keeps the own addresses and the address book apart
    AddressTableModel* addressTableModel = walletModel.getAddressTableModel();
    CKey otherKey;
    otherKey.MakeNewKey(true);
    const QString otherAddress = QString::fromStdString(EncodeDestination(otherKey.GetPubKey().GetID()));
    AddressesPage addressesPage;
    addressesPage.setModel(addressTableModel);
    QList<AddressBookPage*> addressBooks = addressesPage.findChildren<AddressBookPage*>();
    QCOMPARE(addressBooks.size(), 2);
    // Only entries of the address book can be deleted, so this one is for sending
    if (!addressBooks[0]->findChild<QPushButton*>("deleteAddress")->isHidden()) addressBooks.swap(0, 1);
    QVERIFY(addressBooks[0]->findChild<QPushButton*>("deleteAddress")->isHidden());
    const auto rows = [](AddressBookPage* page) { return page->findChild<QTableView*>("tableView")->model()->rowCount(); };
    const int receivingRows = rows(addressBooks[0]);
    const int sendingRows = rows(addressBooks[1]);
    QCOMPARE(addressTableModel->addRow(AddressTableModel::Send, "TEST_SENDING", otherAddress), otherAddress);
    QTRY_COMPARE(rows(addressBooks[1]), sendingRows + 1);
    QCOMPARE(rows(addressBooks[0]), receivingRows);

    // The buttons are the same as in the windows before, and nothing closes a part of the page
    for (AddressBookPage* page : addressBooks) {
        for (const QString& name : {"newAddress", "copyAddress", "showAddressQRCode", "editAddress", "exportButton"}) {
            QVERIFY2(!page->findChild<QPushButton*>(name)->isHidden(), qPrintable(name));
        }
        QVERIFY(page->findChild<QPushButton*>("closeButton")->isHidden());
    }
    QVERIFY(!addressBooks[1]->findChild<QPushButton*>("deleteAddress")->isHidden());
    addressesPage.showTab(AddressBookPage::SendingTab);
    addressBooks[1]->reject();
    QVERIFY(!addressBooks[1]->isHidden());

    // New receiving addresses are created on the receive page
    QSignalSpy requestSpy(&addressesPage, SIGNAL(requestReceivingAddress()));
    addressBooks[0]->findChild<QPushButton*>("newAddress")->click();
    QCOMPARE(requestSpy.count(), 1);

    // The CoinJoin page changes the same options as the options dialog
    CoinJoinPage coinJoinPage;
    coinJoinPage.setWalletModel(&walletModel);
    QSpinBox* mixingAmount = coinJoinPage.findChild<QSpinBox*>("mixingAmount");
    QSpinBox* mixingRounds = coinJoinPage.findChild<QSpinBox*>("mixingRounds");
    QPushButton* saveButton = coinJoinPage.findChild<QPushButton*>("buttonSaveMixing");
    const auto option = [&](OptionsModel::OptionID id) { return optionsModel.data(optionsModel.index(id), Qt::EditRole).toInt(); };
    const int oldAmount = option(OptionsModel::CoinJoinAmount);
    const int oldRounds = option(OptionsModel::CoinJoinRounds);
    QCOMPARE(mixingAmount->value(), oldAmount);
    QCOMPARE(mixingRounds->value(), oldRounds);
    QVERIFY(!saveButton->isEnabled());
    mixingAmount->setValue(oldAmount == 100 ? 200 : 100);
    mixingRounds->setValue(oldRounds == 5 ? 6 : 5);
    QVERIFY(saveButton->isEnabled());
    QCOMPARE(option(OptionsModel::CoinJoinAmount), oldAmount);
    saveButton->click();
    QCOMPARE(option(OptionsModel::CoinJoinAmount), oldAmount == 100 ? 200 : 100);
    QCOMPARE(option(OptionsModel::CoinJoinRounds), oldRounds == 5 ? 6 : 5);
    QVERIFY(!saveButton->isEnabled());
    // A change in the options dialog arrives here
    optionsModel.setData(optionsModel.index(OptionsModel::CoinJoinAmount), oldAmount, Qt::EditRole);
    optionsModel.setData(optionsModel.index(OptionsModel::CoinJoinRounds), oldRounds, Qt::EditRole);
    QCOMPARE(mixingAmount->value(), oldAmount);
    QCOMPARE(mixingRounds->value(), oldRounds);

    // The masternode page shows all masternodes until the user wants to see only the own ones
    MasternodeList masternodeList;
    QPushButton* myMasternodes = masternodeList.findChild<QPushButton*>("buttonMyMasternodes");
    QPushButton* allMasternodes = masternodeList.findChild<QPushButton*>("buttonAllMasternodes");
    QVERIFY(allMasternodes->isChecked() && !myMasternodes->isChecked());
    masternodeList.showMyMasternodes();
    QVERIFY(!allMasternodes->isChecked() && myMasternodes->isChecked());
    // The details need a selected masternode
    QFrame* masternodeDetails = masternodeList.findChild<QFrame*>("frameDetails");
    QTableWidget* masternodeTable = masternodeList.findChild<QTableWidget*>("tableWidgetMasternodesDIP3");
    QVERIFY(masternodeDetails->isHidden());
    QCOMPARE(masternodeTable->columnCount(), int(MasternodeList::COLUMN_PROTX_HASH) + 1);
    for (int column = 0; column < masternodeTable->columnCount(); ++column) {
        QCOMPARE(masternodeTable->isColumnHidden(column), column == MasternodeList::COLUMN_PROTX_HASH);
    }

    // Recipients are numbered again if one of them is removed
    QVBoxLayout* entries = sendCoinsDialog.findChild<QVBoxLayout*>("entries");
    SendCoinsEntry* secondEntry = sendCoinsDialog.addEntry();
    secondEntry->setAmount(3 * COIN);
    QCOMPARE(secondEntry->findChild<QLabel*>("labelRecipient")->text(), QString("Recipient 2"));
    QVERIFY(sendCoinsDialog.findChild<QLabel*>("labelSending")->text().startsWith("3.0"));
    entries->itemAt(0)->widget()->findChild<QToolButton*>("deleteButton")->click();
    QCOMPARE(secondEntry->findChild<QLabel*>("labelRecipient")->text(), QString("Recipient 1"));

    // Check current balance on OverviewPage
    OverviewPage overviewPage;
    overviewPage.setClientModel(&clientModel);
    overviewPage.setWalletModel(&walletModel);
    QLabel* balanceLabel = overviewPage.findChild<QLabel*>("labelBalance");
    QString balanceText = balanceLabel->text();
    int unit = walletModel.getOptionsModel()->getDisplayUnit();
    CAmount balance = walletModel.wallet().getBalance();
    QString balanceComparison = BitcoinUnits::floorHtmlWithUnit(unit, balance, false, BitcoinUnits::separatorAlways);
    QCOMPARE(balanceText, balanceComparison);

    // A wallet without masternodes shows neither collaterals nor the masternode card
    QVERIFY(overviewPage.findChild<QLabel*>("labelCollateral")->isHidden());
    MasternodeCard* masternodeCard = overviewPage.findChild<MasternodeCard*>("frameMasternodes");
    QVERIFY(masternodeCard->isHidden());
    masternodeCard->setCounts(2, 1);
    QVERIFY(!masternodeCard->isHidden());
    masternodeCard->setCounts(0, 0);
    QVERIFY(masternodeCard->isHidden());

    // The details can be opened whenever the wallet catches up, also after it was finished once
    QWidget overlayParent;
    ModalOverlay overlay(&overlayParent);
    QSignalSpy progressSpy(&overlay, SIGNAL(progressChanged(QDateTime, double, qint64)));
    overlay.tipUpdate(1, QDateTime::currentDateTime(), 0.5);
    QCOMPARE(progressSpy.count(), 1);
    QCOMPARE(progressSpy.at(0).at(1).toDouble(), 0.5);
    overlay.toggleVisibility();
    QVERIFY(overlay.isLayerVisible());
    overlay.setAvailable(false);
    QVERIFY(!overlay.isLayerVisible());
    overlay.toggleVisibility();
    QVERIFY(!overlay.isLayerVisible());
    overlay.setAvailable(true);
    overlay.toggleVisibility();
    QVERIFY(overlay.isLayerVisible());

    // The progress is only shown while the wallet catches up
    QFrame* syncCard = overviewPage.findChild<QFrame*>("frameSync");
    overviewPage.showOutOfSyncWarning(true);
    QVERIFY(!syncCard->isHidden());
    overviewPage.setSyncProgress(QDateTime(QDate(2023, 11, 26), QTime(12, 0)), 0.9999, 3 * 60 * 60 * 1000);
    QCOMPARE(syncCard->findChild<QProgressBar*>("syncProgress")->value(), 999);
    QVERIFY(syncCard->findChild<QLabel*>("labelSyncRemaining")->text().startsWith("99.9%, about "));
    QVERIFY(syncCard->findChild<QLabel*>("labelSyncInfo")->text().contains("2023"));
    overviewPage.setSyncProgress(QDateTime(QDate(2023, 11, 26), QTime(12, 0)), 0.5, -1);
    QCOMPARE(syncCard->findChild<QLabel*>("labelSyncRemaining")->text(), QString("50.0%"));
    overviewPage.setSyncProgress(QDateTime::currentDateTime(), 1, 0);
    QVERIFY(syncCard->findChild<QLabel*>("labelSyncRemaining")->text().startsWith("99.9%"));
    QSignalSpy detailsSpy(&overviewPage, SIGNAL(outOfSyncWarningClicked()));
    syncCard->findChild<QPushButton*>("buttonSyncDetails")->click();
    QCOMPARE(detailsSpy.count(), 1);
    overviewPage.showOutOfSyncWarning(false);
    QVERIFY(syncCard->isHidden());

    // Collaterals are not part of the available balance, but of the total
    interfaces::WalletBalances balances = walletModel.wallet().getBalances();
    QCOMPARE(balances.masternode_collateral, CAmount(0));
    balances.balance += 1000 * COIN;
    balances.masternode_collateral = 1000 * COIN;
    overviewPage.setBalance(balances);
    QCOMPARE(balanceLabel->text(), balanceComparison);
    QVERIFY(!overviewPage.findChild<QLabel*>("labelCollateral")->isHidden());
    QCOMPARE(overviewPage.findChild<QLabel*>("labelCollateral")->text(), BitcoinUnits::floorHtmlWithUnit(unit, 1000 * COIN, false, BitcoinUnits::separatorAlways));
    QCOMPARE(overviewPage.findChild<QLabel*>("labelTotal")->text(), BitcoinUnits::floorHtmlWithUnit(unit, balances.balance + balances.unconfirmed_balance + balances.immature_balance, false, BitcoinUnits::separatorAlways));

    // The CoinJoin page shows the state of the overview page
    QObject::connect(&overviewPage, &OverviewPage::coinJoinStateChanged, &coinJoinPage, &CoinJoinPage::setState);
    overviewPage.setBalance(balances);
    QCOMPARE(coinJoinPage.findChild<QLabel*>("labelMixingBalance")->text(), overviewPage.findChild<QLabel*>("labelAnonymized")->text());
    QCOMPARE(coinJoinPage.findChild<QPushButton*>("buttonToggleMixing")->text(), overviewPage.findChild<QPushButton*>("toggleCoinJoin")->text());
    QSignalSpy toggleSpy(&coinJoinPage, SIGNAL(toggleClicked()));
    coinJoinPage.findChild<QPushButton*>("buttonToggleMixing")->click();
    QCOMPARE(toggleSpy.count(), 1);

    // The latest transactions show the status in words and signed amounts
    // The blocks of the test chain have about the same time, so look for the transaction instead of relying on its row
    QAbstractProxyModel* recentTransactions = qobject_cast<QAbstractProxyModel*>(overviewPage.findChild<QTableView*>("listTransactions")->model());
    QVERIFY(recentTransactions != nullptr);
    const QModelIndex sent = recentTransactions->mapFromSource(FindTx(*transactionTableModel, txid2));
    QVERIFY(sent.isValid());
    QCOMPARE(sent.sibling(sent.row(), TransactionTableModel::Status).data().toString(), QString("Unconfirmed"));
    QCOMPARE(sent.sibling(sent.row(), TransactionTableModel::Type).data().toString(), QString("Sent"));
    QVERIFY(sent.sibling(sent.row(), TransactionTableModel::Amount).data().toString().startsWith("-10.0"));

    // Check Request Payment button
    ReceiveCoinsDialog receiveCoinsDialog;
    receiveCoinsDialog.setModel(&walletModel);
    RecentRequestsTableModel* requestTableModel = walletModel.getRecentRequestsTableModel();

    // Label input
    QLineEdit* labelInput = receiveCoinsDialog.findChild<QLineEdit*>("reqLabel");
    labelInput->setText("TEST_LABEL_1");

    // Amount input
    BitcoinAmountField* amountInput = receiveCoinsDialog.findChild<BitcoinAmountField*>("reqAmount");
    amountInput->setValue(1);

    // Message input
    QLineEdit* messageInput = receiveCoinsDialog.findChild<QLineEdit*>("reqMessage");
    messageInput->setText("TEST_MESSAGE_1");
    int initialRowCount = requestTableModel->rowCount({});
    QPushButton* requestPaymentButton = receiveCoinsDialog.findChild<QPushButton*>("receiveButton");
    requestPaymentButton->click();

    // The request is shown on the page
    SendCoinsRecipient request = requestTableModel->entry(0).recipient;
    QCOMPARE(request.label, QString("TEST_LABEL_1"));
    QCOMPARE(request.amount, CAmount(1));
    QCOMPARE(request.message, QString("TEST_MESSAGE_1"));
    QCOMPARE(receiveCoinsDialog.findChild<QLabel*>("labelRequestInfo")->text(), QString("TEST_LABEL_1, 0.00000001 ") + BitcoinUnits::name(unit));
    receiveCoinsDialog.findChild<QPushButton*>("btnCopyRequestAddress")->click();
    QCOMPARE(QApplication::clipboard()->text(), request.address);
    receiveCoinsDialog.findChild<QPushButton*>("btnCopyRequestURI")->click();
    QCOMPARE(QApplication::clipboard()->text(), GUIUtil::formatBitcoinURI(request));
#ifdef USE_QRCODE
    QImage qrImage = receiveCoinsDialog.findChild<QRImageWidget*>("lblRequestQRCode")->exportImage();
    QVERIFY(!qrImage.isNull());
    // The corner belongs to the background, which has to be brighter than the pixels
    QVERIFY(qrImage.pixelColor(4, 4).lightness() > 200);
#endif

    // The window for a request shows the same information
    ReceiveRequestDialog receiveRequestDialog;
    receiveRequestDialog.setModel(&walletModel);
    receiveRequestDialog.setInfo(request);
    QStringList paymentTextList = receiveRequestDialog.findChild<QTextEdit*>("outUri")->toPlainText().split('\n');
    QCOMPARE(paymentTextList.at(0), QString("Payment information"));
    QVERIFY(paymentTextList.at(2).indexOf(QString("URI: gobyte:")) != -1);
    QVERIFY(paymentTextList.at(3).indexOf(QString("Address:")) != -1);
    QCOMPARE(paymentTextList.at(4), QString("Amount: 0.00000001 ") + BitcoinUnits::name(unit));
    QCOMPARE(paymentTextList.at(5), QString("Label: TEST_LABEL_1"));
    QCOMPARE(paymentTextList.at(6), QString("Message: TEST_MESSAGE_1"));

    // Clear button
    QPushButton* clearButton = receiveCoinsDialog.findChild<QPushButton*>("clearButton");
    clearButton->click();
    QCOMPARE(labelInput->text(), QString(""));
    QCOMPARE(amountInput->value(), CAmount(0));
    QCOMPARE(messageInput->text(), QString(""));

    // Check addition to history
    int currentRowCount = requestTableModel->rowCount({});
    QCOMPARE(currentRowCount, initialRowCount + 1);

    // Check Remove button
    QTableView* table = receiveCoinsDialog.findChild<QTableView*>("recentRequestsView");
    table->selectRow(currentRowCount - 1);
    QPushButton* removeRequestButton = receiveCoinsDialog.findChild<QPushButton*>("removeRequestButton");
    removeRequestButton->click();
    QCOMPARE(requestTableModel->rowCount({}), currentRowCount - 1);

    // The dialog of a banned masternode, with an operator reward so that all fields are there
    auto masternodeState = std::make_shared<CDeterministicMNState>();
    masternodeState->BanIfNotBanned(1);
    auto masternode = std::make_shared<CDeterministicMN>(0);
    masternode->nOperatorReward = 500;
    masternode->pdmnState = masternodeState;
    UpdateServiceDialog updateServiceDialog(&walletModel, masternode, "TEST_MASTERNODE");
    updateServiceDialog.findChild<QLineEdit*>("serverAddress")->setText("203.0.113.1:13455");
    updateServiceDialog.findChild<QLineEdit*>("operatorKey")->setText("TEST_KEY");
    UpdateRegistrarDialog updateRegistrarDialog(&walletModel, masternode, "TEST_MASTERNODE");
    updateRegistrarDialog.findChild<QLineEdit*>("confirmOperatorKey")->setText("abcd");

    // A theme only changes the look. It must not hide or disable anything, or clear what was entered.
    sendCoinsDialog.setAddress(QString::fromStdString(EncodeDestination(CKeyID())));
    labelInput->setText("TEST_LABEL_2");
    const std::vector<QWidget*> pages{&overviewPage, &sendCoinsDialog, &receiveCoinsDialog, &transactionView, &addressesPage, &coinJoinPage, &masternodeList, &updateServiceDialog, &updateRegistrarDialog};
    QStringList state;
    for (const QString& theme : GUIUtil::listThemes()) {
        QSettings().setValue("theme", theme);
        GUIUtil::loadStyleSheet(true);
        const QStringList themeState = GetWidgetStates(pages);
        QVERIFY(!themeState.isEmpty());
        if (state.isEmpty()) state = themeState;
        for (int i = 0; i < std::min(state.size(), themeState.size()); ++i) {
            QVERIFY2(state.at(i) == themeState.at(i), qPrintable(theme + ": " + state.at(i) + " != " + themeState.at(i)));
        }
        QCOMPARE(themeState.size(), state.size());
    }
    QVERIFY(state.filter("TEST_LABEL_2").size() > 0);
    QVERIFY(state.filter("203.0.113.1:13455").size() > 0);
    QVERIFY(state.filter("buttonUpdateService").size() > 0);
    QVERIFY(state.filter("confirmOperatorKey").size() > 0);
    QSettings().remove("theme");
    qApp->setStyleSheet("");
    RemoveWallet(wallet);
}

} // namespace

void WalletTests::walletTests()
{
    TestGUI();
}
