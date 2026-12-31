// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/masternodedialogs.h>

#include <chainparams.h>
#include <interfaces/node.h>
#include <interfaces/wallet.h>
#include <key_io.h>
#include <netbase.h>
#include <qt/guiutil.h>
#include <qt/masternodewidgets.h>
#include <qt/qvalidatedlineedit.h>
#include <qt/walletmodel.h>

#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace {
QString ExampleAddress()
{
    return QString("203.0.113.1:%1").arg(Params().GetDefaultPort());
}

/** Show a message box that can be destroyed together with its parent while it is open, for example if the wallet is
 *  unloaded. The static functions of QMessageBox would crash then, because their box is on the stack.
 */
int ShowMessageBox(QMessageBox::Icon icon, const QString& text, QMessageBox::StandardButtons buttons, QWidget* parent)
{
    const QPointer<QMessageBox> box = new QMessageBox(icon, parent->windowTitle(), text, buttons, parent);
    box->setTextFormat(Qt::PlainText);
    if (buttons & QMessageBox::Cancel) box->setDefaultButton(QMessageBox::Cancel);
    const int answer = box->exec();
    delete box;
    return answer;
}

QString ToQString(const CTxDestination& dest)
{
    return QString::fromStdString(EncodeDestination(dest));
}

CTxDestination ToDestination(const QLineEdit* edit)
{
    return DecodeDestination(edit->text().trimmed().toStdString());
}

CTxDestination ToDestination(const CScript& script)
{
    CTxDestination dest;
    ExtractDestination(script, dest);
    return dest;
}
} // namespace

bool HasOperatorKey(const CDeterministicMN& dmn)
{
    return dmn.pdmnState->pubKeyOperator.Get().IsValid();
}

bool HasOwnerKey(interfaces::Wallet& wallet, const CDeterministicMN& dmn)
{
    return wallet.isSpendable(CTxDestination(dmn.pdmnState->keyIDOwner));
}

struct MasternodeActionDialog::UnlockHolder {
    WalletModel::UnlockContext context;
    explicit UnlockHolder(WalletModel& wallet_model) :
        context(wallet_model.requestUnlock()) {}
};

MasternodeActionDialog::MasternodeActionDialog(WalletModel* wallet_model, const CDeterministicMNCPtr& dmn, QWidget* parent) :
    QDialog(parent, Qt::WindowSystemMenuHint | Qt::WindowTitleHint | Qt::WindowCloseButtonHint),
    m_wallet_model(wallet_model),
    m_dmn(dmn),
    m_runner(new MasternodeOperationRunner(wallet_model->wallet(), this)),
    m_form(new QWidget(this)),
    m_layout(new QVBoxLayout(this)),
    m_form_layout(new QVBoxLayout(m_form))
{
    setMinimumWidth(620);
    m_layout->setContentsMargins(24, 20, 24, 20);
    m_layout->setSpacing(12);
    m_form_layout->setContentsMargins(0, 0, 0, 0);
    m_form_layout->setSpacing(6);
}

MasternodeActionDialog::~MasternodeActionDialog()
{
    m_destroying = true;
    m_runner->shutdown();
}

void MasternodeActionDialog::setupHeader(const QString& title, const QString& name, const QString& info)
{
    setWindowTitle(title);

    // The address is empty after the owner has set a new operator key
    const CService& service = m_dmn->pdmnState->addr;
    const QString fallback = service.IsValid() ? QString::fromStdString(service.ToString()) : tr("Masternode");
    QLabel* title_label = new QLabel(name.isEmpty() ? fallback : name, this);
    title_label->setTextFormat(Qt::PlainText);
    title_label->setProperty("heading", "card");
    GUIUtil::setFont({title_label}, GUIUtil::FontWeight::Bold, 16);

    QLabel* info_label = new QLabel(info, this);
    info_label->setObjectName("labelInfo");
    info_label->setWordWrap(true);

    m_layout->addWidget(title_label);
    m_layout->addWidget(info_label);
    m_layout->addWidget(m_form);
}

