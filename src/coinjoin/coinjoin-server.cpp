// Copyright (c) 2014-2021 The Dash Core developers
// Copyright (c) 2026-2026 The GoByte Core developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <coinjoin/coinjoin-server.h>

#include <consensus/validation.h>
#include <core_io.h>
#include <init.h>
#include <masternode/activemasternode.h>
#include <masternode/masternode-meta.h>
#include <masternode/masternode-sync.h>
#include <net_processing.h>
#include <netmessagemaker.h>
#include <script/interpreter.h>
#include <txmempool.h>
#include <util.h>
#include <utilmoneystr.h>
#include <validation.h>
#include <version.h>

#include <llmq/quorums_instantsend.h>

#include <univalue.h>

#include <algorithm>

CCoinJoinServer coinJoinServer;

void CCoinJoinServer::ProcessMessage(CNode* pfrom, const std::string& strCommand, CDataStream& vRecv, CConnman& connman, bool enable_bip61)
{
    if (!fMasternodeMode) return;
    if (!masternodeSync.IsBlockchainSynced()) return;

    if (strCommand == NetMsgType::DSACCEPT) {
        if (pfrom->nVersion < MIN_COINJOIN_PEER_PROTO_VERSION) {
            LogPrint(BCLog::COINJOIN, "DSACCEPT -- peer=%d using obsolete version %i\n", pfrom->GetId(), pfrom->nVersion);
            if (enable_bip61) {
                connman.PushMessage(pfrom, CNetMsgMaker(pfrom->GetSendVersion()).Make(NetMsgType::REJECT, strCommand, REJECT_OBSOLETE, strprintf("Version must be %d or greater", MIN_COINJOIN_PEER_PROTO_VERSION)));
            }
            PushStatus(pfrom, STATUS_REJECTED, ERR_VERSION, connman);
            return;
        }

        if (WITH_LOCK(cs_coinjoin, return IsSessionReady())) {
            // too many users in this session already, reject new ones
            LogPrint(BCLog::COINJOIN, "DSACCEPT -- queue is already full!\n");
            PushStatus(pfrom, STATUS_REJECTED, ERR_QUEUE_FULL, connman);
            return;
        }

        CCoinJoinAccept dsa;
        vRecv >> dsa;

        LogPrint(BCLog::COINJOIN, "DSACCEPT -- nDenom %d (%s)  txCollateral %s", dsa.nDenom, CCoinJoin::DenominationToString(dsa.nDenom), dsa.txCollateral.ToString()); /* Continued */

        auto mnList = deterministicMNManager->GetListAtChainTip();
        auto dmn = WITH_LOCK(activeMasternodeInfoCs, return mnList.GetValidMNByCollateral(activeMasternodeInfo.outpoint));
        if (!dmn) {
            PushStatus(pfrom, STATUS_REJECTED, ERR_MN_LIST, connman);
            return;
        }

        if (WITH_LOCK(cs_coinjoin, return m_session_collaterals.empty())) {
            {
                TRY_LOCK(cs_vecqueue, lockRecv);
                if (!lockRecv) return;

                for (const auto& q : vecCoinJoinQueue) {
                    if (WITH_LOCK(activeMasternodeInfoCs, return q.masternodeOutpoint == activeMasternodeInfo.outpoint)) {
                        // refuse to create another queue this often
                        LogPrint(BCLog::COINJOIN, "DSACCEPT -- last dsq is still in queue, refuse to mix\n");
                        PushStatus(pfrom, STATUS_REJECTED, ERR_RECENT, connman);
                        return;
                    }
                }
            }

            int64_t nLastDsq = mmetaman.GetMetaInfo(dmn->proTxHash)->GetLastDsq();
            int64_t nDsqThreshold = mmetaman.GetDsqThreshold(dmn->proTxHash, mnList.GetValidMNsCount());
            if (nLastDsq != 0 && nDsqThreshold > mmetaman.GetDsqCount()) {
                if (fLogIPs) {
                    LogPrint(BCLog::COINJOIN, "DSACCEPT -- last dsq too recent, must wait: peer=%d, addr=%s\n", pfrom->GetId(), pfrom->addr.ToString());
                } else {
                    LogPrint(BCLog::COINJOIN, "DSACCEPT -- last dsq too recent, must wait: peer=%d\n", pfrom->GetId());
                }
                PushStatus(pfrom, STATUS_REJECTED, ERR_RECENT, connman);
                return;
            }
        }

        PoolMessage nMessageID = MSG_NOERR;

        bool fResult = nSessionID == 0 ? CreateNewSession(dsa, nMessageID, connman)
                                       : AddUserToExistingSession(dsa, nMessageID);
        if (fResult) {
            LogPrint(BCLog::COINJOIN, "DSACCEPT -- is compatible, please submit!\n");
            PushStatus(pfrom, STATUS_ACCEPTED, nMessageID, connman);
            return;
        } else {
            LogPrint(BCLog::COINJOIN, "DSACCEPT -- not compatible with existing transactions!\n");
            PushStatus(pfrom, STATUS_REJECTED, nMessageID, connman);
            return;
        }

    } else if (strCommand == NetMsgType::DSQUEUE) {
        if (pfrom->nVersion < MIN_COINJOIN_PEER_PROTO_VERSION) {
            LogPrint(BCLog::COINJOIN, "DSQUEUE -- peer=%d using obsolete version %i\n", pfrom->GetId(), pfrom->nVersion);
            if (enable_bip61) {
                connman.PushMessage(pfrom, CNetMsgMaker(pfrom->GetSendVersion()).Make(NetMsgType::REJECT, strCommand, REJECT_OBSOLETE, strprintf("Version must be %d or greater", MIN_COINJOIN_PEER_PROTO_VERSION)));
            }
            return;
        }

        CCoinJoinQueue dsq;
        vRecv >> dsq;

        {
            TRY_LOCK(cs_vecqueue, lockRecv);
            if (!lockRecv) return;

            // process every dsq only once
            for (const auto& q : vecCoinJoinQueue) {
                if (q == dsq) {
                    return;
                }
                if (q.fReady == dsq.fReady && q.masternodeOutpoint == dsq.masternodeOutpoint) {
                    // no way the same mn can send another dsq with the same readiness this soon
                    LogPrint(BCLog::COINJOIN, "DSQUEUE -- Peer %s is sending WAY too many dsq messages for a masternode with collateral %s\n", pfrom->GetLogString(), dsq.masternodeOutpoint.ToStringShort());
                    return;
                }
            }
        } // cs_vecqueue

        LogPrint(BCLog::COINJOIN, "DSQUEUE -- %s new\n", dsq.ToString());

        if (dsq.IsTimeOutOfBounds()) return;

        auto mnList = deterministicMNManager->GetListAtChainTip();
        auto dmn = mnList.GetValidMNByCollateral(dsq.masternodeOutpoint);
        if (!dmn) return;

        if (!dsq.CheckSignature(dmn->pdmnState->pubKeyOperator.Get())) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 10);
            return;
        }

        if (!dsq.fReady) {
            int64_t nLastDsq = mmetaman.GetMetaInfo(dmn->proTxHash)->GetLastDsq();
            int64_t nDsqThreshold = mmetaman.GetDsqThreshold(dmn->proTxHash, mnList.GetValidMNsCount());
            LogPrint(BCLog::COINJOIN, "DSQUEUE -- nLastDsq: %d  nDsqThreshold: %d  nDsqCount: %d\n", nLastDsq, nDsqThreshold, mmetaman.GetDsqCount());
            // don't allow a few nodes to dominate the queuing process
            if (nLastDsq != 0 && nDsqThreshold > mmetaman.GetDsqCount()) {
                LogPrint(BCLog::COINJOIN, "DSQUEUE -- Masternode %s is sending too many dsq messages\n", dmn->pdmnState->addr.ToString());
                return;
            }
            mmetaman.AllowMixing(dmn->proTxHash);

            LogPrint(BCLog::COINJOIN, "DSQUEUE -- new CoinJoin queue (%s) from masternode %s\n", dsq.ToString(), dmn->pdmnState->addr.ToString());

            TRY_LOCK(cs_vecqueue, lockRecv);
            if (!lockRecv) return;
            vecCoinJoinQueue.push_back(dsq);
            dsq.Relay(connman);
        }

    } else if (strCommand == NetMsgType::DSVIN) {
        if (pfrom->nVersion < MIN_COINJOIN_PEER_PROTO_VERSION) {
            LogPrint(BCLog::COINJOIN, "DSVIN -- peer=%d using obsolete version %i\n", pfrom->GetId(), pfrom->nVersion);
            if (enable_bip61) {
                connman.PushMessage(pfrom, CNetMsgMaker(pfrom->GetSendVersion()).Make(NetMsgType::REJECT, strCommand, REJECT_OBSOLETE, strprintf("Version must be %d or greater", MIN_COINJOIN_PEER_PROTO_VERSION)));
            }
            PushStatus(pfrom, STATUS_REJECTED, ERR_VERSION, connman);
            return;
        }

        // do we have enough users in the current session?
        if (!WITH_LOCK(cs_coinjoin, return IsSessionReady())) {
            LogPrint(BCLog::COINJOIN, "DSVIN -- session not complete!\n");
            PushStatus(pfrom, STATUS_REJECTED, ERR_SESSION, connman);
            return;
        }

        CCoinJoinEntry entry;
        vRecv >> entry;

        LogPrint(BCLog::COINJOIN, "DSVIN -- txCollateral %s", entry.txCollateral->ToString()); /* Continued */

        PoolMessage nMessageID = MSG_NOERR;

        entry.addr = pfrom->addr;
        if (AddEntry(connman, entry, nMessageID)) {
            PushStatus(pfrom, STATUS_ACCEPTED, nMessageID, connman);
            CheckPool(connman);
            WITH_LOCK(cs_coinjoin, RelayStatus(STATUS_ACCEPTED, connman));
        } else {
            PushStatus(pfrom, STATUS_REJECTED, nMessageID, connman);
        }

    } else if (strCommand == NetMsgType::DSSIGNFINALTX) {
        if (pfrom->nVersion < MIN_COINJOIN_PEER_PROTO_VERSION) {
            LogPrint(BCLog::COINJOIN, "DSSIGNFINALTX -- peer=%d using obsolete version %i\n", pfrom->GetId(), pfrom->nVersion);
            if (enable_bip61) {
                connman.PushMessage(pfrom, CNetMsgMaker(pfrom->GetSendVersion()).Make(NetMsgType::REJECT, strCommand, REJECT_OBSOLETE, strprintf("Version must be %d or greater", MIN_COINJOIN_PEER_PROTO_VERSION)));
            }
            return;
        }

        // A peer without an entry in this session must not be able to abort it
        int session_id;
        {
            LOCK(cs_coinjoin);
            if (nState != POOL_STATE_SIGNING) {
                LogPrint(BCLog::COINJOIN, "DSSIGNFINALTX -- wrong state, nState=%d, peer=%d\n", nState, pfrom->GetId());
                PushStatus(pfrom, STATUS_REJECTED, ERR_SESSION, connman);
                return;
            }
            if (std::none_of(vecEntries.begin(), vecEntries.end(), [&](const CCoinJoinEntry& entry) { return entry.addr == pfrom->addr; })) {
                LogPrint(BCLog::COINJOIN, "DSSIGNFINALTX -- not a participant, peer=%d\n", pfrom->GetId());
                PushStatus(pfrom, STATUS_REJECTED, ERR_INVALID_INPUT, connman);
                return;
            }
            session_id = nSessionID;
        }

        std::vector<CTxIn> vecTxIn;
        vRecv >> LIMITED_VECTOR(vecTxIn, COINJOIN_MESSAGE_MAX_SIZE);

        LogPrint(BCLog::COINJOIN, "DSSIGNFINALTX -- vecTxIn.size() %s\n", vecTxIn.size());

        {
            LOCK(cs_coinjoin);
            // Apply the whole message in one critical section, against the signing session it was
            // checked for above. The lock was released while the body was decoded, and releasing it
            // between inputs would let a timeout reset the session halfway through one sender's
            // already-received signatures, after charging that sender as a non-signer.
            if (nSessionID != session_id || nState != POOL_STATE_SIGNING) {
                LogPrint(BCLog::COINJOIN, "DSSIGNFINALTX -- session %d is no longer signing, peer=%d\n", session_id, pfrom->GetId());
                PushStatus(pfrom, STATUS_REJECTED, ERR_SESSION, connman);
                return;
            }
            int nTxInIndex = 0;
            int nTxInsCount = (int)vecTxIn.size();

            for (const auto& txin : vecTxIn) {
                nTxInIndex++;
                if (!AddScriptSig(txin)) {
                    LogPrint(BCLog::COINJOIN, "DSSIGNFINALTX -- AddScriptSig() failed at %d/%d, session: %d\n", nTxInIndex, nTxInsCount, session_id);
                    RelayStatus(STATUS_REJECTED, connman);
                    return;
                }
                LogPrint(BCLog::COINJOIN, "DSSIGNFINALTX -- AddScriptSig() %d/%d success\n", nTxInIndex, nTxInsCount);
            }
        }
        // all is good
        CheckPool(connman);
    }
}

