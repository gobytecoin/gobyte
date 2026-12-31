// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_MASTERNODEWIDGETS_H
#define BITCOIN_QT_MASTERNODEWIDGETS_H

#include <amount.h>
#include <bls/bls.h>
#include <pubkey.h>
#include <script/standard.h>

#include <QComboBox>
#include <QString>
#include <QWidget>

#include <map>

class WalletModel;

namespace interfaces {
class Wallet;
} // namespace interfaces

QT_BEGIN_NAMESPACE
class QLineEdit;
class QRadioButton;
QT_END_NAMESPACE

/** List of the addresses in the wallet that can pay the fee of a provider transaction, largest balance first. */
class FeeSourcePicker : public QComboBox
{
    Q_OBJECT

public:
    explicit FeeSourcePicker(QWidget* parent = nullptr);

    void setWalletModel(WalletModel* wallet_model);
    /** The chosen address, or an empty string for the first entry, which uses the default of the transaction */
    QString selectedAddress() const;
    /** Whether the wallet had coins on an address when the list was filled */
    bool hasCoins(const CTxDestination& address) const { return m_balances.count(address) > 0; }

    /** Coins that can pay a fee, grouped by their own address. FundSpecialTx only uses coins on exactly one
     *  address, while interfaces::Wallet::listCoins() adds change to the address that it came from.
     */
    static std::map<CTxDestination, CAmount> getBalances(interfaces::Wallet& wallet);

private:
    std::map<CTxDestination, CAmount> m_balances;
};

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

/** Choice of the operator key of a masternode: keep it, create a new one, or enter the public key of an operator. The
 *  wallet doesn't store a new secret key, so the user has to confirm that it is saved.
 */
class OperatorKeyWidget : public QWidget
{
    Q_OBJECT

public:
    /** @param[in] current Current key, not valid if the masternode has none */
    explicit OperatorKeyWidget(const CBLSPublicKey& current, QWidget* parent = nullptr);
    ~OperatorKeyWidget();

    /** The chosen key, or an invalid one if nothing was entered */
    CBLSPublicKey publicKey() const;
    /** Whether there is a key, and a new secret key is confirmed */
    bool isValid() const;

Q_SIGNALS:
    void changed();

private:
    const CBLSPublicKey m_current;
    CBLSPublicKey m_generated; //!< Belongs to the secret key in m_secret_edit

    QRadioButton* m_radio_keep;
    QRadioButton* m_radio_generate;
    QRadioButton* m_radio_existing;
    QWidget* m_generate_body;
    QLineEdit* m_secret_edit; //!< The line for gobyte.conf
    QLineEdit* m_confirm_edit;
    QLineEdit* m_public_edit;

private Q_SLOTS:
    void updateState();
};

#endif // BITCOIN_QT_MASTERNODEWIDGETS_H
