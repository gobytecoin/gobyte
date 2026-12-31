// Copyright (c) 2017-2018 The Bitcoin Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_NODE_TRANSACTION_H
#define BITCOIN_NODE_TRANSACTION_H

#include <amount.h>
#include <primitives/transaction.h>

#include <string>

enum class TransactionError {
    OK, //!< No error
    MISSING_INPUTS,
    ALREADY_IN_CHAIN,
    P2P_DISABLED,
    MEMPOOL_REJECTED,
    MEMPOOL_ERROR,
};

/** Add a transaction to the mempool and relay it to the peers.
 *
 * Waits until the wallets know the transaction, so don't call it with cs_main or a wallet lock held.
 * @param[in]  tx            The signed transaction
 * @param[out] err_string    The reason of the mempool for MEMPOOL_REJECTED and MEMPOOL_ERROR
 * @param[in]  max_tx_fee    Refuse the transaction if its fee is higher, 0 for no limit
 * @param[in]  bypass_limits Skip the policy limits of the mempool
 */
TransactionError BroadcastTransaction(const CTransactionRef& tx, std::string& err_string, const CAmount& max_tx_fee, bool bypass_limits = false);

#endif // BITCOIN_NODE_TRANSACTION_H