void CCoinJoinServer::SetNull()
{
    AssertLockHeld(cs_coinjoin);
    // MN side
    m_session_collaterals.Clear();

    CCoinJoinBaseSession::SetNull();
    CCoinJoinBaseManager::SetNull();
}

//
// Check the mixing progress and send client updates if a Masternode
//
void CCoinJoinServer::CheckPool(CConnman& connman)
{
    if (!fMasternodeMode) return;

    AssertLockNotHeld(cs_coinjoin);

    // Both the scheduler thread and the message-handling thread get here. Skip the round if the
    // other one is already in it rather than blocking the message handling behind its mempool work:
    // whichever thread holds the lock is performing the same check we would.
    TRY_LOCK(cs_check_pool, lock_check_pool);
    if (!lock_check_pool) return;

    // Every decision below reads several pieces of session state at once, so take them as one snapshot
    const PoolSnapshot snap = GetPoolSnapshot();

    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CheckPool -- entries count %lu\n", snap.entries);

    // If we have an entry for each collateral, then create final tx
    if (snap.state == POOL_STATE_ACCEPTING_ENTRIES && snap.entries == snap.collaterals) {
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CheckPool -- FINALIZE TRANSACTIONS\n");
        CreateFinalTransaction(connman, snap.session_id, false /* charge_fees */);
        return;
    }

    // Check for Time Out
    // If we timed out while accepting entries, then if we have more than minimum, create final tx
    if (snap.state == POOL_STATE_ACCEPTING_ENTRIES && CCoinJoinServer::HasTimedOut() && snap.entries >= static_cast<size_t>(CCoinJoin::GetMinPoolParticipants())) {
        // Punish misbehaving participants and try to complete this session ignoring them
        CreateFinalTransaction(connman, snap.session_id, true /* charge_fees */);
        return;
    }

    // If we have all of the signatures, try to compile the transaction
    if (snap.state == POOL_STATE_SIGNING && snap.signatures_complete) {
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CheckPool -- SIGNING\n");
        CommitFinalTransaction(connman, snap.session_id);
        return;
    }
}