void MasternodeActionDialog::addField(const QString& text, QWidget* field)
{
    if (m_form_layout->count() > 0) m_form_layout->addSpacing(10);
    QLabel* label = new QLabel(text, m_form);
    label->setBuddy(field);
    GUIUtil::setFont({label}, GUIUtil::FontWeight::Bold);
    m_form_layout->addWidget(label);
    m_form_layout->addWidget(field);
}

void MasternodeActionDialog::addHint(QWidget* label)
{
    m_form_layout->addWidget(label);
}

void MasternodeActionDialog::setupFooter(const QString& ok_text)
{
    // The tab key follows the order in which the fields are created, so these are created last
    m_fee_source = new FeeSourcePicker(m_form);
    m_fee_source->setObjectName("feeSource");
    m_fee_source->setWalletModel(m_wallet_model);
    m_fee_label = new QLabel(m_form);
    m_fee_label->setObjectName("labelFee");
    m_fee_label->setWordWrap(true);
    addField(tr("Address that pays the fee"), m_fee_source);
    addHint(m_fee_label);

    m_status_label = new QLabel(this);
    m_status_label->setObjectName("labelStatus");
    m_status_label->setWordWrap(true);
    m_status_label->setTextFormat(Qt::PlainText);
    m_status_label->hide();

    m_ok_text = ok_text;
    m_button_box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_ok_button = m_button_box->button(QDialogButtonBox::Ok);
    m_ok_button->setText(ok_text);
    m_ok_button->setObjectName("buttonSend");
    QPushButton* cancel_button = m_button_box->button(QDialogButtonBox::Cancel);
    cancel_button->setObjectName("buttonCancel");
    cancel_button->setProperty("secondary", true);
    // The button box has already used the style, so it has to notice the property
    cancel_button->style()->unpolish(cancel_button);
    cancel_button->style()->polish(cancel_button);

    m_layout->addStretch();
    m_layout->addWidget(m_status_label);
    m_layout->addWidget(m_button_box);

    connect(m_fee_source, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this, &MasternodeActionDialog::validate);
    connect(m_button_box, &QDialogButtonBox::accepted, this, &MasternodeActionDialog::submit);
    connect(m_button_box, &QDialogButtonBox::rejected, this, &MasternodeActionDialog::reject);

    GUIUtil::updateFonts();
    GUIUtil::disableMacFocusRect(this);
    validate();
}

void MasternodeActionDialog::showEvent(QShowEvent* event)
{
    QDialog::showEvent(event);
    // Qt opens a window with at most two thirds of the height of the screen, and would cut off the fields
    fitHeight();
}

void MasternodeActionDialog::reject()
{
    if (m_runner->isBusy()) return;
    QDialog::reject();
}

CTxDestination MasternodeActionDialog::feeAddress() const
{
    const QString selected = m_fee_source->selectedAddress();
    return selected.isEmpty() ? defaultFeeAddress() : DecodeDestination(selected.toStdString());
}

QString MasternodeActionDialog::sentText() const
{
    return tr("The update was sent. It is active as soon as it is in a block. You find the transaction on the page \"%1\".").arg(tr("Transactions"));
}

void MasternodeActionDialog::validate()
{
    // An error belongs to the values before the change
    m_status_label->hide();

    const CTxDestination fee_address = feeAddress();
    if (IsValidDestination(fee_address)) {
        const QString text = m_fee_source->hasCoins(fee_address) ? tr("The fee is paid from %1.") : tr("This wallet has no coins on %1. Choose another address.");
        m_fee_label->setText(text.arg(ToQString(fee_address)));
    } else {
        m_fee_label->clear();
    }
    m_ok_button->setEnabled(!m_runner->isBusy() && isComplete());
    // The text about the fee can have more lines now
    fitHeight();
}

void MasternodeActionDialog::fitHeight()
{
    // The fonts are not final before the dialog is shown
    if (!isVisible()) return;
    layout()->activate();
    // Qt calculates the height of the window for wrapped texts, but doesn't give it to groups of widgets that contain
    // them. So set it, first for the inner groups. The width only depends on the window.
    const QList<QWidget*> widgets = findChildren<QWidget*>();
    for (int i = widgets.size() - 1; i >= 0; --i) {
        QLayout* group = widgets.at(i)->layout();
        if (group) widgets.at(i)->setMinimumHeight(group->hasHeightForWidth() ? group->totalHeightForWidth(widgets.at(i)->width()) : 0);
    }
    layout()->activate();
    resize(width(), std::max(height(), layout()->heightForWidth(width())));
}

