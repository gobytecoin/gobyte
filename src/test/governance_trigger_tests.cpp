// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <chain.h>
#include <chainparams.h>
#include <governance/governance-classes.h>
#include <governance/governance-object.h>
#include <governance/governance.h>
#include <key_io.h>
#include <masternode/masternode-sync.h>
#include <net.h>
#include <net_processing.h>
#include <protocol.h>
#include <streams.h>
#include <uint256.h>
#include <utilstrencodings.h>
#include <utiltime.h>
#include <validation.h>
#include <version.h>

#include <test/test_gobyte.h>

#include <univalue.h>

#include <boost/test/unit_test.hpp>

#include <limits>
#include <string>

namespace {
struct TriggerTestingSetup : public TestingSetup {
    TriggerTestingSetup() :
        TestingSetup(CBaseChainParams::REGTEST)
    {
        // Superblocks at 10, 20, 30, ...
        UpdateBudgetParameters(1, 1, 10);
        BOOST_REQUIRE_EQUAL(Params().GetConsensus().nSuperblockCycle, 10);
        SetHeight(0);
    }

    ~TriggerTestingSetup()
    {
        SetHeight(0);
        masternodeSync.Reset(true, false);
    }

    void SetHeight(int height)
    {
        CBlockIndex index;
        index.nHeight = height;
        governance.UpdatedBlockTip(&index, *connman);
    }

    static CGovernanceObject MakeTrigger(const UniValue& height, int64_t time = GetTime(), const std::string& amounts = "1.5", const std::string& addresses = "")
    {
        UniValue data(UniValue::VOBJ);
        data.pushKV("type", GOVERNANCE_OBJECT_TRIGGER);
        data.pushKV("event_block_height", height);
        data.pushKV("payment_addresses", !addresses.empty() ? addresses : EncodeDestination(CKeyID(uint160(std::vector<unsigned char>(20, 1)))));
        data.pushKV("payment_amounts", amounts);
        data.pushKV("proposal_hashes", uint256().ToString());
        CGovernanceObject govobj(uint256(), 1, time, uint256(), HexStr(data.write()));
        BOOST_REQUIRE_EQUAL(govobj.GetObjectType(), GOVERNANCE_OBJECT_TRIGGER);
        return govobj;
    }
};
} // namespace

BOOST_AUTO_TEST_SUITE(governance_trigger_tests)

BOOST_FIXTURE_TEST_CASE(trigger_status, TriggerTestingSetup)
{
    // Up to two cycles ahead of the tip
    BOOST_CHECK(CheckTrigger(MakeTrigger(10)) == TriggerStatus::Live);
    BOOST_CHECK(CheckTrigger(MakeTrigger(20)) == TriggerStatus::Live);
    BOOST_CHECK(CheckTrigger(MakeTrigger(30)) == TriggerStatus::NotLive);
    // The highest superblock height that fits: adding the blocks until it expires must not overflow
    BOOST_CHECK(CheckTrigger(MakeTrigger(std::numeric_limits<int>::max() - 7)) == TriggerStatus::NotLive);

    // No superblock can be at these heights
    for (int height : {std::numeric_limits<int>::min(), -10, 0, 9, 11, 15, std::numeric_limits<int>::max()}) {
        BOOST_CHECK(CheckTrigger(MakeTrigger(height)) == TriggerStatus::NotLive);
    }

    // Data that isn't a superblock
    BOOST_CHECK(CheckTrigger(MakeTrigger("10")) == TriggerStatus::Malformed);
    BOOST_CHECK(CheckTrigger(MakeTrigger(int64_t{std::numeric_limits<int>::max()} + 1)) == TriggerStatus::Malformed);
    BOOST_CHECK(CheckTrigger(MakeTrigger(10, GetTime(), "1.5|2")) == TriggerStatus::Malformed);
    BOOST_CHECK(CheckTrigger(MakeTrigger(10, GetTime(), "x")) == TriggerStatus::Malformed);

    // A trigger that wasn't executed expires 576 blocks after its superblock
    SetHeight(10 + 576);
    BOOST_CHECK(CheckTrigger(MakeTrigger(10)) == TriggerStatus::Live);
    SetHeight(10 + 576 + 1);
    BOOST_CHECK(CheckTrigger(MakeTrigger(10)) == TriggerStatus::NotLive);
    BOOST_CHECK(CheckTrigger(MakeTrigger(600)) == TriggerStatus::Live);
}

