// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_MASTERNODEDIALOGS_H
#define BITCOIN_QT_MASTERNODEDIALOGS_H

#include <evo/deterministicmns.h>
#include <pubkey.h>
#include <qt/masternodeoperationrunner.h>
#include <script/standard.h>

#include <QDialog>
#include <QString>

#include <functional>
#include <memory>

class FeeSourcePicker;
class OperatorKeyWidget;
class OperatorSecretWidget;
class QValidatedLineEdit;
class WalletModel;

namespace interfaces {
class Wallet;
} // namespace interfaces

QT_BEGIN_NAMESPACE
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QVBoxLayout;
QT_END_NAMESPACE

/** Whether a masternode has an operator key. It has none after "protx revoke", and then an update of its service
 *  doesn't bring it back. The owner has to set a new key first.
 */
bool HasOperatorKey(const CDeterministicMN& dmn);
/** Whether the wallet can change the keys and the payout address of a masternode */
bool HasOwnerKey(interfaces::Wallet& wallet, const CDeterministicMN& dmn);

/** The common parts of the dialogs that send a transaction for a masternode: the address that pays the fee, the
 *  question, the passphrase, sending in the background and the errors.
 */
class MasternodeActionDialog : public QDialog
{
    Q_OBJECT

    friend class MasternodeDialogTests;

public:
    ~MasternodeActionDialog();

public Q_SLOTS:
    void reject() override;

protected:
    void showEvent(QShowEvent* event) override;

    MasternodeActionDialog(WalletModel* wallet_model, const CDeterministicMNCPtr& dmn, QWidget* parent);

    WalletModel* const m_wallet_model;
    const CDeterministicMNCPtr m_dmn;
    MasternodeOperationRunner* const m_runner;
    QWidget* m_form; //!< Disabled while the transaction is being sent
    FeeSourcePicker* m_fee_source{nullptr};

    /** Add the title and the explanation. Call this first. */
    void setupHeader(const QString& title, const QString& name, const QString& info);
    void addField(const QString& text, QWidget* field);
    void addHint(QWidget* label);
    /** Add the address that pays the fee and the buttons. Call this last. */
    void setupFooter(const QString& ok_text);

    /** Address that pays the fee, with the same default as the RPC command */
    CTxDestination feeAddress() const;
    virtual CTxDestination defaultFeeAddress() const = 0;
    /** Whether everything is entered, so that the transaction can be sent */
    virtual bool isComplete() const = 0;
    virtual QString sentText() const;

    void showError(const QString& message);
    /** Make the window higher if the texts need more space */
    void fitHeight();
    /** Whether the values of the masternode are still the ones that the dialog shows. A block can change them. */
    bool isCurrent();
    /** Check what is needed to send a transaction. Shows the error and returns false if something is missing. */
    bool canSend();
    /** Ask the user and unlock the wallet. Returns false if the user doesn't want to continue. The dialog may be
     *  destroyed then, so don't use it anymore.
     */
    bool confirmAndUnlock(const QString& details, const QString& last_question);
    void send(const std::function<bool(MasternodeOperationRunner::Callback)>& start);

protected Q_SLOTS:
    void validate();
    virtual void submit() = 0;

private:
    struct UnlockHolder;

    std::unique_ptr<UnlockHolder> m_unlock;
    bool m_destroying{false};
    QString m_ok_text;
    QVBoxLayout* m_layout;
    QVBoxLayout* m_form_layout;
    QLabel* m_fee_label{nullptr};
    QLabel* m_status_label{nullptr};
    QDialogButtonBox* m_button_box{nullptr};
    QPushButton* m_ok_button{nullptr};

    void setBusy(bool busy);
    void finish(const MasternodeOperationRunner::Result& result);
};

/** Sends a ProUpServTx, the same as "protx update_service". This changes the address of a masternode and brings
 *  it back if it is banned.
 */
class UpdateServiceDialog : public MasternodeActionDialog
{
    Q_OBJECT

    friend class MasternodeDialogTests;

public:
    /** @param[in] name Name of the masternode in the list, can be empty */
    UpdateServiceDialog(WalletModel* wallet_model, const CDeterministicMNCPtr& dmn, const QString& name, QWidget* parent = nullptr);

    /** Text of the button and the menu entry that open the dialog */
    static QString actionText(bool banned);

protected:
    CTxDestination defaultFeeAddress() const override;
    bool isComplete() const override;
    void submit() override;

private:
    QLineEdit* m_address_edit;
    OperatorSecretWidget* m_operator_key;
    QValidatedLineEdit* m_operator_payout_edit{nullptr};

    /** Address for the reward of the operator after the update. An empty field keeps the current one. */
    CTxDestination operatorPayout() const;
    /** Fill in everything except the operator key. Returns false and the reason if a value is not valid. */
    bool buildRequest(ProviderUpdateServiceRequest& request, QString& error) const;
};

/** Sends a ProUpRegTx, the same as "protx update_registrar". This changes the operator key, the voting address and
 *  the payout address. The wallet needs the owner key of the masternode.
 */
class UpdateRegistrarDialog : public MasternodeActionDialog
{
    Q_OBJECT

    friend class MasternodeDialogTests;

public:
    /** @param[in] name Name of the masternode in the list, can be empty */
    UpdateRegistrarDialog(WalletModel* wallet_model, const CDeterministicMNCPtr& dmn, const QString& name, QWidget* parent = nullptr);

    /** Text of the button and the menu entry that open the dialog */
    static QString actionText(bool has_operator_key);

protected:
    CTxDestination defaultFeeAddress() const override;
    bool isComplete() const override;
    QString sentText() const override;
    void submit() override;

private:
    OperatorKeyWidget* m_operator_key;
    QLabel* m_warning_label;
    QValidatedLineEdit* m_voting_edit;
    QValidatedLineEdit* m_payout_edit;

    bool changesOperatorKey() const;
    /** Only contains the values that are changed. Returns false if a value is not valid or nothing is changed. */
    bool buildRequest(ProviderUpdateRegistrarRequest& request) const;

private Q_SLOTS:
    void updateWarning();
};

#endif // BITCOIN_QT_MASTERNODEDIALOGS_H