CCoinJoinServer::PoolSnapshot CCoinJoinServer::GetPoolSnapshot() const
{
    LOCK(cs_coinjoin);
    PoolSnapshot snap;
    snap.session_id = nSessionID;
    snap.state = nState;
    snap.entries = vecEntries.size();
    snap.collaterals = m_session_collaterals.size();
    snap.signatures_complete = IsSignaturesComplete();
    return snap;
}

void CCoinJoinServer::CreateFinalTransaction(CConnman& connman, int session_id, bool charge_fees)
{
    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CreateFinalTransaction -- FINALIZE TRANSACTIONS\n");

    CTransactionRef collateral_to_charge;
    {
        LOCK(cs_coinjoin);

        // The decision to finalize came from a snapshot taken before this lock, so make sure it still describes an
        // eligible live session
        if (nSessionID != session_id || nState != POOL_STATE_ACCEPTING_ENTRIES) {
            LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CreateFinalTransaction -- session changed, not finalizing\n");
            return;
        }
        if (vecEntries.size() < static_cast<size_t>(CCoinJoin::GetMinPoolParticipants())) {
            LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CreateFinalTransaction -- session no longer eligible, entries=%d\n", vecEntries.size());
            return;
        }

        // Selecting the offenders and moving to signing below happen under one lock, so a
        // participant whose entry commits before the cutoff can no longer be charged as missing.
        if (charge_fees) {
            collateral_to_charge = SelectCollateralToCharge();
        }

        CMutableTransaction txNew;

        // make our new transaction
        for (const auto& entry : vecEntries) {
            for (const auto& txout : entry.vecTxOut) {
                txNew.vout.push_back(txout);
            }
            for (const auto& txdsin : entry.vecTxDSIn) {
                txNew.vin.push_back(txdsin);
            }
        }

        sort(txNew.vin.begin(), txNew.vin.end(), CompareInputBIP69());
        sort(txNew.vout.begin(), txNew.vout.end(), CompareOutputBIP69());

        finalMutableTransaction = txNew;
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CreateFinalTransaction -- finalMutableTransaction=%s", txNew.ToString()); /* Continued */

        // request signatures from clients
        SetState(POOL_STATE_SIGNING);
        RelayFinalTransaction(finalMutableTransaction, connman);
    }

    if (collateral_to_charge) {
        ConsumeReservedCollateral(connman, collateral_to_charge);
    }
}

void CCoinJoinServer::CommitFinalTransaction(CConnman& connman, int session_id)
{
    if (!fMasternodeMode) return; // check and relay final tx only on masternode

    CTransactionRef finalTransaction;
    std::vector<CService> participants;
    std::vector<CTransactionRef> collaterals;
    {
        LOCK(cs_coinjoin);
        // Committing a session that is already gone would push a cleared finalMutableTransaction
        // through ATMP and notify the participants of a failure that never happened.
        if (nSessionID != session_id || nState != POOL_STATE_SIGNING) {
            LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CommitFinalTransaction -- session %d is gone, not committing\n", session_id);
            return;
        }
        finalTransaction = MakeTransactionRef(finalMutableTransaction);
        participants = GetParticipantAddrs();
        collaterals = m_session_collaterals.txs();
    }
    uint256 hashTx = finalTransaction->GetHash();

    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CommitFinalTransaction -- finalTransaction=%s", finalTransaction->ToString()); /* Continued */

    {
        // See if the transaction is valid
        TRY_LOCK(cs_main, lockMain);
        CValidationState validationState;
        mempool.PrioritiseTransaction(hashTx, 0.1 * COIN);
        if (!lockMain || !AcceptToMemoryPool(mempool, validationState, finalTransaction, nullptr /* pfMissingInputs */, false /* bypass_limits */, maxTxFee /* nAbsurdFee */)) {
            LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CommitFinalTransaction -- AcceptToMemoryPool() error: Transaction not valid\n");
            // not much we can do in this case, just notify clients
            RelayCompletedTransaction(connman, session_id, participants, ERR_INVALID_TX);
            ResetSigningSessionIfCurrent(session_id);
            return;
        }
    }

    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CommitFinalTransaction -- CREATING DSTX\n");

    // create and sign masternode dstx transaction
    if (!CCoinJoin::GetDSTX(hashTx)) {
        CCoinJoinBroadcastTx dstxNew(finalTransaction, WITH_LOCK(activeMasternodeInfoCs, return activeMasternodeInfo.outpoint), GetAdjustedTime());
        dstxNew.Sign();
        CCoinJoin::AddDSTX(dstxNew);
    }

    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CommitFinalTransaction -- TRANSMITTING DSTX\n");

    CInv inv(MSG_DSTX, hashTx);
    connman.RelayInv(inv);

    // Tell the clients it was successful
    RelayCompletedTransaction(connman, session_id, participants, MSG_SUCCESS);

    // Randomly charge clients
    ChargeRandomFees(connman, collaterals);

    // Reset
    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CommitFinalTransaction -- COMPLETED -- RESETTING\n");
    ResetSigningSessionIfCurrent(session_id);
}