// A trigger with too many levels isn't used, but an older version can relay it, so it isn't malformed
BOOST_FIXTURE_TEST_CASE(nested_triggers, TriggerTestingSetup)
{
    const std::string data = MakeTrigger(10).GetDataAsPlainString();
    const auto nested_trigger = [&](size_t depth) {
        const std::string extra = ",\"x\":" + std::string(depth - 1, '[') + std::string(depth - 1, ']') + "}";
        const std::string nested = data.substr(0, data.size() - 1) + extra;
        return CGovernanceObject(uint256(), 1, GetTime(), uint256(), HexStr(nested.begin(), nested.end()));
    };
    BOOST_CHECK(CheckTrigger(nested_trigger(MAX_GOVERNANCE_DATA_DEPTH)) == TriggerStatus::Live);
    BOOST_CHECK(CheckTrigger(nested_trigger(MAX_GOVERNANCE_DATA_DEPTH + 1)) == TriggerStatus::NotLive);
}

// With quadratic time, each of these takes minutes or hours
BOOST_FIXTURE_TEST_CASE(huge_triggers, TriggerTestingSetup)
{
    const size_t size{2000000};
    const std::string address = EncodeDestination(CKeyID(uint160(std::vector<unsigned char>(20, 1))));
    const int64_t start{GetTimeMillis()};
    BOOST_CHECK(CheckTrigger(MakeTrigger(10, GetTime(), "1.5", address + std::string(size, '|'))) == TriggerStatus::Live);
    BOOST_CHECK(CheckTrigger(MakeTrigger(10, GetTime(), "1.5" + std::string(size, '|'))) == TriggerStatus::Live);
    for (const char c : {'z', '1', ' ', '0'}) {
        BOOST_CHECK(CheckTrigger(MakeTrigger(10, GetTime(), "1.5", std::string(size, c))) == TriggerStatus::Malformed);
    }
    BOOST_CHECK(CheckTrigger(MakeTrigger(10, GetTime(), std::string(size, '1'))) == TriggerStatus::Malformed);
    BOOST_CHECK_LT(GetTimeMillis() - start, 30 * 1000);
    BOOST_TEST_MESSAGE("huge_triggers: " << GetTimeMillis() - start << " ms");
}

BOOST_FIXTURE_TEST_CASE(unsigned_triggers_from_peers, TriggerTestingSetup)
{
    masternodeSync.SwitchToNextAsset(*connman);
    BOOST_REQUIRE(masternodeSync.IsBlockchainSynced() && !masternodeSync.IsSynced());

    NodeId id{0};
    // Returns the ban score of a peer that sends this object
    const auto send_object = [&](const CGovernanceObject& govobj) {
        CNode node(id++, NODE_NETWORK, 0, INVALID_SOCKET, CAddress(), 0, 0, CAddress(), "", true /* fInboundIn */);
        node.SetSendVersion(PROTOCOL_VERSION);
        node.nVersion = PROTOCOL_VERSION;
        node.fSuccessfullyConnected = true;
        peerLogic->InitializeNode(&node);

        governance.ConfirmInventoryRequest(CInv(MSG_GOVERNANCE_OBJECT, govobj.GetHash()));
        CDataStream stream(SER_NETWORK, PROTOCOL_VERSION);
        stream << govobj;
        governance.ProcessMessage(&node, NetMsgType::MNGOVERNANCEOBJECT, stream, *connman, false /* enable_bip61 */);
        BOOST_CHECK(!governance.HaveObjectForHash(govobj.GetHash()));

        CNodeStateStats stats;
        BOOST_REQUIRE(GetNodeStateStats(node.GetId(), stats));
        bool update_connection_time;
        peerLogic->FinalizeNode(node.GetId(), update_connection_time);
        return stats.nMisbehavior;
    };

    // Without the signature of a masternode, it doesn't matter what is in the trigger. feature_governance.py has
    // signed ones.
    for (const UniValue& height : {UniValue(10), UniValue(11), UniValue(30), UniValue("10")}) {
        BOOST_CHECK_EQUAL(send_object(MakeTrigger(height)), 20);
    }
}

