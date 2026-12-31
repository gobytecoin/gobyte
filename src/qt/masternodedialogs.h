// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_MASTERNODEDIALOGS_H
#define BITCOIN_QT_MASTERNODEDIALOGS_H

#include <bls/bls.h>
#include <evo/deterministicmns.h>
#include <pubkey.h>
#include <qt/masternodeoperationrunner.h>
#include <script/standard.h>

#include <QDialog>
#include <QString>
#include <QWidget>

#include <memory>

class FeeSourcePicker;
class QValidatedLineEdit;
class WalletModel;

QT_BEGIN_NAMESPACE
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QPushButton;
QT_END_NAMESPACE

/** Whether a masternode has an operator key. It has none after "protx revoke", and then an update of its service
 *  doesn't bring it back. The owner has to set a new key first.
 */
bool HasOperatorKey(const CDeterministicMN& dmn);

/** Field for the operator secret key. The key is only used once and never stored. */
class OperatorSecretWidget : public QWidget
{
    Q_OBJECT

public:
    explicit OperatorSecretWidget(QWidget* parent = nullptr);
    ~OperatorSecretWidget();

    bool isValid() const;
    /** Whether the key belongs to a public key */
    bool matches(const CBLSPublicKey& public_key) const;
    /** Read the key and clear the field. Returns false if it isn't a valid key. */
    bool takeSecret(CBLSSecretKey& key);
    void clear();

Q_SIGNALS:
    void changed();

private:
    QLineEdit* m_edit;

    bool parse(CBLSSecretKey& key) const;
};

/** Sends a ProUpServTx, the same as "protx update_service". This changes the address of a masternode and brings
 *  it back if it is banned.
 */
class UpdateServiceDialog : public QDialog
{
    Q_OBJECT

    friend class MasternodeDialogTests;

public:
    /** @param[in] name Name of the masternode in the list, can be empty */
    UpdateServiceDialog(WalletModel* wallet_model, const CDeterministicMNCPtr& dmn, const QString& name, QWidget* parent = nullptr);
    ~UpdateServiceDialog();

    /** Text of the button and the menu entry that open the dialog */
    static QString actionText(bool banned);

public Q_SLOTS:
    void reject() override;

private:
    struct UnlockHolder;

    WalletModel* const m_wallet_model;
    const CDeterministicMNCPtr m_dmn;
    MasternodeOperationRunner* const m_runner;
    std::unique_ptr<UnlockHolder> m_unlock;
    bool m_destroying{false};

    QWidget* m_form;
    QLineEdit* m_address_edit;
    OperatorSecretWidget* m_operator_key;
    QValidatedLineEdit* m_operator_payout_edit{nullptr};
    FeeSourcePicker* m_fee_source;
    QLabel* m_fee_label;
    QLabel* m_status_label;
    QDialogButtonBox* m_button_box;
    QPushButton* m_ok_button;

    /** Fill in everything except the operator key. Returns false and the reason if a value is not valid. */
    bool buildRequest(ProviderUpdateServiceRequest& request, QString& error) const;
    /** Address for the reward of the operator after the update. An empty field keeps the current one. */
    CTxDestination operatorPayout() const;
    /** Address that pays the fee, with the same default as UpdateMasternodeService() */
    CTxDestination feeAddress() const;
    void setBusy(bool busy);
    void showError(const QString& message);
    void finish(const MasternodeOperationRunner::Result& result);

private Q_SLOTS:
    void validate();
    void submit();
};

#endif // BITCOIN_QT_MASTERNODEDIALOGS_H
