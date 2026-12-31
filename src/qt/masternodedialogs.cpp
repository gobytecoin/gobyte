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
#include <support/allocators/secure.h>
#include <support/cleanse.h>
#include <utilstrencodings.h>

#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>
#include <vector>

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
} // namespace

bool HasOperatorKey(const CDeterministicMN& dmn)
{
    return dmn.pdmnState->pubKeyOperator.Get().IsValid();
}

OperatorSecretWidget::OperatorSecretWidget(QWidget* parent) :
    QWidget(parent),
    m_edit(new QLineEdit(this))
{
    m_edit->setObjectName("operatorKey");
    m_edit->setEchoMode(QLineEdit::Password);
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_edit);
    setFocusProxy(m_edit);
    connect(m_edit, &QLineEdit::textChanged, this, &OperatorSecretWidget::changed);
}

OperatorSecretWidget::~OperatorSecretWidget()
{
    m_edit->disconnect(this);
    clear();
}

bool OperatorSecretWidget::parse(CBLSSecretKey& key) const
{
    SecureString hex;
    const QString text = m_edit->text();
    // Also accept the whole line of gobyte.conf
    for (int i = text.indexOf('=') + 1; i < text.size(); ++i) {
        if (!text.at(i).isSpace()) hex.push_back(text.at(i).toLatin1());
    }
    std::vector<unsigned char> bytes;
    if (hex.size() == BLS_CURVE_SECKEY_SIZE * 2 && std::all_of(hex.begin(), hex.end(), [](char c) { return HexDigit(c) >= 0; })) {
        bytes = ParseHex(hex.c_str());
    }
    key.SetByteVector(bytes);
    if (!bytes.empty()) memory_cleanse(bytes.data(), bytes.size());
    return key.IsValid();
}

bool OperatorSecretWidget::isValid() const
{
    CBLSSecretKey key;
    return parse(key);
}

bool OperatorSecretWidget::matches(const CBLSPublicKey& public_key) const
{
    CBLSSecretKey key;
    return parse(key) && public_key.IsValid() && key.GetPublicKey() == public_key;
}

bool OperatorSecretWidget::takeSecret(CBLSSecretKey& key)
{
    const bool valid = parse(key);
    clear();
    return valid;
}

void OperatorSecretWidget::clear()
{
    // setText() also removes the history, clear() doesn't. After that, nothing else uses the old text, so it can be
    // overwritten.
    QString text = m_edit->text();
    m_edit->setText(QString());
    if (!text.isEmpty()) memory_cleanse(text.data(), text.size() * sizeof(QChar));
}

struct UpdateServiceDialog::UnlockHolder {
    WalletModel::UnlockContext context;
    explicit UnlockHolder(WalletModel& wallet_model) :
        context(wallet_model.requestUnlock()) {}
};

QString UpdateServiceDialog::actionText(bool banned)
{
    return banned ? tr("Bring it back") : tr("Update service");
}