BOOST_FIXTURE_TEST_CASE(rate_check_during_sync, TriggerTestingSetup)
{
    masternodeSync.SwitchToNextAsset(*connman);
    BOOST_REQUIRE(!masternodeSync.IsSynced());

    const int64_t now{GetTime()};
    BOOST_CHECK(governance.MasternodeRateCheck(MakeTrigger(10, now)));
    BOOST_CHECK(!governance.MasternodeRateCheck(MakeTrigger(10, now + 2 * 60 * 60)));

    // The limit for each masternode applies
    for (int i = 0; i < RATE_BUFFER_SIZE - 1; ++i) {
        BOOST_CHECK(governance.MasternodeRateCheck(MakeTrigger(10, now + i)));
        governance.MasternodeRateUpdate(MakeTrigger(10, now + i));
    }
    BOOST_CHECK(!governance.MasternodeRateCheck(MakeTrigger(10, now + 60)));
    governance.Clear();
}

// A node that is syncing has to accept old triggers that the other nodes still have, but only a few of each masternode
BOOST_FIXTURE_TEST_CASE(old_triggers_during_sync, TriggerTestingSetup)
{
    masternodeSync.SwitchToNextAsset(*connman);
    BOOST_REQUIRE(!masternodeSync.IsSynced());

    const Consensus::Params& params = Params().GetConsensus();
    const int64_t too_old{GetTime() - 2 * params.nSuperblockCycle * params.nPowTargetSpacing - 60};
    for (int64_t time : {std::numeric_limits<int64_t>::min(), int64_t{-1}, int64_t{0}}) {
        BOOST_CHECK(!governance.MasternodeRateCheck(MakeTrigger(10, time)));
    }
    // With these timestamps, the rate is always low
    for (int i = 0; i < RATE_BUFFER_SIZE; ++i) {
        const CGovernanceObject trigger = MakeTrigger(10, too_old - i * 24 * 60 * 60);
        BOOST_CHECK(governance.MasternodeRateCheck(trigger));
        governance.MasternodeRateUpdate(trigger);
    }
    BOOST_CHECK(!governance.MasternodeRateCheck(MakeTrigger(10, too_old)));
    governance.Clear();

    BOOST_CHECK(governance.MasternodeRateCheck(MakeTrigger(10, too_old)));
    masternodeSync.SwitchToNextAsset(*connman);
    BOOST_REQUIRE(masternodeSync.IsSynced());
    BOOST_CHECK(!governance.MasternodeRateCheck(MakeTrigger(10, too_old)));
}

// Peers that keep sending data must not hold a node in the governance sync. This needs mainnet, because regtest
// doesn't wait for the data.
BOOST_FIXTURE_TEST_CASE(governance_sync_is_limited, TestingSetup)
{
    // This version is too old for governance, so the sync can't finish by getting everything
    CNode* node = new CNode(0, NODE_NETWORK, 0, INVALID_SOCKET, CAddress(), 0, 0, CAddress(), "", false /* fInboundIn */);
    node->SetSendVersion(PROTOCOL_VERSION);
    node->nVersion = MIN_GOVERNANCE_PEER_PROTO_VERSION - 1;
    node->fSuccessfullyConnected = true;
    peerLogic->InitializeNode(node);
    CConnmanTest::AddNode(*node);

    const int64_t start{GetTime()};
    SetMockTime(start);
    masternodeSync.Reset(true, false);
    masternodeSync.ProcessTick(*connman);
    masternodeSync.SwitchToNextAsset(*connman);
    BOOST_REQUIRE_EQUAL(masternodeSync.GetAssetID(), MASTERNODE_SYNC_GOVERNANCE);

    int64_t elapsed{0};
    while (!masternodeSync.IsSynced() && elapsed < 1000) {
        elapsed += 10;
        SetMockTime(start + elapsed);
        masternodeSync.BumpAssetLastTime("governance_sync_is_limited");
        masternodeSync.ProcessTick(*connman);
    }
    BOOST_CHECK(masternodeSync.IsSynced());
    BOOST_CHECK_EQUAL(elapsed, 310);

    SetMockTime(0);
    masternodeSync.Reset(true, false);
    bool update_connection_time;
    peerLogic->FinalizeNode(node->GetId(), update_connection_time);
    CConnmanTest::ClearNodes();
}

BOOST_AUTO_TEST_SUITE_END()
