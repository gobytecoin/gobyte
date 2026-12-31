// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_EVO_PROVIDERTX_SERVICE_H
#define BITCOIN_EVO_PROVIDERTX_SERVICE_H

#include <bls/bls.h>
#include <evo/specialtx.h>
#include <hash.h>
#include <netaddress.h>
#include <node/transaction.h>
#include <primitives/transaction.h>
#include <pubkey.h>
#include <script/standard.h>
#include <uint256.h>

#include <boost/optional.hpp>

#include <string>

class CWallet;

/** Why a provider transaction could not be created or sent */
enum class ProviderTxErrorCode {
    NONE,
    WALLET_LOCKED,
    MASTERNODE_NOT_FOUND,
    OPERATOR_KEY_MISMATCH,
    INVALID_OPERATOR_PAYOUT,
    INVALID_PAYOUT,
    INVALID_FEE_SOURCE,
    UPDATE_PENDING,     //!< See ProviderUpdateRegistrarRequest::refuse_if_pending
    OWNER_KEY_MISSING,  //!< The wallet doesn't have the owner key of the masternode
    NO_FEE_SOURCE,      //!< No address given, and the masternode has none that could be used
    NO_FUNDS,           //!< The wallet has no coins on the address that pays the fee
    INSUFFICIENT_FUNDS, //!< The coins on this address are not enough
    FUNDING_FAILED,
    SIGNING_FAILED,
    CONSENSUS_REJECTED, //!< The transaction is not valid
    BROADCAST_FAILED,   //!< See ProviderTxError::transaction_error
};

struct ProviderTxError {
    ProviderTxErrorCode code{ProviderTxErrorCode::NONE};
    std::string message;       //!< Description for the RPC commands
    std::string reject_reason; //!< Short reason for CONSENSUS_REJECTED, for example "bad-protx-dup-addr"
    TransactionError transaction_error{TransactionError::OK};
};

/** The values of a ProUpServTx */
struct ProviderUpdateServiceRequest {
    uint256 pro_tx_hash;
    CService addr;
    CBLSSecretKey operator_key;
    //! Address for the reward of the operator, or none to keep the current one
    boost::optional<CTxDestination> operator_payout;
    //! Address that pays the fee, or none for the operator payout address, or else the payout address
    boost::optional<CTxDestination> fee_source;
};

/** The values of a ProUpRegTx. Values that are not set stay as they are. */
struct ProviderUpdateRegistrarRequest {
    uint256 pro_tx_hash;
    //! A new key removes the address of the server and the payout address of the operator, and bans the masternode
    //! until it gets a ProUpServTx
    boost::optional<CBLSPublicKey> operator_key;
    boost::optional<CKeyID> voting_key;
    boost::optional<CTxDestination> payout;
    //! Address that pays the fee, or none for the payout address
    boost::optional<CTxDestination> fee_source;
    //! A ProUpRegTx always contains all values, and those that are not set here come from the current block. So a second
    //! update in the same block would undo the first one. This refuses it.
    bool refuse_if_pending{false};
};

/** Update the inputs hash of the payload and sign it with a BLS key. */
template <typename SpecialTxPayload>
void SignSpecialTxPayloadByHash(const CMutableTransaction& tx, SpecialTxPayload& payload, const CBLSSecretKey& key)
{
    payload.inputsHash = CalcTxInputsHash(tx);

    uint256 hash = ::SerializeHash(payload);
    payload.sig = key.Sign(hash);
}

/** Add the inputs that pay for a special transaction, and an output for the change.
 *
 * @param[in]     wallet    Wallet with the coins
 * @param[in,out] tx        Transaction with its payload, which has to have its final size
 * @param[in]     fund_dest Only coins on this address are used. It gets the change as well.
 * @param[out]    error     Set on failure
 */
bool FundSpecialTx(CWallet& wallet, CMutableTransaction& tx, const CTxDestination& fund_dest, ProviderTxError& error);

/** Check a special transaction against the current chain and sign its inputs with the keys of the wallet. */
bool SignSpecialTx(CWallet& wallet, CMutableTransaction& tx, ProviderTxError& error);

/** Send a signed special transaction to the network. */
bool SendSpecialTx(const CTransactionRef& tx, ProviderTxError& error);

/** Create, sign and send a ProUpServTx. This also revives a banned masternode if its operator key is set.
 *
 * Takes a while and waits for the validation interface, so don't call it from the GUI thread or with locks held.
 * @param[out] tx_out The transaction that was sent
 */
bool UpdateMasternodeService(CWallet& wallet, const ProviderUpdateServiceRequest& request, CTransactionRef& tx_out, ProviderTxError& error);

/** Create, sign and send a ProUpRegTx. The wallet needs the owner key of the masternode.
 *
 * Takes a while and waits for the validation interface, so don't call it from the GUI thread or with locks held.
 * @param[out] tx_out The transaction that was sent
 */
bool UpdateMasternodeRegistrar(CWallet& wallet, const ProviderUpdateRegistrarRequest& request, CTransactionRef& tx_out, ProviderTxError& error);

#endif // BITCOIN_EVO_PROVIDERTX_SERVICE_H