//
// Charge clients a fee if they're abusive
//
// Why bother? CoinJoin uses collateral to ensure abuse to the process is kept to a minimum.
// The submission and signing stages are completely separate. In the cases where
// a client submits a transaction then refused to sign, there must be a cost. Otherwise they
// would be able to do this over and over again and bring the mixing to a halt.
//
// How does this work? Messages to Masternodes come in via NetMsgType::DSVIN, these require a valid collateral
// transaction for the client to be able to enter the pool. This transaction is kept by the Masternode
// until the transaction is either complete or fails.
//
// Select one offender while cs_coinjoin still binds the state, entries and collaterals to the
// same session. The caller must close the relevant admission path before releasing the lock and
// consuming the returned collateral, so a late entry or signature cannot make the snapshot stale.
// The returned collateral stays reserved until ConsumeReservedCollateral() has run.
//
CTransactionRef CCoinJoinServer::SelectCollateralToCharge()
{
    AssertLockHeld(cs_coinjoin);

    // we don't need to charge collateral for every offence.
    if (GetRandInt(100) > 33) return nullptr;

    std::vector<CTransactionRef> vecOffendersCollaterals;
    const PoolState state{nState};
    const size_t nSessionCollaterals{m_session_collaterals.size()};

    if (state == POOL_STATE_ACCEPTING_ENTRIES) {
        for (const auto& txCollateral : m_session_collaterals.txs()) {
            const bool fFound = std::any_of(vecEntries.begin(), vecEntries.end(), [&txCollateral](const CCoinJoinEntry& entry) { return *entry.txCollateral == *txCollateral; });

            // This queue entry didn't send us the promised transaction
            if (!fFound) {
                LogPrint(BCLog::COINJOIN, "CCoinJoinServer::SelectCollateralToCharge -- found uncooperative node (didn't send transaction), found offence\n");
                vecOffendersCollaterals.push_back(txCollateral);
            }
        }
    } else if (state == POOL_STATE_SIGNING) {
        // who didn't sign?
        for (const auto& entry : vecEntries) {
            if (std::any_of(entry.vecTxDSIn.begin(), entry.vecTxDSIn.end(), [](const CTxDSIn& txdsin) { return !txdsin.fHasSig; })) {
                LogPrint(BCLog::COINJOIN, "CCoinJoinServer::SelectCollateralToCharge -- found uncooperative node (didn't sign), found offence\n");
                vecOffendersCollaterals.push_back(entry.txCollateral);
            }
        }
    }

    // no offences found
    if (vecOffendersCollaterals.empty()) return nullptr;

    // mostly offending? Charge sometimes
    if (vecOffendersCollaterals.size() >= nSessionCollaterals - 1 && GetRandInt(100) > 33) return nullptr;

    // everyone is an offender? That's not right
    if (vecOffendersCollaterals.size() >= nSessionCollaterals) return nullptr;

    // charge one of the offenders randomly
    Shuffle(vecOffendersCollaterals.begin(), vecOffendersCollaterals.end(), FastRandomContext());

    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::SelectCollateralToCharge -- found uncooperative node (didn't %s transaction), charging fees: %s", /* Continued */
        (state == POOL_STATE_SIGNING) ? "sign" : "send", vecOffendersCollaterals[0]->ToString());
    m_collaterals_being_charged.push_back(vecOffendersCollaterals[0]);
    return vecOffendersCollaterals[0];
}

/*
    Charge the collateral randomly.
    Mixing is completely free, to pay miners we randomly pay the collateral of users.

    Collateral Fee Charges:

    Being that mixing has "no fees" we need to have some kind of cost associated
    with using it to stop abuse. Otherwise it could serve as an attack vector and
    allow endless transaction that would bloat GoByte and make it unusable. To
    stop these kinds of attacks 1 in 10 successful transactions are charged. This
    adds up to a cost of 0.001DRK per transaction on average.
*/
void CCoinJoinServer::ChargeRandomFees(CConnman& connman, const std::vector<CTransactionRef>& collaterals)
{
    if (!fMasternodeMode) return;

    for (const auto& txCollateral : collaterals) {
        if (GetRandInt(100) > 10) return;
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::ChargeRandomFees -- charging random fees, txCollateral=%s", txCollateral->ToString()); /* Continued */
        ConsumeCollateral(connman, txCollateral);
    }
}

void CCoinJoinServer::ConsumeCollateral(CConnman& connman, const CTransactionRef& txref)
{
    LOCK(cs_main);
    CValidationState validationState;
    if (!AcceptToMemoryPool(mempool, validationState, txref, nullptr /* pfMissingInputs */, false /* bypass_limits */, 0 /* nAbsurdFee */)) {
        LogPrint(BCLog::COINJOIN, "%s -- AcceptToMemoryPool failed\n", __func__);
    } else {
        connman.RelayTransaction(*txref);
        LogPrint(BCLog::COINJOIN, "%s -- Collateral was consumed\n", __func__);
    }
}

void CCoinJoinServer::ConsumeReservedCollateral(CConnman& connman, const CTransactionRef& txref)
{
    AssertLockNotHeld(cs_coinjoin);
    ConsumeCollateral(connman, txref);

    // From here on the mempool, not the reservation, keeps a consumed collateral out of new sessions.
    LOCK(cs_coinjoin);
    const auto it = std::find(m_collaterals_being_charged.begin(), m_collaterals_being_charged.end(), txref);
    if (it != m_collaterals_being_charged.end()) m_collaterals_being_charged.erase(it);
}

