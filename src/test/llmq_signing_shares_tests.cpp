// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <llmq/quorums_signing.h>
#include <llmq/quorums_signing_shares.h>
#include <uint256.h>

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

BOOST_AUTO_TEST_SUITE_END()
