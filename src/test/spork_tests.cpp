// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <base58.h>
#include <chainparams.h>
#include <net.h>
#include <net_processing.h>
#include <spork.h>
#include <streams.h>
#include <validation.h>
#include <version.h>

#include <test/test_gobyte.h>

#include <boost/test/unit_test.hpp>

namespace {
struct SporkTestingSetup : public TestingSetup {
    CKey current_key;
    CKey retired_key;
    CKey unknown_key;
    CSporkManager manager;

    SporkTestingSetup()
    {
        current_key.MakeNewKey(true);
        retired_key.MakeNewKey(true);
        unknown_key.MakeNewKey(true);
        BOOST_REQUIRE(manager.SetSporkAddress(EncodeDestination(current_key.GetPubKey().GetID())));
        BOOST_REQUIRE(manager.SetRetiredSporkAddress(EncodeDestination(retired_key.GetPubKey().GetID())));
        BOOST_REQUIRE(manager.SetMinSporkKeys(1));
    }

    static CSporkMessage MakeSpork(const CKey& key)
    {
        CSporkMessage spork(SPORK_9_SUPERBLOCKS_ENABLED, 0, GetAdjustedTime());
        BOOST_REQUIRE(spork.Sign(key));
        return spork;
    }

    // Sends the spork from a new peer and returns the peer's misbehavior score
    int SendSpork(CSporkMessage spork)
    {
        static NodeId id = 1000;
        CNode node(id++, NODE_NETWORK, 0, INVALID_SOCKET, CAddress(CService(), NODE_NONE), 0, 0, CAddress(), "", true);
        node.SetSendVersion(PROTOCOL_VERSION);
        peerLogic->InitializeNode(&node);

        CDataStream stream(SER_NETWORK, PROTOCOL_VERSION);
        stream << spork;
        manager.ProcessSpork(&node, NetMsgType::SPORK, stream, *connman);

        CNodeStateStats stats;
        BOOST_REQUIRE(GetNodeStateStats(node.GetId(), stats));
        bool update_connection_time;
        peerLogic->FinalizeNode(node.GetId(), update_connection_time);
        return stats.nMisbehavior;
    }
};
} // namespace

BOOST_FIXTURE_TEST_SUITE(spork_tests, SporkTestingSetup)

BOOST_AUTO_TEST_CASE(current_key_is_accepted)
{
    BOOST_CHECK(!manager.IsSporkActive(SPORK_9_SUPERBLOCKS_ENABLED));
    BOOST_CHECK_EQUAL(SendSpork(MakeSpork(current_key)), 0);
    BOOST_CHECK(manager.IsSporkActive(SPORK_9_SUPERBLOCKS_ENABLED));
}

BOOST_AUTO_TEST_CASE(retired_key_is_ignored_without_punishment)
{
    BOOST_CHECK_EQUAL(SendSpork(MakeSpork(retired_key)), 0);
    BOOST_CHECK(!manager.IsSporkActive(SPORK_9_SUPERBLOCKS_ENABLED));
}

BOOST_AUTO_TEST_CASE(other_signers_are_punished)
{
    BOOST_CHECK_EQUAL(SendSpork(MakeSpork(unknown_key)), 100);

    // Changing a signed spork makes the recovered signer a random key, not the retired one
    CSporkMessage altered = MakeSpork(retired_key);
    altered.nValue = 1;
    BOOST_CHECK_EQUAL(SendSpork(altered), 100);
    BOOST_CHECK(!manager.IsSporkActive(SPORK_9_SUPERBLOCKS_ENABLED));
}

BOOST_AUTO_TEST_CASE(untrusted_sporks_are_removed_from_the_cache)
{
    // A sporks.dat written while another key was trusted. This used to loop forever.
    CSporkManager old_manager;
    BOOST_REQUIRE(old_manager.SetSporkAddress(EncodeDestination(retired_key.GetPubKey().GetID())));
    BOOST_REQUIRE(old_manager.SetMinSporkKeys(1));
    BOOST_REQUIRE(old_manager.SetPrivKey(CBitcoinSecret(retired_key).ToString()));
    BOOST_REQUIRE(old_manager.UpdateSpork(SPORK_9_SUPERBLOCKS_ENABLED, 0, *connman));

    CDataStream stream(SER_DISK, CLIENT_VERSION);
    stream << old_manager;
    stream >> manager;
    BOOST_REQUIRE_EQUAL(manager.ToString(), "Sporks: 1");
    manager.CheckAndRemove();
    BOOST_CHECK(!manager.IsSporkActive(SPORK_9_SUPERBLOCKS_ENABLED));
    BOOST_CHECK_EQUAL(manager.ToString(), "Sporks: 0");
}

BOOST_AUTO_TEST_CASE(chainparams_addresses_are_valid)
{
    CSporkManager mainnet;
    for (const auto& address : Params().SporkAddresses()) BOOST_CHECK(mainnet.SetSporkAddress(address));
    BOOST_CHECK(!Params().RetiredSporkAddresses().empty());
    for (const auto& address : Params().RetiredSporkAddresses()) BOOST_CHECK(mainnet.SetRetiredSporkAddress(address));
}

BOOST_AUTO_TEST_SUITE_END()
