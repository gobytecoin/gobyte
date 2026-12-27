// Copyright (c) 2014-2021 The GoByte Core developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <masternode/masternode-utils.h>

#ifdef ENABLE_WALLET
#include <coinjoin/coinjoin-client.h>
#endif
#include <init.h>
#include <masternode/masternode-sync.h>
#include <validation.h>


void CMasternodeUtils::ProcessMasternodeConnections(CConnman& connman)
{
    std::vector<CDeterministicMNCPtr> vecDmns; // will be empty when no wallet
#ifdef ENABLE_WALLET
    coinJoinClientManagers.ForEachCJClientMan(
        [&vecDmns](const CCoinJoinClientManager& clientman) { clientman.GetMixingMasternodesInfo(vecDmns); });
#endif // ENABLE_WALLET

    // Don't disconnect masternode connections when we have less then the desired amount of outbound nodes
    int nonMasternodeCount = 0;
    connman.ForEachNode(CConnman::AllNodes, [&](CNode* pnode) {
        if ((!pnode->fInbound &&
                !pnode->fFeeler &&
                !pnode->m_manual_connection &&
                !pnode->m_masternode_connection &&
                !pnode->m_masternode_probe_connection) ||
            // treat unverified MNs as non-MNs here
            pnode->GetVerifiedProRegTxHash().IsNull()) {
            nonMasternodeCount++;
        }
    });
    if (nonMasternodeCount < connman.GetMaxOutboundNodeCount()) {
        return;
    }

    connman.ForEachNode(CConnman::AllNodes, [&](CNode* pnode) {
        if (pnode->m_masternode_probe_connection || pnode->m_masternode_duplicate_inbound) {
            // we're not disconnecting masternode probes or duplicates for at least PROBE_WAIT_INTERVAL seconds
            if (GetSystemTimeInSeconds() - pnode->nTimeConnected < PROBE_WAIT_INTERVAL) return;
        } else {
            // we're only disconnecting m_masternode_connection connections
            if (!pnode->m_masternode_connection) return;
            if (!pnode->GetVerifiedProRegTxHash().IsNull()) {
                // keep _verified_ LLMQ connections
                if (connman.IsMasternodeQuorumNode(pnode)) {
                    return;
                }
                // keep _verified_ LLMQ relay connections
                if (connman.IsMasternodeQuorumRelayMember(pnode->GetVerifiedProRegTxHash())) {
                    return;
                }
                // keep _verified_ inbound connections
                if (pnode->fInbound) {
                    return;
                }
            } else if (pnode->fInbound) {
                // keep non-verified inbound connections, they can be mixing clients or watching nodes
                return;
            } else if (GetSystemTimeInSeconds() - pnode->nTimeConnected < 5) {
                // non-verified, give it some time to verify itself
                return;
            }
        }

#ifdef ENABLE_WALLET
        bool fFound = false;
        for (const auto& dmn : vecDmns) {
            if (pnode->addr == dmn->pdmnState->addr) {
                fFound = true;
                break;
            }
        }
        if (fFound) return; // do NOT disconnect mixing masternodes
#endif                      // ENABLE_WALLET
        if (fLogIPs) {
            LogPrintf("Closing Masternode connection: peer=%d, addr=%s\n", pnode->GetId(), pnode->addr.ToString());
        } else {
            LogPrintf("Closing Masternode connection: peer=%d\n", pnode->GetId());
        }
        pnode->fDisconnect = true;
    });
}

void CMasternodeUtils::DoMaintenance(CConnman& connman)
{
    if (!masternodeSync.IsBlockchainSynced() || ShutdownRequested())
        return;

    static unsigned int nTick = 0;

    nTick++;

    if (nTick % 60 == 0) {
        ProcessMasternodeConnections(connman);
    }
}