UpdateServiceDialog::UpdateServiceDialog(WalletModel* wallet_model, const CDeterministicMNCPtr& dmn, const QString& name, QWidget* parent) :
    QDialog(parent, Qt::WindowSystemMenuHint | Qt::WindowTitleHint | Qt::WindowCloseButtonHint),
    m_wallet_model(wallet_model),
    m_dmn(dmn),
    m_runner(new MasternodeOperationRunner(wallet_model->wallet(), this)),
    m_form(new QWidget(this)),
    m_address_edit(new QLineEdit(m_form)),
    m_operator_key(new OperatorSecretWidget(m_form)),
    m_fee_source(new FeeSourcePicker(m_form)),
    m_fee_label(new QLabel(m_form)),
    m_status_label(new QLabel(this)),
    m_button_box(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this)),
    m_ok_button(m_button_box->button(QDialogButtonBox::Ok))
{
    const bool banned = m_dmn->pdmnState->IsBanned();
    const CService& service = m_dmn->pdmnState->addr;
    // The address is empty after the owner has set a new operator key
    const QString address = service.IsValid() ? QString::fromStdString(service.ToString()) : QString();

    setObjectName("UpdateServiceDialog");
    setWindowTitle(actionText(banned));
    setMinimumWidth(620);

    QLabel* title = new QLabel(name.isEmpty() ? (address.isEmpty() ? tr("Masternode") : address) : name, this);
    title->setTextFormat(Qt::PlainText);
    title->setProperty("heading", "card");
    GUIUtil::setFont({title}, GUIUtil::FontWeight::Bold, 16);

    QLabel* info = new QLabel(this);
    info->setObjectName("labelInfo");
    info->setWordWrap(true);
    info->setText(banned ? tr("The network banned this masternode, so it earns nothing.") + " " + tr("Its server must run and be synced before you send this update. Otherwise the network bans it again.") :
                           tr("Use this to change the address of the server, or to show the network that this masternode is active.") + " " + tr("Its server must run and be synced before you send this update."));

    m_address_edit->setObjectName("serverAddress");
    m_address_edit->setText(address);
    QLabel* key_label = new QLabel(tr("You find it on the server in the file %1, in the line %2. The wallet doesn't store it.").arg("gobyte.conf", "masternodeblsprivkey"), m_form);
    key_label->setWordWrap(true);
    m_fee_source->setObjectName("feeSource");
    m_fee_source->setWalletModel(m_wallet_model);
    m_fee_label->setObjectName("labelFee");
    m_fee_label->setWordWrap(true);

    QVBoxLayout* form_layout = new QVBoxLayout(m_form);
    form_layout->setContentsMargins(0, 0, 0, 0);
    form_layout->setSpacing(6);
    const auto add_field = [&](const QString& text, QWidget* field) {
        if (form_layout->count() > 0) form_layout->addSpacing(10);
        QLabel* label = new QLabel(text, m_form);
        label->setBuddy(field);
        GUIUtil::setFont({label}, GUIUtil::FontWeight::Bold);
        form_layout->addWidget(label);
        form_layout->addWidget(field);
    };
    // Not as a placeholder, which looks like a value in some themes
    add_field(tr("Address and port of the server, for example %1").arg(ExampleAddress()), m_address_edit);
    add_field(tr("Operator secret key"), m_operator_key);
    form_layout->addWidget(key_label);
    if (m_dmn->nOperatorReward > 0) {
        m_operator_payout_edit = new QValidatedLineEdit(m_form);
        m_operator_payout_edit->setObjectName("operatorPayout");
        GUIUtil::setupAddressWidget(m_operator_payout_edit, this);
        CTxDestination payout;
        if (ExtractDestination(m_dmn->pdmnState->scriptOperatorPayout, payout)) {
            m_operator_payout_edit->setText(QString::fromStdString(EncodeDestination(payout)));
        }
        add_field(tr("Payout address of the operator"), m_operator_payout_edit);
        connect(m_operator_payout_edit, &QLineEdit::textChanged, this, &UpdateServiceDialog::validate);
    }
    add_field(tr("Address that pays the fee"), m_fee_source);
    form_layout->addWidget(m_fee_label);

    m_status_label->setObjectName("labelStatus");
    m_status_label->setWordWrap(true);
    m_status_label->setTextFormat(Qt::PlainText);
    m_status_label->hide();

    m_ok_button->setText(actionText(banned));
    m_ok_button->setObjectName("buttonSend");
    QPushButton* cancel_button = m_button_box->button(QDialogButtonBox::Cancel);
    cancel_button->setObjectName("buttonCancel");
    cancel_button->setProperty("secondary", true);
    // The button box has already used the style, so it has to notice the property
    cancel_button->style()->unpolish(cancel_button);
    cancel_button->style()->polish(cancel_button);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(12);
    layout->addWidget(title);
    layout->addWidget(info);
    layout->addWidget(m_form);
    layout->addStretch();
    layout->addWidget(m_status_label);
    layout->addWidget(m_button_box);

    connect(m_address_edit, &QLineEdit::textChanged, this, &UpdateServiceDialog::validate);
    connect(m_operator_key, &OperatorSecretWidget::changed, this, &UpdateServiceDialog::validate);
    connect(m_fee_source, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this, &UpdateServiceDialog::validate);
    connect(m_button_box, &QDialogButtonBox::accepted, this, &UpdateServiceDialog::submit);
    connect(m_button_box, &QDialogButtonBox::rejected, this, &UpdateServiceDialog::reject);

    GUIUtil::updateFonts();
    GUIUtil::disableMacFocusRect(this);
    (address.isEmpty() ? m_address_edit : static_cast<QWidget*>(m_operator_key))->setFocus();
    validate();
}

UpdateServiceDialog::~UpdateServiceDialog()
{
    m_destroying = true;
    m_runner->shutdown();
    // The fields are destroyed later and must not call this object anymore
    m_operator_key->disconnect(this);
}

void UpdateServiceDialog::reject()
{
    if (m_runner->isBusy()) return;
    QDialog::reject();
}

CTxDestination UpdateServiceDialog::operatorPayout() const
{
    if (m_operator_payout_edit && !m_operator_payout_edit->text().trimmed().isEmpty()) {
        return DecodeDestination(m_operator_payout_edit->text().trimmed().toStdString());
    }
    CTxDestination dest;
    ExtractDestination(m_dmn->pdmnState->scriptOperatorPayout, dest);
    return dest;
}