bool CCoinJoinServer::SpendsCollateralBeingCharged(const CMutableTransaction& txCollateral) const
{
    AssertLockHeld(cs_coinjoin);
    for (const auto& charged : m_collaterals_being_charged) {
        for (const auto& charged_in : charged->vin) {
            for (const auto& txin : txCollateral.vin) {
                if (txin.prevout == charged_in.prevout) return true;
            }
        }
    }
    return false;
}

void CCoinJoinServer::ConsumeCollateralIfCurrentSession(CConnman& connman, int session_id, int session_denom, const CTransactionRef& txref)
{
    // Validation of an entry runs without cs_coinjoin (it needs cs_main), so by the time we get here the scheduler
    // thread may have timed the session out and started another one. Charging then would spend the collateral of a
    // participant that is no longer in any session - it may even be a replay of an innocent participant's collateral.
    bool fStillCurrent;
    {
        LOCK(cs_coinjoin);
        fStillCurrent = IsCurrentSession(session_id, session_denom, POOL_STATE_ACCEPTING_ENTRIES) && HasSessionCollateral(txref);
        if (fStillCurrent) m_collaterals_being_charged.push_back(txref);
    }
    if (!fStillCurrent) {
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::%s -- session changed or unknown collateral, not consuming %s\n", __func__, txref->GetHash().ToString());
        return;
    }
    ConsumeReservedCollateral(connman, txref);
}

bool CCoinJoinServer::IsCurrentSession(int session_id, int session_denom, PoolState state) const
{
    AssertLockHeld(cs_coinjoin);
    return nSessionID == session_id && nSessionDenom == session_denom && nState == state;
}

bool CCoinJoinServer::HasSessionCollateral(const CTransactionRef& txref) const
{
    AssertLockHeld(cs_coinjoin);
    return std::any_of(m_session_collaterals.txs().begin(), m_session_collaterals.txs().end(), [&txref](const CTransactionRef& ref) { return *ref == *txref; });
}

bool CCoinJoinServer::HasTimedOut() const
{
    if (!fMasternodeMode) return false;

    if (nState == POOL_STATE_IDLE) return false;

    int nTimeout = (nState == POOL_STATE_SIGNING) ? COINJOIN_SIGNING_TIMEOUT : COINJOIN_QUEUE_TIMEOUT;

    return GetTime() - nTimeLastSuccessfulStep >= nTimeout;
}

bool ShouldResetTimedOutSession(const CoinJoinSessionProgress& session)
{
    if (!session.timed_out) return false;

    const bool can_advance{(session.state == POOL_STATE_QUEUE && session.queue_ready) ||
                           (session.state == POOL_STATE_ACCEPTING_ENTRIES &&
                            (session.entries == session.collaterals ||
                             session.entries >= static_cast<size_t>(CCoinJoin::GetMinPoolParticipants()))) ||
                           (session.state == POOL_STATE_SIGNING && session.signatures_complete)};
    return !can_advance;
}

//
// Check for extraneous timeout
//
void CCoinJoinServer::CheckTimeout(CConnman& connman)
{
    if (!fMasternodeMode) return;

    CheckQueue();

    // CheckPool can be finalizing or committing on the message-handling thread. Skipping this tick
    // keeps timeout reset and finalization/commit single-flight without blocking the scheduler.
    TRY_LOCK(cs_check_pool, lock_check_pool);
    if (!lock_check_pool) return;

    CTransactionRef collateral_to_charge;
    {
        LOCK(cs_coinjoin);

        // Decide while holding the lock so selecting an offender and closing the session form one
        // atomic cutoff for late entries and signatures.
        // CheckForCompleteQueue() and CheckPool() run before this method on the scheduler thread,
        // but a final collateral, entry, or signature can arrive after their snapshots. The
        // message-handling thread then skips its own CheckPool() if this scheduler tick still holds
        // cs_check_pool. A session that can now advance takes priority over resetting it; the next
        // scheduler tick will perform the transition, finalization, or commit.
        CoinJoinSessionProgress session;
        session.state = nState;
        session.timed_out = CCoinJoinServer::HasTimedOut();
        session.queue_ready = IsSessionReady();
        session.entries = vecEntries.size();
        session.collaterals = m_session_collaterals.size();
        session.signatures_complete = IsSignaturesComplete();
        if (!ShouldResetTimedOutSession(session)) return;

        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CheckTimeout -- %s timed out -- resetting\n",
            (nState == POOL_STATE_SIGNING) ? "Signing" : "Session");
        collateral_to_charge = SelectCollateralToCharge();
        SetNull();
    }

    if (collateral_to_charge) {
        ConsumeReservedCollateral(connman, collateral_to_charge);
    }
}

/*
    Check to see if we're ready for submissions from clients
    After receiving multiple dsa messages, the queue will switch to "accepting entries"
    which is the active state right before merging the transaction
*/
void CCoinJoinServer::CheckForCompleteQueue(CConnman& connman)
{
    if (!fMasternodeMode) return;

    int session_denom;
    size_t participants;
    {
        LOCK(cs_coinjoin);
        if (nState != POOL_STATE_QUEUE || !IsSessionReady()) return;

        SetState(POOL_STATE_ACCEPTING_ENTRIES);
        session_denom = nSessionDenom;
        participants = m_session_collaterals.size();
    }

    CCoinJoinQueue dsq(session_denom, WITH_LOCK(activeMasternodeInfoCs, return activeMasternodeInfo.outpoint), GetAdjustedTime(), true);
    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CheckForCompleteQueue -- queue is ready, signing and relaying (%s) " /* Continued */
                              "with %d participants\n",
        dsq.ToString(), participants);
    dsq.Sign();
    dsq.Relay(connman);
}