void MasternodeActionDialog::showError(const QString& message)
{
    m_status_label->setStyleSheet(GUIUtil::getThemedStyleQString(GUIUtil::ThemedStyle::TS_ERROR));
    m_status_label->setText(message);
    m_status_label->show();
    fitHeight();
}

void MasternodeActionDialog::setBusy(bool busy)
{
    m_form->setEnabled(!busy);
    m_button_box->setEnabled(!busy);
    m_ok_button->setText(busy ? tr("Sending...") : m_ok_text);
}

bool MasternodeActionDialog::isCurrent()
{
    ProviderTxError error;
    const CDeterministicMNCPtr dmn = m_wallet_model->node().evo().getListAtChainTip().GetMN(m_dmn->proTxHash);
    if (!dmn) {
        error.code = ProviderTxErrorCode::MASTERNODE_NOT_FOUND;
        showError(MasternodeOperationRunner::errorText(error));
        return false;
    }
    const CDeterministicMNState& shown = *m_dmn->pdmnState;
    const CDeterministicMNState& current = *dmn->pdmnState;
    if (shown.addr != current.addr || shown.pubKeyOperator != current.pubKeyOperator || shown.keyIDVoting != current.keyIDVoting ||
        shown.scriptPayout != current.scriptPayout || shown.scriptOperatorPayout != current.scriptOperatorPayout) {
        showError(tr("Another update has changed this masternode in the meantime. Close this window and open it again to see the current values."));
        return false;
    }
    return true;
}

bool MasternodeActionDialog::canSend()
{
    // An error of the last attempt
    m_status_label->hide();
    if (!m_wallet_model->node().masternodeSync().isBlockchainSynced()) {
        showError(tr("The wallet is not synced yet. Wait until it is finished, then try again."));
        return false;
    }
    if (!isCurrent()) return false;
    // Don't ask for the passphrase if it can't work
    if (FeeSourcePicker::getBalances(m_wallet_model->wallet()).count(feeAddress()) == 0) {
        ProviderTxError error;
        error.code = ProviderTxErrorCode::NO_FUNDS;
        showError(MasternodeOperationRunner::errorText(error));
        return false;
    }
    return true;
}

bool MasternodeActionDialog::confirmAndUnlock(const QString& details, const QString& last_question)
{
    // The windows below run their own event loop, and this dialog can be destroyed there, for example if the wallet is
    // unloaded
    const QPointer<MasternodeActionDialog> self(this);
    const QString question = tr("Send this update to the network?") + "\n\n" + details +
                             tr("The fee is paid from: %1").arg(ToQString(feeAddress())) +
                             (last_question.isEmpty() ? QString() : "\n\n" + last_question);
    const int answer = ShowMessageBox(QMessageBox::Question, question, QMessageBox::Yes | QMessageBox::Cancel, this);
    if (!self || answer != QMessageBox::Yes) return false;

    std::unique_ptr<UnlockHolder> unlock(new UnlockHolder(*m_wallet_model));
    if (!self) {
        // The wallet is gone, so it must not be locked again
        unlock.release();
        return false;
    }
    if (!unlock->context.isValid()) {
        ProviderTxError error;
        error.code = ProviderTxErrorCode::WALLET_LOCKED;
        showError(MasternodeOperationRunner::errorText(error));
        return false;
    }
    // The windows can be open for a long time
    if (!isCurrent()) return false;
    m_unlock = std::move(unlock);
    return true;
}

void MasternodeActionDialog::send(const std::function<bool(MasternodeOperationRunner::Callback)>& start)
{
    setBusy(true);
    start([this](const MasternodeOperationRunner::Result& result) { finish(result); });
}

