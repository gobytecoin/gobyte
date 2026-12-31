// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/masternodewidgets.h>

#include <interfaces/wallet.h>
#include <key_io.h>
#include <qt/bitcoinunits.h>
#include <qt/optionsmodel.h>
#include <qt/walletmodel.h>

#include <QVariant>

#include <algorithm>
#include <utility>
#include <vector>

FeeSourcePicker::FeeSourcePicker(QWidget* parent) :
    QComboBox(parent)
{
    setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    setMinimumContentsLength(40);
    addItem(tr("Automatic (recommended)"));
}

void FeeSourcePicker::setWalletModel(WalletModel* wallet_model)
{
    while (count() > 1) {
        removeItem(count() - 1);
    }
    m_balances.clear();
    if (!wallet_model) return;

    m_balances = getBalances(wallet_model->wallet());
    std::vector<std::pair<CAmount, QString>> entries;
    for (const auto& entry : m_balances) {
        entries.emplace_back(entry.second, QString::fromStdString(EncodeDestination(entry.first)));
    }
    std::sort(entries.begin(), entries.end(), [](const std::pair<CAmount, QString>& a, const std::pair<CAmount, QString>& b) {
        return a.first != b.first ? a.first > b.first : a.second < b.second;
    });

    const int unit = wallet_model->getOptionsModel()->getDisplayUnit();
    for (const auto& entry : entries) {
        addItem(QString("%1 (%2)").arg(entry.second, BitcoinUnits::formatWithUnit(unit, entry.first, false, BitcoinUnits::separatorAlways)), entry.second);
    }
}

QString FeeSourcePicker::selectedAddress() const
{
    return currentData().toString();
}

std::map<CTxDestination, CAmount> FeeSourcePicker::getBalances(interfaces::Wallet& wallet)
{
    std::map<CTxDestination, CAmount> balances;
    for (const auto& group : wallet.listCoins()) {
        for (const auto& coin : group.second) {
            const COutPoint& outpoint = std::get<0>(coin);
            const interfaces::WalletTxOut& out = std::get<1>(coin);
            // Locked coins include the collaterals of masternodes
            if (out.is_spent || out.depth_in_main_chain < 0 || out.txout.nValue <= 0 || wallet.isLockedCoin(outpoint)) continue;
            CTxDestination dest;
            if (ExtractDestination(out.txout.scriptPubKey, dest)) balances[dest] += out.txout.nValue;
        }
    }
    return balances;
}
