// Copyright (c) 2018-2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#if defined(HAVE_CONFIG_H)
#include <config/gobyte-config.h>
#endif

#ifdef ENABLE_WALLET

#include <evo/providertx_service.h>

#include <consensus/validation.h>
#include <evo/deterministicmns.h>
#include <evo/providertx.h>
#include <key_io.h>
#include <messagesigner.h>
#include <rpc/rawtransaction.h>
#include <txmempool.h>
#include <util.h>
#include <validation.h>
#include <wallet/coincontrol.h>
#include <wallet/wallet.h>

#include <univalue.h>

#include <algorithm>
#include <utility>
#include <vector>

static bool SetError(ProviderTxError& error, ProviderTxErrorCode code, std::string message)
{
    error = ProviderTxError();
    error.code = code;
    error.message = std::move(message);
    return false;
}

bool FundSpecialTx(CWallet& wallet, CMutableTransaction& tx, const CTxDestination& fund_dest, ProviderTxError& error)
{
    // Make sure the results are valid at least up to the most recent block
    // the user could have gotten from another RPC command prior to now
    wallet.BlockUntilSyncedToCurrentChain();

    LOCK2(cs_main, mempool.cs);
    LOCK(wallet.cs_wallet);

    CTxDestination nodest = CNoDestination();
    if (fund_dest == nodest) {
        return SetError(error, ProviderTxErrorCode::NO_FEE_SOURCE, "No source of funds specified");
    }

    static CTxOut dummyTxOut(0, CScript() << OP_RETURN);
    std::vector<CRecipient> vecSend;
    bool dummyTxOutAdded = false;

    if (tx.vout.empty()) {
        // add dummy txout as CreateTransaction requires at least one recipient
        tx.vout.emplace_back(dummyTxOut);
        dummyTxOutAdded = true;
    }

    for (const auto& txOut : tx.vout) {
        CRecipient recipient = {txOut.scriptPubKey, txOut.nValue, false};
        vecSend.push_back(recipient);
    }

    CCoinControl coinControl;
    coinControl.destChange = fund_dest;
    coinControl.fRequireAllInputs = false;

    std::vector<COutput> vecOutputs;
    wallet.AvailableCoins(vecOutputs);

    for (const auto& out : vecOutputs) {
        CTxDestination txDest;
        if (ExtractDestination(out.tx->tx->vout[out.i].scriptPubKey, txDest) && txDest == fund_dest) {
            coinControl.Select(COutPoint(out.tx->tx->GetHash(), out.i));
        }
    }

    if (!coinControl.HasSelected()) {
        return SetError(error, ProviderTxErrorCode::NO_FUNDS, strprintf("No funds at specified address %s", EncodeDestination(fund_dest)));
    }

    CTransactionRef newTx;
    CReserveKey reservekey(&wallet);
    CAmount nFee;
    int nChangePos = -1;
    std::string strFailReason;

    if (!wallet.CreateTransaction(vecSend, newTx, reservekey, nFee, nChangePos, strFailReason, coinControl, false, tx.vExtraPayload.size())) {
        const bool insufficient = strFailReason == _("Insufficient funds.");
        return SetError(error, insufficient ? ProviderTxErrorCode::INSUFFICIENT_FUNDS : ProviderTxErrorCode::FUNDING_FAILED, strFailReason);
    }

    tx.vin = newTx->vin;
    tx.vout = newTx->vout;

    if (dummyTxOutAdded && tx.vout.size() > 1) {
        // CreateTransaction added a change output, so we don't need the dummy txout anymore.
        // Removing it results in slight overpayment of fees, but we ignore this for now (as it's a very low amount).
        auto it = std::find(tx.vout.begin(), tx.vout.end(), dummyTxOut);
        assert(it != tx.vout.end());
        tx.vout.erase(it);
    }
    return true;
}