CTxDestination UpdateServiceDialog::feeAddress() const
{
    const QString selected = m_fee_source->selectedAddress();
    if (!selected.isEmpty()) return DecodeDestination(selected.toStdString());

    CTxDestination dest = operatorPayout();
    if (!IsValidDestination(dest)) ExtractDestination(m_dmn->pdmnState->scriptPayout, dest);
    return dest;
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

void UpdateServiceDialog::validate()
{
    // An error belongs to the values before the change
    m_status_label->hide();

    const CTxDestination fee_address = feeAddress();
    if (IsValidDestination(fee_address)) {
        const QString text = m_fee_source->hasCoins(fee_address) ? tr("The fee is paid from %1.") : tr("This wallet has no coins on %1. Choose another address.");
        m_fee_label->setText(text.arg(QString::fromStdString(EncodeDestination(fee_address))));
    } else {
        m_fee_label->clear();
    }

    ProviderUpdateServiceRequest request;
    QString error;
    m_ok_button->setEnabled(!m_runner->isBusy() && buildRequest(request, error) && m_operator_key->isValid());
}

void UpdateServiceDialog::showError(const QString& message)
{
    m_status_label->setStyleSheet(GUIUtil::getThemedStyleQString(GUIUtil::ThemedStyle::TS_ERROR));
    m_status_label->setText(message);
    m_status_label->show();
    // The window doesn't get higher by itself, and the texts would be cut off
    layout()->activate();
    resize(width(), std::max(height(), layout()->heightForWidth(width())));
}

void UpdateServiceDialog::setBusy(bool busy)
{
    m_form->setEnabled(!busy);
    m_button_box->setEnabled(!busy);
    m_ok_button->setText(busy ? tr("Sending...") : actionText(m_dmn->pdmnState->IsBanned()));
}

void UpdateServiceDialog::submit()
{
    if (m_runner->isBusy()) return;
    m_status_label->hide();

    ProviderUpdateServiceRequest request;
    QString error;
    if (!buildRequest(request, error)) {
        showError(error);
        return;
    }
    if (!m_wallet_model->node().masternodeSync().isBlockchainSynced()) {
        showError(tr("The wallet is not synced yet. Wait until it is finished, then try again."));
        return;
    }
    ProviderTxError check;
    if (!m_operator_key->matches(m_dmn->pdmnState->pubKeyOperator.Get())) {
        m_operator_key->clear();
        m_operator_key->setFocus();
        check.code = ProviderTxErrorCode::OPERATOR_KEY_MISMATCH;
        showError(MasternodeOperationRunner::errorText(check));
        return;
    }
    // Don't ask for the passphrase if it can't work
    const CTxDestination fee_address = feeAddress();
    if (FeeSourcePicker::getBalances(m_wallet_model->wallet()).count(fee_address) == 0) {
        check.code = ProviderTxErrorCode::NO_FUNDS;
        showError(MasternodeOperationRunner::errorText(check));
        return;
    }

    // The windows below run their own event loop, and this dialog can be destroyed there, for example if the wallet is
    // unloaded
    const QPointer<UpdateServiceDialog> self(this);
    // An empty field keeps the current address, so show the one that is really used
    const CTxDestination payout = operatorPayout();
    const QString question = tr("Send this update to the network?") + "\n\n" +
                             tr("Server: %1").arg(QString::fromStdString(request.addr.ToString())) + "\n" +
                             (IsValidDestination(payout) ? tr("Payout address of the operator: %1").arg(QString::fromStdString(EncodeDestination(payout))) + "\n" : QString()) +
                             tr("The fee is paid from: %1").arg(QString::fromStdString(EncodeDestination(fee_address))) + "\n\n" +
                             tr("Is the server running and synced?");
    const int answer = ShowMessageBox(QMessageBox::Question, question, QMessageBox::Yes | QMessageBox::Cancel, this);
    if (!self || answer != QMessageBox::Yes) return;

    std::unique_ptr<UnlockHolder> unlock(new UnlockHolder(*m_wallet_model));
    if (!self) {
        // The wallet is gone, so it must not be locked again
        unlock.release();
        return;
    }
    if (!unlock->context.isValid()) {
        check.code = ProviderTxErrorCode::WALLET_LOCKED;
        showError(MasternodeOperationRunner::errorText(check));
        return;
    }
    m_unlock = std::move(unlock);

    m_operator_key->takeSecret(request.operator_key);
    setBusy(true);
    m_runner->updateMasternodeService(request, [this](const MasternodeOperationRunner::Result& result) { finish(result); });
}

void UpdateServiceDialog::finish(const MasternodeOperationRunner::Result& result)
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
    const QPointer<UpdateServiceDialog> self(this);
    ShowMessageBox(QMessageBox::Information, tr("The update was sent. It is active as soon as it is in a block. You find the transaction on the page \"%1\".").arg(tr("Transactions")), QMessageBox::Ok, this);
    if (self) accept();
}
