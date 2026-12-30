// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/transactionlistproxy.h>

#include <qt/guiutil.h>
#include <qt/transactionrecord.h>
#include <qt/transactiontablemodel.h>

#include <QColor>
#include <QIcon>

#include <map>
#include <utility>

QVariant TransactionListProxy::data(const QModelIndex& index, int role) const
{
    if (!index.isValid()) return QVariant();

    const int column = index.column();
    switch (role) {
    case Qt::DisplayRole:
        if (column == TransactionTableModel::Status) {
            return TransactionFilterProxy::data(index, TransactionTableModel::ShortStatusRole);
        }
        if (column == TransactionTableModel::Type) {
            const QString type = shortType(index);
            if (!type.isEmpty()) return type;
        }
        if (column == TransactionTableModel::ToAddress) {
            const QString label = TransactionFilterProxy::data(index, TransactionTableModel::LabelRole).toString();
            const QString address = TransactionFilterProxy::data(index, TransactionTableModel::AddressRole).toString();
            if (!label.isEmpty()) return label;
            if (!address.isEmpty()) return address;
        }
        break;
    case Qt::DecorationRole:
        // Only these columns have an icon, the others would get an empty space for it
        if (column == TransactionTableModel::Status) {
            // The status text says if the transaction is confirmed, so the icon can show the lock
            const QVariant lock = TransactionFilterProxy::data(index.sibling(index.row(), TransactionTableModel::ToAddress), TransactionTableModel::RawDecorationRole);
            if (lock.isValid()) return lock;
            break;
        }
        if (column == TransactionTableModel::Type) return typeIcon(index);
        if (column == TransactionTableModel::Watchonly) break;
        return QVariant();
    case Qt::ForegroundRole:
        // Sending is nothing to worry about, so only incoming amounts get a color
        if (column == TransactionTableModel::Amount && TransactionFilterProxy::data(index, TransactionTableModel::AmountRole).toLongLong() < 0) {
            return TransactionFilterProxy::data(index.sibling(index.row(), TransactionTableModel::Type), role);
        }
        break;
    }
    return TransactionFilterProxy::data(index, role);
}

QVariant TransactionListProxy::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation == Qt::Horizontal && role == Qt::DisplayRole && section == TransactionTableModel::Status) {
        return tr("Status");
    }
    return TransactionFilterProxy::headerData(section, orientation, role);
}

/** The address has its own column, so "Received" says as much as "Received with" */
QString TransactionListProxy::shortType(const QModelIndex& index) const
{
    switch (TransactionFilterProxy::data(index, TransactionTableModel::TypeRole).toInt()) {
    case TransactionRecord::RecvWithAddress:
    case TransactionRecord::RecvFromOther:
        return tr("Received");
    case TransactionRecord::SendToAddress:
    case TransactionRecord::SendToOther:
        return tr("Sent");
    case TransactionRecord::SendToSelf:
        return tr("To yourself");
    default:
        return QString();
    }
}

/** Coloring an icon takes time, which matters when scrolling through many transactions */
static QIcon CachedIcon(const QString& name)
{
    static std::map<std::pair<QString, QRgb>, QIcon> icons;
    const auto key = std::make_pair(name, GUIUtil::getThemedQColor(GUIUtil::ThemedColor::BLUE).rgb());
    auto it = icons.find(key);
    if (it == icons.end()) it = icons.emplace(key, GUIUtil::getIcon(name)).first;
    return it->second;
}

QVariant TransactionListProxy::typeIcon(const QModelIndex& index) const
{
    switch (TransactionFilterProxy::data(index, TransactionTableModel::TypeRole).toInt()) {
    case TransactionRecord::Generated:
        return CachedIcon("tx_mined");
    case TransactionRecord::MasternodeReward:
        return CachedIcon("nav_masternodes");
    case TransactionRecord::RecvWithAddress:
    case TransactionRecord::RecvFromOther:
    case TransactionRecord::RecvWithCoinJoin:
        return CachedIcon("nav_receive");
    case TransactionRecord::SendToAddress:
    case TransactionRecord::SendToOther:
    case TransactionRecord::CoinJoinSend:
        return CachedIcon("nav_send");
    case TransactionRecord::CoinJoinMixing:
    case TransactionRecord::CoinJoinCollateralPayment:
    case TransactionRecord::CoinJoinMakeCollaterals:
    case TransactionRecord::CoinJoinCreateDenominations:
        return CachedIcon("nav_coinjoin");
    default:
        return CachedIcon("nav_transactions");
    }
}