bool SignSpecialTx(CWallet& wallet, CMutableTransaction& tx, ProviderTxError& error)
{
    {
        LOCK(cs_main);

        CValidationState state;
        if (!CheckSpecialTx(tx, chainActive.Tip(), state, *pcoinsTip.get())) {
            SetError(error, ProviderTxErrorCode::CONSENSUS_REJECTED, FormatStateMessage(state));
            error.reject_reason = state.GetRejectReason();
            return false;
        }
    } // cs_main

    LOCK2(cs_main, mempool.cs);
    LOCK(wallet.cs_wallet);
    // Signs the transaction in place. If a signature is missing, the mempool refuses the transaction.
    SignTransaction(tx, NullUniValue, &wallet, false, NullUniValue);
    return true;
}

bool SendSpecialTx(const CTransactionRef& tx, ProviderTxError& error)
{
    std::string err_string;
    const TransactionError transaction_error = BroadcastTransaction(tx, err_string, maxTxFee);
    if (transaction_error != TransactionError::OK) {
        SetError(error, ProviderTxErrorCode::BROADCAST_FAILED, err_string);
        error.transaction_error = transaction_error;
        return false;
    }
    return true;
}

static bool SignAndSendSpecialTx(CWallet& wallet, CMutableTransaction& tx, CTransactionRef& tx_out, ProviderTxError& error)
{
    if (!SignSpecialTx(wallet, tx, error)) return false;

    CTransactionRef signed_tx = MakeTransactionRef(std::move(tx));
    if (!SendSpecialTx(signed_tx, error)) return false;
    tx_out = std::move(signed_tx);
    return true;
}

bool UpdateMasternodeService(CWallet& wallet, const ProviderUpdateServiceRequest& request, CTransactionRef& tx_out, ProviderTxError& error)
{
    if (wallet.IsLocked()) {
        return SetError(error, ProviderTxErrorCode::WALLET_LOCKED, "Error: Please enter the wallet passphrase with walletpassphrase first.");
    }

    CProUpServTx ptx;
    ptx.nVersion = CProUpServTx::CURRENT_VERSION;
    ptx.proTxHash = request.pro_tx_hash;
    ptx.addr = request.addr;

    auto dmn = deterministicMNManager->GetListAtChainTip().GetMN(ptx.proTxHash);
    if (!dmn) {
        return SetError(error, ProviderTxErrorCode::MASTERNODE_NOT_FOUND, strprintf("masternode with proTxHash %s not found", ptx.proTxHash.ToString()));
    }

    if (request.operator_key.GetPublicKey() != dmn->pdmnState->pubKeyOperator.Get()) {
        return SetError(error, ProviderTxErrorCode::OPERATOR_KEY_MISMATCH, "the operator key does not belong to the registered public key");
    }

    if (request.operator_payout) {
        if (!IsValidDestination(*request.operator_payout)) {
            return SetError(error, ProviderTxErrorCode::INVALID_OPERATOR_PAYOUT, "invalid operator payout address");
        }
        ptx.scriptOperatorPayout = GetScriptForDestination(*request.operator_payout);
    } else {
        ptx.scriptOperatorPayout = dmn->pdmnState->scriptOperatorPayout;
    }

    CTxDestination feeSource;
    if (request.fee_source) {
        feeSource = *request.fee_source;
        if (!IsValidDestination(feeSource)) {
            return SetError(error, ProviderTxErrorCode::INVALID_FEE_SOURCE, "invalid fee source address");
        }
    } else if (ptx.scriptOperatorPayout != CScript()) {
        // use operator reward address as default source for fees
        ExtractDestination(ptx.scriptOperatorPayout, feeSource);
    } else {
        // use payout address as default source for fees
        ExtractDestination(dmn->pdmnState->scriptPayout, feeSource);
    }

    CMutableTransaction tx;
    tx.nVersion = 3;
    tx.nType = TRANSACTION_PROVIDER_UPDATE_SERVICE;
    SetTxPayload(tx, ptx);
    if (!FundSpecialTx(wallet, tx, feeSource, error)) return false;

    SignSpecialTxPayloadByHash(tx, ptx, request.operator_key);
    SetTxPayload(tx, ptx);

    return SignAndSendSpecialTx(wallet, tx, tx_out, error);
}

