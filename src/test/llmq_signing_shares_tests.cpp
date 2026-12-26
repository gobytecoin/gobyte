// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <llmq/quorums_signing.h>
#include <llmq/quorums_signing_shares.h>
#include <streams.h>
#include <uint256.h>
#include <version.h>

#include <test/test_gobyte.h>

#include <boost/test/unit_test.hpp>

#include <string>

using namespace llmq;

BOOST_FIXTURE_TEST_SUITE(llmq_signing_shares_tests, BasicTestingSetup)

static CSigSesAnn MakeAnn(uint32_t session_id, const std::string& msg_hash, Consensus::LLMQType type = Consensus::LLMQ_50_60)
{
    CSigSesAnn ann;
    ann.sessionId = session_id;
    ann.llmqType = type;
    ann.quorumHash = uint256S("1");
    ann.id = uint256S("2");
    ann.msgHash = uint256S(msg_hash);
    return ann;
}

BOOST_AUTO_TEST_CASE(announced_sessions_are_limited)
{
    CSigSharesNodeState state;
    const size_t max{2};

    BOOST_CHECK(state.CanCreateSessionFromAnn(MakeAnn(1, "a"), max));
    state.GetOrCreateSessionFromAnn(MakeAnn(1, "a"));
    BOOST_CHECK(state.CanCreateSessionFromAnn(MakeAnn(2, "b"), max));
    state.GetOrCreateSessionFromAnn(MakeAnn(2, "b"));
    BOOST_CHECK(!state.CanCreateSessionFromAnn(MakeAnn(3, "c"), max));

    // A known session can be announced again
    BOOST_CHECK(state.CanCreateSessionFromAnn(MakeAnn(4, "a"), max));
    state.GetOrCreateSessionFromAnn(MakeAnn(4, "a"));
    BOOST_CHECK_EQUAL(state.GetAnnouncementSessionCount(Consensus::LLMQ_50_60), max);

    // The limit counts for each LLMQ type
    BOOST_CHECK(state.CanCreateSessionFromAnn(MakeAnn(5, "a", Consensus::LLMQ_400_60), max));
    BOOST_CHECK_EQUAL(state.GetAnnouncementSessionCount(Consensus::LLMQ_400_60), 0U);
}

BOOST_AUTO_TEST_CASE(own_sessions_are_not_counted)
{
    CSigSharesNodeState state;
    CSigShare share;
    share.llmqType = Consensus::LLMQ_50_60;
    share.quorumHash = uint256S("1");
    share.id = uint256S("2");
    share.msgHash = uint256S("a");
    share.UpdateKey();
    state.GetOrCreateSessionFromShare(share);
    BOOST_CHECK_EQUAL(state.sessions.size(), 1U);
    BOOST_CHECK_EQUAL(state.GetAnnouncementSessionCount(Consensus::LLMQ_50_60), 0U);
    BOOST_CHECK(state.CanCreateSessionFromAnn(MakeAnn(1, "b"), 1));
}

// The size of these vectors is checked before memory is allocated for them
BOOST_AUTO_TEST_CASE(message_sizes)
{
    {
        CSigSharesInv inv;
        inv.sessionId = 1;
        inv.Init(400);
        inv.Set(399, true);
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss << inv;
        CSigSharesInv inv2;
        BOOST_CHECK_NO_THROW(ss >> inv2);
        BOOST_CHECK(inv2.inv == inv.inv);
    }
    for (uint64_t size : {uint64_t{401}, uint64_t{MAX_SIZE}}) {
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss << uint8_t{1};
        WriteCompactSize(ss, size);
        ss << uint8_t{1} << uint8_t{0}; // no bit is set
        CSigSharesInv inv;
        BOOST_CHECK_THROW(ss >> inv, std::ios_base::failure);
        BOOST_CHECK(inv.inv.empty());
    }

    auto make_batches = [](size_t batches, size_t shares) {
        CBatchedSigShares batch;
        batch.sessionId = 1;
        CBLSLazySignature sig;
        sig.Set(CBLSSignature());
        for (size_t i = 0; i < shares; i++) batch.sigShares.emplace_back((uint16_t)i, sig);
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss << std::vector<CBatchedSigShares>(batches, batch);
        return ss;
    };
    CDataStream good = make_batches(4, 100);
    BOOST_CHECK_EQUAL(UnserializeBatchedSigShares(good).size(), 4U);
    BOOST_CHECK(good.empty());
    CDataStream too_many_shares = make_batches(5, 100);
    BOOST_CHECK_THROW(UnserializeBatchedSigShares(too_many_shares), std::ios_base::failure);
    CDataStream too_many_batches = make_batches(401, 0);
    BOOST_CHECK_THROW(UnserializeBatchedSigShares(too_many_batches), std::ios_base::failure);
}

BOOST_AUTO_TEST_CASE(share_map_size)
{
    SigShareMap<int> map;
    const uint256 a = uint256S("a"), b = uint256S("b");
    for (uint16_t i = 0; i < 5; i++) {
        BOOST_CHECK(map.Add({a, i}, i));
        BOOST_CHECK(!map.Add({a, i}, i));
        BOOST_CHECK(map.Add({b, i}, i));
    }
    map.GetOrAdd({b, 1}) = 7;
    BOOST_CHECK_EQUAL(map.Size(), 10U);
    map.GetOrAdd({b, 9}) = 7;
    BOOST_CHECK_EQUAL(map.Size(), 11U);
    map.Erase({a, 0});
    map.Erase({a, 0});
    BOOST_CHECK_EQUAL(map.Size(), 10U);
    map.EraseIf([](const SigShareKey& k, int v) { return v == 7; });
    BOOST_CHECK_EQUAL(map.Size(), 8U);
    map.EraseAllForSignHash(a);
    map.EraseAllForSignHash(a);
    BOOST_CHECK_EQUAL(map.Size(), 4U);
    map.Clear();
    BOOST_CHECK_EQUAL(map.Size(), 0U);
    BOOST_CHECK(map.Empty());
}

BOOST_AUTO_TEST_SUITE_END()
