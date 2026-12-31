// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_MASTERNODEWIDGETS_H
#define BITCOIN_QT_MASTERNODEWIDGETS_H

#include <amount.h>
#include <pubkey.h>
#include <script/standard.h>

#include <QComboBox>
#include <QString>

#include <map>

class WalletModel;

namespace interfaces {
class Wallet;
} // namespace interfaces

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

#endif // BITCOIN_QT_MASTERNODEWIDGETS_H