// Check to make sure a given input matches an input in the pool and its scriptSig is valid
bool CCoinJoinServer::IsInputScriptSigValid(const CTxIn& txin) const
{
    AssertLockHeld(cs_coinjoin);
    CMutableTransaction txNew;
    txNew.vin.clear();
    txNew.vout.clear();

    int i = 0;
    int nTxInIndex = -1;
    CScript sigPubKey = CScript();

    for (const auto& entry : vecEntries) {
        for (const auto& txout : entry.vecTxOut) {
            txNew.vout.push_back(txout);
        }
        for (const auto& txdsin : entry.vecTxDSIn) {
            txNew.vin.push_back(txdsin);

            if (txdsin.prevout == txin.prevout) {
                nTxInIndex = i;
                sigPubKey = txdsin.prevPubKey;
            }
            i++;
        }
    }

    if (nTxInIndex >= 0) { // might have to do this one input at a time?
        txNew.vin[nTxInIndex].scriptSig = txin.scriptSig;
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::IsInputScriptSigValid -- verifying scriptSig %s\n", ScriptToAsmStr(txin.scriptSig).substr(0, 24));
        // TODO we're using amount=0 here but we should use the correct amount. This works because GoByte ignores the amount while signing/verifying (only used in Bitcoin/Segwit)
        if (!VerifyScript(txNew.vin[nTxInIndex].scriptSig, sigPubKey, SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_STRICTENC, MutableTransactionSignatureChecker(&txNew, nTxInIndex, 0))) {
            LogPrint(BCLog::COINJOIN, "CCoinJoinServer::IsInputScriptSigValid -- VerifyScript() failed on input %d\n", nTxInIndex);
            return false;
        }
    } else {
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::IsInputScriptSigValid -- Failed to find matching input in pool, %s\n", txin.ToString());
        return false;
    }

    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::IsInputScriptSigValid -- Successfully validated input and scriptSig\n");
    return true;
}

//
// Add a client's transaction inputs/outputs to the pool
//
bool CCoinJoinServer::AddEntry(CConnman& connman, const CCoinJoinEntry& entry, PoolMessage& nMessageIDRet)
{
    if (!fMasternodeMode) return false;

    int session_id;
    int session_denom;
    {
        LOCK(cs_coinjoin);
        if (nSessionID == 0 || nState != POOL_STATE_ACCEPTING_ENTRIES) {
            nMessageIDRet = ERR_SESSION;
            return false;
        }
        if (vecEntries.size() >= m_session_collaterals.size()) {
            LogPrint(BCLog::COINJOIN, "CCoinJoinServer::%s -- ERROR: entries is full!\n", __func__);
            nMessageIDRet = ERR_ENTRIES_FULL;
            return false;
        }
        session_id = nSessionID;
        session_denom = nSessionDenom;
    }

    if (!CCoinJoin::IsCollateralValid(*entry.txCollateral)) {
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::%s -- ERROR: collateral not valid!\n", __func__);
        nMessageIDRet = ERR_INVALID_COLLATERAL;
        return false;
    }

    if (entry.vecTxDSIn.size() > COINJOIN_ENTRY_MAX_SIZE) {
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::%s -- ERROR: too many inputs! %d/%d\n", __func__, entry.vecTxDSIn.size(), COINJOIN_ENTRY_MAX_SIZE);
        nMessageIDRet = ERR_MAXIMUM;
        ConsumeCollateralIfCurrentSession(connman, session_id, session_denom, entry.txCollateral);
        return false;
    }

    std::vector<CTxIn> vin;
    for (const auto& txin : entry.vecTxDSIn) {
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::%s -- txin=%s\n", __func__, txin.ToString());

        vin.emplace_back(txin);
    }

    bool fConsumeCollateral{false};
    if (!IsValidInOuts(vin, entry.vecTxOut, session_denom, nMessageIDRet, &fConsumeCollateral)) {
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::%s -- ERROR! IsValidInOuts() failed: %s\n", __func__, CCoinJoin::GetMessageByID(nMessageIDRet));
        if (fConsumeCollateral) {
            ConsumeCollateralIfCurrentSession(connman, session_id, session_denom, entry.txCollateral);
        }
        return false;
    }

    {
        LOCK(cs_coinjoin);
        // The checks above ran without the lock, so the session can be another one now
        if (!IsCurrentSession(session_id, session_denom, POOL_STATE_ACCEPTING_ENTRIES)) {
            nMessageIDRet = ERR_SESSION;
            return false;
        }
        if (vecEntries.size() >= m_session_collaterals.size()) {
            nMessageIDRet = ERR_ENTRIES_FULL;
            return false;
        }
        for (const auto& txin : vin) {
            for (const auto& inner_entry : vecEntries) {
                if (std::any_of(inner_entry.vecTxDSIn.begin(), inner_entry.vecTxDSIn.end(), [&txin](const CTxDSIn& txdsin) { return txdsin.prevout == txin.prevout; })) {
                    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::%s -- ERROR: already have this txin in entries\n", __func__);
                    nMessageIDRet = ERR_ALREADY_HAVE;
                    // Two peers sent the same input? Can't really say who is the malicious one here,
                    // could be that someone is picking someone else's inputs randomly trying to force
                    // collateral consumption. Do not punish.
                    return false;
                }
            }
        }
        vecEntries.push_back(entry);
    }

    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::%s -- adding entry %d of %d required\n", __func__, GetEntriesCount(), CCoinJoin::GetMaxPoolParticipants());
    nMessageIDRet = MSG_ENTRIES_ADDED;

    return true;
}

bool CCoinJoinServer::AddScriptSig(const CTxIn& txinNew)
{
    AssertLockHeld(cs_coinjoin);
    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::AddScriptSig -- scriptSig=%s\n", ScriptToAsmStr(txinNew.scriptSig).substr(0, 24));

    for (const auto& entry : vecEntries) {
        for (const auto& txdsin : entry.vecTxDSIn) {
            if (txdsin.scriptSig == txinNew.scriptSig) {
                LogPrint(BCLog::COINJOIN, "CCoinJoinServer::AddScriptSig -- already exists\n");
                return false;
            }
        }
    }

    if (!IsInputScriptSigValid(txinNew)) {
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::AddScriptSig -- Invalid scriptSig\n");
        return false;
    }

    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::AddScriptSig -- scriptSig=%s new\n", ScriptToAsmStr(txinNew.scriptSig).substr(0, 24));

    for (auto& txin : finalMutableTransaction.vin) {
        if (txin.prevout == txinNew.prevout && txin.nSequence == txinNew.nSequence) {
            txin.scriptSig = txinNew.scriptSig;
            LogPrint(BCLog::COINJOIN, "CCoinJoinServer::AddScriptSig -- adding to finalMutableTransaction, scriptSig=%s\n", ScriptToAsmStr(txinNew.scriptSig).substr(0, 24));
        }
    }
    for (auto& entry : vecEntries) {
        if (entry.AddScriptSig(txinNew)) {
            LogPrint(BCLog::COINJOIN, "CCoinJoinServer::AddScriptSig -- adding to entries, scriptSig=%s\n", ScriptToAsmStr(txinNew.scriptSig).substr(0, 24));
            return true;
        }
    }

    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::AddScriptSig -- Couldn't set sig!\n");
    return false;
}