void MasternodeActionDialog::finish(const MasternodeOperationRunner::Result& result)
{
    // Lock the wallet again
    m_unlock.reset();
    if (m_destroying) return;

    setBusy(false);
    validate();
    if (!result.tx) {
        showError(MasternodeOperationRunner::errorText(result.error));
        return;
    }
    const QPointer<MasternodeActionDialog> self(this);
    ShowMessageBox(QMessageBox::Information, sentText(), QMessageBox::Ok, this);
    if (self) accept();
}

QString UpdateServiceDialog::actionText(bool banned)
{
    return banned ? tr("Bring it back") : tr("Update service");
}

UpdateServiceDialog::UpdateServiceDialog(WalletModel* wallet_model, const CDeterministicMNCPtr& dmn, const QString& name, QWidget* parent) :
    MasternodeActionDialog(wallet_model, dmn, parent),
    m_address_edit(new QLineEdit(m_form)),
    m_operator_key(new OperatorSecretWidget(m_form))
{
    const bool banned = m_dmn->pdmnState->IsBanned();
    const CService& service = m_dmn->pdmnState->addr;
    // The address is empty after the owner has set a new operator key
    const QString address = service.IsValid() ? QString::fromStdString(service.ToString()) : QString();

    setObjectName("UpdateServiceDialog");
    setupHeader(actionText(banned), name,
        banned ? tr("The network banned this masternode, so it earns nothing.") + " " + tr("Its server must run and be synced before you send this update. Otherwise the network bans it again.") :
                 tr("Use this to change the address of the server, or to show the network that this masternode is active.") + " " + tr("Its server must run and be synced before you send this update."));

    m_address_edit->setObjectName("serverAddress");
    m_address_edit->setText(address);
    // Not as a placeholder, which looks like a value in some themes
    addField(tr("Address and port of the server, for example %1").arg(ExampleAddress()), m_address_edit);
    addField(tr("Operator secret key"), m_operator_key);
    QLabel* key_label = new QLabel(tr("You find it on the server in the file %1, in the line %2. The wallet doesn't store it.").arg("gobyte.conf", "masternodeblsprivkey"), m_form);
    key_label->setWordWrap(true);
    addHint(key_label);
    if (m_dmn->nOperatorReward > 0) {
        m_operator_payout_edit = new QValidatedLineEdit(m_form);
        m_operator_payout_edit->setObjectName("operatorPayout");
        GUIUtil::setupAddressWidget(m_operator_payout_edit, this);
        const CTxDestination payout = ToDestination(m_dmn->pdmnState->scriptOperatorPayout);
        if (IsValidDestination(payout)) m_operator_payout_edit->setText(ToQString(payout));
        addField(tr("Payout address of the operator"), m_operator_payout_edit);
        connect(m_operator_payout_edit, &QLineEdit::textChanged, this, &UpdateServiceDialog::validate);
    }
    connect(m_address_edit, &QLineEdit::textChanged, this, &UpdateServiceDialog::validate);
    connect(m_operator_key, &OperatorSecretWidget::changed, this, &UpdateServiceDialog::validate);

    setupFooter(actionText(banned));
    (address.isEmpty() ? m_address_edit : static_cast<QWidget*>(m_operator_key))->setFocus();
}

CTxDestination UpdateServiceDialog::operatorPayout() const
{
    if (m_operator_payout_edit && !m_operator_payout_edit->text().trimmed().isEmpty()) {
        return ToDestination(m_operator_payout_edit);
    }
    return ToDestination(m_dmn->pdmnState->scriptOperatorPayout);
}

CTxDestination UpdateServiceDialog::defaultFeeAddress() const
{
    const CTxDestination payout = operatorPayout();
    return IsValidDestination(payout) ? payout : ToDestination(m_dmn->pdmnState->scriptPayout);
}

