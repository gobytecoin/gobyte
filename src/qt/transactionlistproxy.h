// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_TRANSACTIONLISTPROXY_H
#define BITCOIN_QT_TRANSACTIONLISTPROXY_H

#include <qt/transactionfilterproxy.h>

/** Transactions with a short text for the status and an icon for the type, to show them in a list.
 *  Only the roles for the display change. Sorting, copying and exporting use the values of the model.
 */
class TransactionListProxy : public TransactionFilterProxy
{
    Q_OBJECT

public:
    explicit TransactionListProxy(QObject* parent = nullptr) : TransactionFilterProxy(parent) {}

    QVariant data(const QModelIndex& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

private:
    QString shortType(const QModelIndex& index) const;
    QVariant typeIcon(const QModelIndex& index) const;
};

#endif // BITCOIN_QT_TRANSACTIONLISTPROXY_H