// Check to make sure everything is signed
bool CCoinJoinServer::IsSignaturesComplete() const
{
    AssertLockHeld(cs_coinjoin);
    for (const auto& entry : vecEntries) {
        for (const auto& txdsin : entry.vecTxDSIn) {
            if (!txdsin.fHasSig) return false;
        }
    }

    return true;
}

bool CCoinJoinServer::IsAcceptableDSA(const CCoinJoinAccept& dsa, PoolMessage& nMessageIDRet)
{
    if (!fMasternodeMode) return false;

    // is denom even something legit?
    if (!CCoinJoin::IsValidDenomination(dsa.nDenom)) {
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::%s -- denom not valid!\n", __func__);
        nMessageIDRet = ERR_DENOM;
        return false;
    }

    // check collateral
    if (!fUnitTest && !CCoinJoin::IsCollateralValid(dsa.txCollateral)) {
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::%s -- collateral not valid!\n", __func__);
        nMessageIDRet = ERR_INVALID_COLLATERAL;
        return false;
    }

    return true;
}

bool CCoinJoinServer::CreateNewSession(const CCoinJoinAccept& dsa, PoolMessage& nMessageIDRet, CConnman& connman)
{
    if (!fMasternodeMode || nSessionID != 0) return false;

    // new session can only be started in idle mode
    if (nState != POOL_STATE_IDLE) {
        nMessageIDRet = ERR_MODE;
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CreateNewSession -- incompatible mode: nState=%d\n", nState);
        return false;
    }

    if (!IsAcceptableDSA(dsa, nMessageIDRet)) {
        return false;
    }

    int session_id;
    size_t participants;
    {
        LOCK(cs_coinjoin);

        // A scheduler-thread timeout can reset the session via SetNull() between the checks above and taking
        // cs_coinjoin, so revalidate: the session state and the collateral that opened it have to be committed as
        // one unit.
        if (nSessionID != 0 || nState != POOL_STATE_IDLE) {
            nMessageIDRet = ERR_MODE;
            return false;
        }
        if (SpendsCollateralBeingCharged(dsa.txCollateral)) {
            LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CreateNewSession -- collateral is being charged\n");
            nMessageIDRet = ERR_INVALID_COLLATERAL;
            return false;
        }

        // start new session
        nMessageIDRet = MSG_NOERR;
        nSessionID = GetRandInt(999999) + 1;
        nSessionDenom = dsa.nDenom;

        SetState(POOL_STATE_QUEUE);

        m_session_collaterals.Add(dsa.txCollateral);
        session_id = nSessionID;
        participants = m_session_collaterals.size();
    }

    if (!fUnitTest) {
        // broadcast that I'm accepting entries, only if it's the first entry through
        CCoinJoinQueue dsq(dsa.nDenom, WITH_LOCK(activeMasternodeInfoCs, return activeMasternodeInfo.outpoint), GetAdjustedTime(), false);
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CreateNewSession -- signing and relaying new queue: %s\n", dsq.ToString());
        dsq.Sign();
        dsq.Relay(connman);
        WITH_LOCK(cs_vecqueue, vecCoinJoinQueue.push_back(dsq));
    }

    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::CreateNewSession -- new session created, nSessionID: %d  nSessionDenom: %d (%s)  participants: %d  CCoinJoin::GetMaxPoolParticipants(): %d\n",
        session_id, dsa.nDenom, CCoinJoin::DenominationToString(dsa.nDenom), participants, CCoinJoin::GetMaxPoolParticipants());

    return true;
}

bool CCoinJoinServer::AddUserToExistingSession(const CCoinJoinAccept& dsa, PoolMessage& nMessageIDRet)
{
    if (!fMasternodeMode) return false;

    int session_id;
    int session_denom;
    {
        LOCK(cs_coinjoin);
        // we only add new users to an existing session when we are in queue mode
        if (nSessionID == 0 || nState != POOL_STATE_QUEUE) {
            nMessageIDRet = ERR_MODE;
            LogPrint(BCLog::COINJOIN, "CCoinJoinServer::AddUserToExistingSession -- incompatible mode: nState=%d\n", nState);
            return false;
        }
        if (IsSessionReady()) {
            nMessageIDRet = ERR_QUEUE_FULL;
            return false;
        }
        session_id = nSessionID;
        session_denom = nSessionDenom;
    }

    if (!IsAcceptableDSA(dsa, nMessageIDRet)) {
        return false;
    }

    if (dsa.nDenom != session_denom) {
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::AddUserToExistingSession -- incompatible denom %d (%s) != nSessionDenom %d (%s)\n",
            dsa.nDenom, CCoinJoin::DenominationToString(dsa.nDenom), session_denom, CCoinJoin::DenominationToString(session_denom));
        nMessageIDRet = ERR_DENOM;
        return false;
    }

    LOCK(cs_coinjoin);

    // The collateral was checked without the lock. It must never be committed to a session that no longer exists.
    if (!IsCurrentSession(session_id, session_denom, POOL_STATE_QUEUE)) {
        nMessageIDRet = ERR_MODE;
        return false;
    }
    if (IsSessionReady()) {
        nMessageIDRet = ERR_QUEUE_FULL;
        return false;
    }

    // A resent or replayed dsa must not be counted as a new participant; see SessionCollaterals.
    if (const auto prevout = m_session_collaterals.FindCommittedPrevout(dsa.txCollateral)) {
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::AddUserToExistingSession -- collateral %s spends prevout %s already committed to this session\n",
            dsa.txCollateral.GetHash().ToString(), prevout->ToStringShort());
        nMessageIDRet = ERR_ALREADY_HAVE;
        return false;
    }
    if (SpendsCollateralBeingCharged(dsa.txCollateral)) {
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::AddUserToExistingSession -- collateral is being charged\n");
        nMessageIDRet = ERR_INVALID_COLLATERAL;
        return false;
    }

    // count new user as accepted to an existing session

    nMessageIDRet = MSG_NOERR;
    m_session_collaterals.Add(dsa.txCollateral);

    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::AddUserToExistingSession -- new user accepted, nSessionID: %d  nSessionDenom: %d (%s)  participants: %d  CCoinJoin::GetMaxPoolParticipants(): %d\n",
        session_id, session_denom, CCoinJoin::DenominationToString(session_denom), m_session_collaterals.size(), CCoinJoin::GetMaxPoolParticipants());

    return true;
}