bool UpdateServiceDialog::buildRequest(ProviderUpdateServiceRequest& request, QString& error) const
{
    request.pro_tx_hash = m_dmn->proTxHash;

    const std::string address = m_address_edit->text().trimmed().toStdString();
    if (!Lookup(address.c_str(), request.addr, Params().GetDefaultPort(), false) || !request.addr.IsValid()) {
        error = tr("Enter the IP address and the port of the server, for example %1.").arg(ExampleAddress());
        return false;
    }

    request.operator_payout = boost::none;
    if (m_operator_payout_edit && !m_operator_payout_edit->text().trimmed().isEmpty()) {
        const CTxDestination payout = operatorPayout();
        if (!IsValidDestination(payout)) {
            error = tr("The payout address of the operator is not valid.");
            return false;
        }
        request.operator_payout = payout;
    }

    request.fee_source = boost::none;
    if (!m_fee_source->selectedAddress().isEmpty()) {
        request.fee_source = feeAddress();
    }
    return true;
}

bool UpdateServiceDialog::isComplete() const
{
    ProviderUpdateServiceRequest request;
    QString error;
    return buildRequest(request, error) && m_operator_key->isValid();
}

void UpdateServiceDialog::submit()
{
    if (m_runner->isBusy()) return;

    ProviderUpdateServiceRequest request;
    QString error;
    if (!buildRequest(request, error)) {
        showError(error);
        return;
    }
    if (!canSend()) return;
    if (!m_operator_key->matches(m_dmn->pdmnState->pubKeyOperator.Get())) {
        m_operator_key->clear();
        m_operator_key->setFocus();
        ProviderTxError mismatch;
        mismatch.code = ProviderTxErrorCode::OPERATOR_KEY_MISMATCH;
        showError(MasternodeOperationRunner::errorText(mismatch));
        return;
    }

    const CTxDestination fee_address = feeAddress();
    // An empty field keeps the current address, so show the one that is really used
    const CTxDestination payout = operatorPayout();
    const QString details = tr("Server: %1").arg(QString::fromStdString(request.addr.ToString())) + "\n" +
                            (IsValidDestination(payout) ? tr("Payout address of the operator: %1").arg(ToQString(payout)) + "\n" : QString());
    if (!confirmAndUnlock(details, tr("Is the server running and synced?"))) return;

    // Send what the user confirmed, also if a block has changed the current values since the dialog was opened
    request.fee_source = fee_address;
    if (IsValidDestination(payout)) request.operator_payout = payout;
    m_operator_key->takeSecret(request.operator_key);
    send([this, &request](MasternodeOperationRunner::Callback callback) { return m_runner->updateMasternodeService(request, std::move(callback)); });
}

QString UpdateRegistrarDialog::actionText(bool has_operator_key)
{
    return has_operator_key ? tr("Change keys") : tr("Set new operator key");
}

UpdateRegistrarDialog::UpdateRegistrarDialog(WalletModel* wallet_model, const CDeterministicMNCPtr& dmn, const QString& name, QWidget* parent) :
    MasternodeActionDialog(wallet_model, dmn, parent),
    m_operator_key(new OperatorKeyWidget(m_dmn->pdmnState->pubKeyOperator.Get(), m_form)),
    m_warning_label(new QLabel(m_form)),
    m_voting_edit(new QValidatedLineEdit(m_form)),
    m_payout_edit(new QValidatedLineEdit(m_form))
{
    const bool has_operator_key = HasOperatorKey(*m_dmn);
    setObjectName("UpdateRegistrarDialog");
    setupHeader(actionText(has_operator_key), name,
        has_operator_key ? tr("Change the operator key, the voting address or the payout address of this masternode. This wallet has the owner key that is needed for it.") :
                           tr("The operator key of this masternode was revoked. Set a new one, so that you can bring the masternode back."));

    addField(tr("Operator key"), m_operator_key);
    m_warning_label->setObjectName("labelWarning");
    m_warning_label->setWordWrap(true);
    m_warning_label->setText(tr("With a new operator key, the network bans this masternode until its server runs with the new key and you bring it back here. The address of the server and the payout address of the operator are removed."));
    addHint(m_warning_label);

    m_voting_edit->setObjectName("votingAddress");
    m_payout_edit->setObjectName("payoutAddress");
    GUIUtil::setupAddressWidget(m_voting_edit, this);
    GUIUtil::setupAddressWidget(m_payout_edit, this);
    m_voting_edit->setText(ToQString(m_dmn->pdmnState->keyIDVoting));
    m_payout_edit->setText(ToQString(ToDestination(m_dmn->pdmnState->scriptPayout)));
    addField(tr("Voting address"), m_voting_edit);
    addField(tr("Payout address"), m_payout_edit);

    connect(m_operator_key, &OperatorKeyWidget::changed, this, &UpdateRegistrarDialog::updateWarning);
    connect(m_voting_edit, &QLineEdit::textChanged, this, &UpdateRegistrarDialog::validate);
    connect(m_payout_edit, &QLineEdit::textChanged, this, &UpdateRegistrarDialog::validate);

    setupFooter(has_operator_key ? tr("Send update") : actionText(false));
    updateWarning();
}