/** Whether the mempool has a ProUpRegTx for a masternode */
static bool IsRegistrarUpdatePending(const uint256& pro_tx_hash) EXCLUSIVE_LOCKS_REQUIRED(mempool.cs)
{
    AssertLockHeld(mempool.cs);
    for (const auto& entry : mempool.mapTx) {
        CProUpRegTx ptx;
        if (entry.GetTx().nType == TRANSACTION_PROVIDER_UPDATE_REGISTRAR && GetTxPayload(entry.GetTx(), ptx) && ptx.proTxHash == pro_tx_hash) return true;
    }
    return false;
}

bool UpdateMasternodeRegistrar(CWallet& wallet, const ProviderUpdateRegistrarRequest& request, CTransactionRef& tx_out, ProviderTxError& error)
{
    if (wallet.IsLocked()) {
        return SetError(error, ProviderTxErrorCode::WALLET_LOCKED, "Error: Please enter the wallet passphrase with walletpassphrase first.");
    }

    CProUpRegTx ptx;
    ptx.nVersion = CProUpRegTx::CURRENT_VERSION;
    ptx.proTxHash = request.pro_tx_hash;

    CDeterministicMNCPtr dmn;
    {
        // A new block removes an update from the mempool and changes the list. With cs_main, this can't happen in between.
        LOCK2(cs_main, mempool.cs);
        dmn = deterministicMNManager->GetListAtChainTip().GetMN(ptx.proTxHash);
        if (dmn && request.refuse_if_pending && IsRegistrarUpdatePending(ptx.proTxHash)) {
            return SetError(error, ProviderTxErrorCode::UPDATE_PENDING, "another update of this masternode is not in a block yet");
        }
    }
    if (!dmn) {
        return SetError(error, ProviderTxErrorCode::MASTERNODE_NOT_FOUND, strprintf("masternode %s not found", ptx.proTxHash.ToString()));
    }
    ptx.pubKeyOperator = request.operator_key ? *request.operator_key : dmn->pdmnState->pubKeyOperator.Get();
    ptx.keyIDVoting = request.voting_key ? *request.voting_key : dmn->pdmnState->keyIDVoting;
    ptx.scriptPayout = dmn->pdmnState->scriptPayout;

    CTxDestination payoutDest;
    ExtractDestination(ptx.scriptPayout, payoutDest);
    if (request.payout) {
        payoutDest = *request.payout;
        if (!IsValidDestination(payoutDest)) {
            return SetError(error, ProviderTxErrorCode::INVALID_PAYOUT, "invalid payout address");
        }
        ptx.scriptPayout = GetScriptForDestination(payoutDest);
    }

    CKey keyOwner;
    if (!wallet.GetKey(dmn->pdmnState->keyIDOwner, keyOwner)) {
        return SetError(error, ProviderTxErrorCode::OWNER_KEY_MISSING, strprintf("Private key for owner address %s not found in your wallet", EncodeDestination(dmn->pdmnState->keyIDOwner)));
    }

    CTxDestination feeSource = payoutDest;
    if (request.fee_source) {
        feeSource = *request.fee_source;
        if (!IsValidDestination(feeSource)) {
            return SetError(error, ProviderTxErrorCode::INVALID_FEE_SOURCE, "invalid fee source address");
        }
    }

    CMutableTransaction tx;
    tx.nVersion = 3;
    tx.nType = TRANSACTION_PROVIDER_UPDATE_REGISTRAR;
    // make sure we get enough fees added
    ptx.vchSig.resize(65);
    SetTxPayload(tx, ptx);
    if (!FundSpecialTx(wallet, tx, feeSource, error)) return false;

    ptx.inputsHash = CalcTxInputsHash(tx);
    ptx.vchSig.clear();
    if (!CHashSigner::SignHash(::SerializeHash(ptx), keyOwner, ptx.vchSig)) {
        return SetError(error, ProviderTxErrorCode::SIGNING_FAILED, "failed to sign special tx");
    }
    SetTxPayload(tx, ptx);

    return SignAndSendSpecialTx(wallet, tx, tx_out, error);
}

#endif // ENABLE_WALLET