// Returns true if either max size has been reached or if the mix timed out and min size was reached
bool CCoinJoinServer::IsSessionReady() const
{
    AssertLockHeld(cs_coinjoin);

    if (nState == POOL_STATE_QUEUE) {
        if ((int)m_session_collaterals.size() >= CCoinJoin::GetMaxPoolParticipants()) {
            return true;
        }
        if (CCoinJoinServer::HasTimedOut() && (int)m_session_collaterals.size() >= CCoinJoin::GetMinPoolParticipants()) {
            return true;
        }
    }
    if (nState == POOL_STATE_ACCEPTING_ENTRIES) {
        return true;
    }
    return false;
}

void CCoinJoinServer::RelayFinalTransaction(const CTransaction& txFinal, CConnman& connman)
{
    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::%s -- nSessionID: %d  nSessionDenom: %d (%s)\n",
        __func__, nSessionID, nSessionDenom, CCoinJoin::DenominationToString(nSessionDenom));

    // final mixing tx with empty signatures should be relayed to mixing participants only
    AssertLockHeld(cs_coinjoin);
    for (const auto& entry : vecEntries) {
        bool fOk = connman.ForNode(entry.addr, [&txFinal, &connman, this](CNode* pnode) {
            CNetMsgMaker msgMaker(pnode->GetSendVersion());
            connman.PushMessage(pnode, msgMaker.Make(NetMsgType::DSFINALTX, nSessionID.load(), txFinal));
            return true;
        });
        if (!fOk) {
            // no such node? maybe this client disconnected or our own connection went down
            RelayStatus(STATUS_REJECTED, connman);
            break;
        }
    }
}

void CCoinJoinServer::PushStatus(CNode* pnode, PoolStatusUpdate nStatusUpdate, PoolMessage nMessageID, CConnman& connman)
{
    if (!pnode) return;
    CCoinJoinStatusUpdate psssup(nSessionID, nState, 0, nStatusUpdate, nMessageID);
    connman.PushMessage(pnode, CNetMsgMaker(pnode->GetSendVersion()).Make(NetMsgType::DSSTATUSUPDATE, psssup));
}

void CCoinJoinServer::RelayStatus(PoolStatusUpdate nStatusUpdate, CConnman& connman, PoolMessage nMessageID)
{
    AssertLockHeld(cs_coinjoin);
    unsigned int nDisconnected{};
    // status updates should be relayed to mixing participants only
    for (const auto& entry : vecEntries) {
        // make sure everyone is still connected
        bool fOk = connman.ForNode(entry.addr, [&nStatusUpdate, &nMessageID, &connman, this](CNode* pnode) {
            PushStatus(pnode, nStatusUpdate, nMessageID, connman);
            return true;
        });
        if (!fOk) {
            // no such node? maybe this client disconnected or our own connection went down
            ++nDisconnected;
        }
    }
    if (nDisconnected == 0) return; // all is clear

    // something went wrong
    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::%s -- can't continue, %llu client(s) disconnected, nSessionID: %d  nSessionDenom: %d (%s)\n",
        __func__, nDisconnected, nSessionID, nSessionDenom, CCoinJoin::DenominationToString(nSessionDenom));

    // notify everyone else that this session should be terminated
    for (const auto& entry : vecEntries) {
        connman.ForNode(entry.addr, [&connman, this](CNode* pnode) {
            PushStatus(pnode, STATUS_REJECTED, MSG_NOERR, connman);
            return true;
        });
    }

    if (nDisconnected == vecEntries.size()) {
        // all clients disconnected, there is probably some issues with our own connection
        // do not charge any fees, just reset the pool
        SetNull();
    }
}

void CCoinJoinServer::RelayCompletedTransaction(CConnman& connman, int session_id, const std::vector<CService>& participants, PoolMessage nMessageID)
{
    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::%s -- nSessionID: %d\n", __func__, session_id);

    for (const auto& addr : participants) {
        const bool fOk = connman.ForNode(addr, [&nMessageID, &connman, session_id](CNode* pnode) {
            CNetMsgMaker msgMaker(pnode->GetSendVersion());
            connman.PushMessage(pnode, msgMaker.Make(NetMsgType::DSCOMPLETE, session_id, nMessageID));
            return true;
        });
        if (!fOk) {
            // no such node? maybe client disconnected or our own connection went down
            LogPrint(BCLog::COINJOIN, "CCoinJoinServer::%s -- participant disconnected before completion\n", __func__);
        }
    }
}

std::vector<CService> CCoinJoinServer::GetParticipantAddrs() const
{
    AssertLockHeld(cs_coinjoin);
    std::vector<CService> participants;
    participants.reserve(vecEntries.size());
    for (const auto& entry : vecEntries) {
        participants.push_back(entry.addr);
    }
    return participants;
}

void CCoinJoinServer::ResetSigningSessionIfCurrent(int session_id)
{
    LOCK(cs_coinjoin);
    if (nSessionID != session_id || nState != POOL_STATE_SIGNING) {
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::%s -- signing session %d is no longer current, not resetting\n", __func__, session_id);
        return;
    }
    SetNull();
}

void CCoinJoinServer::SetState(PoolState nStateNew)
{
    AssertLockHeld(cs_coinjoin);
    if (!fMasternodeMode) return;

    if (nStateNew == POOL_STATE_ERROR) {
        LogPrint(BCLog::COINJOIN, "CCoinJoinServer::SetState -- Can't set state to ERROR as a Masternode. \n");
        return;
    }

    LogPrint(BCLog::COINJOIN, "CCoinJoinServer::SetState -- nState: %d, nStateNew: %d\n", nState, nStateNew);
    nTimeLastSuccessfulStep = GetTime();
    nState = nStateNew;
}

void CCoinJoinServer::DoMaintenance(CConnman& connman)
{
    if (!fMasternodeMode) return; // only run on masternodes

    if (!masternodeSync.IsBlockchainSynced() || ShutdownRequested()) return;

    coinJoinServer.CheckForCompleteQueue(connman);
    coinJoinServer.CheckPool(connman);
    coinJoinServer.CheckTimeout(connman);
}

void CCoinJoinServer::GetJsonInfo(UniValue& obj) const
{
    obj.clear();
    obj.setObject();
    obj.pushKV("queue_size", GetQueueSize());
    obj.pushKV("denomination", ValueFromAmount(CCoinJoin::DenominationToAmount(nSessionDenom)));
    obj.pushKV("state", GetStateString());
    obj.pushKV("entries_count", GetEntriesCount());
}