bool UpdateRegistrarDialog::changesOperatorKey() const
{
    const CBLSPublicKey key = m_operator_key->publicKey();
    return key.IsValid() && key != m_dmn->pdmnState->pubKeyOperator.Get();
}

void UpdateRegistrarDialog::updateWarning()
{
    // A revoked masternode is already banned, and has neither an address nor a payout address of the operator
    m_warning_label->setVisible(HasOperatorKey(*m_dmn) && changesOperatorKey());
    m_warning_label->setStyleSheet(QString("color: %1;").arg(GUIUtil::getThemedQColor(GUIUtil::ThemedColor::ORANGE).name()));
    validate();
}

CTxDestination UpdateRegistrarDialog::defaultFeeAddress() const
{
    return ToDestination(m_payout_edit);
}

bool UpdateRegistrarDialog::buildRequest(ProviderUpdateRegistrarRequest& request) const
{
    request = ProviderUpdateRegistrarRequest();
    request.refuse_if_pending = true;
    request.pro_tx_hash = m_dmn->proTxHash;

    if (!m_operator_key->isValid()) return false;
    if (changesOperatorKey()) request.operator_key = m_operator_key->publicKey();

    const CTxDestination voting = ToDestination(m_voting_edit);
    const CKeyID* voting_key = boost::get<CKeyID>(&voting);
    if (!voting_key) return false;
    if (*voting_key != m_dmn->pdmnState->keyIDVoting) request.voting_key = *voting_key;

    const CTxDestination payout = ToDestination(m_payout_edit);
    if (!IsValidDestination(payout)) return false;
    if (GetScriptForDestination(payout) != m_dmn->pdmnState->scriptPayout) request.payout = payout;

    if (!m_fee_source->selectedAddress().isEmpty()) request.fee_source = feeAddress();
    return request.operator_key || request.voting_key || request.payout;
}

bool UpdateRegistrarDialog::isComplete() const
{
    ProviderUpdateRegistrarRequest request;
    return buildRequest(request);
}

QString UpdateRegistrarDialog::sentText() const
{
    if (!changesOperatorKey()) return MasternodeActionDialog::sentText();
    return tr("The new operator key was sent. When it is in a block, start the server with the new key and let it sync. Then select the masternode again and click \"%1\".").arg(UpdateServiceDialog::actionText(true));
}

void UpdateRegistrarDialog::submit()
{
    if (m_runner->isBusy()) return;

    ProviderUpdateRegistrarRequest request;
    if (!buildRequest(request) || !canSend()) return;

    QString details;
    if (request.operator_key) details += tr("New operator key (public): %1").arg(QString::fromStdString(request.operator_key->ToString()).left(16) + "...") + "\n";
    if (request.voting_key) details += tr("New voting address: %1").arg(ToQString(*request.voting_key)) + "\n";
    if (request.payout) details += tr("New payout address: %1").arg(ToQString(*request.payout)) + "\n";
    const QString question = request.operator_key && HasOperatorKey(*m_dmn) ? tr("The masternode earns nothing until you bring it back with the new key. Continue?") : QString();
    const CTxDestination fee_address = feeAddress();
    if (!confirmAndUnlock(details, question)) return;

    // Send what the user confirmed, also if a block has changed the payout address since the dialog was opened
    request.fee_source = fee_address;
    send([this, &request](MasternodeOperationRunner::Callback callback) { return m_runner->updateMasternodeRegistrar(request, std::move(callback)); });
}
