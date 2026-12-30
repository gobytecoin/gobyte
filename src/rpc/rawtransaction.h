// Copyright (c) 2017 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_RPC_RAWTRANSACTION_H
#define BITCOIN_RPC_RAWTRANSACTION_H

#include <string>

class CBasicKeyStore;
struct CMutableTransaction;
class UniValue;
enum class TransactionError;

/** Sign a transaction with the given keystore and previous transactions */
UniValue SignTransaction(CMutableTransaction& mtx, const UniValue& prevTxs, CBasicKeyStore *keystore, bool tempKeystore, const UniValue& hashType);

/** The error of the RPC commands that send a transaction */
UniValue JSONRPCTransactionError(TransactionError transaction_error, const std::string& err_string);

#endif // BITCOIN_RPC_RAWTRANSACTION_H
