// Copyright (c) 2025 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <bls/bls.h>
#include <hash.h>
#include <llmq/quorums_instantsend.h>
#include <primitives/transaction.h>
#include <streams.h>
#include <test/test_gobyte.h>
#include <uint256.h>
#include <version.h>

#include <boost/test/unit_test.hpp>

#include <string>
#include <vector>

using llmq::CInstantSendLock;

BOOST_FIXTURE_TEST_SUITE(evo_islock_tests, BasicTestingSetup)

// Masternodes sign the request id, so nodes that calculate it differently can't lock transactions together
BOOST_AUTO_TEST_CASE(getrequestid)
{
    const auto expected_id = [](const std::vector<COutPoint>& inputs) {
        CHashWriter hw(SER_GETHASH, 0);
        hw << std::string("islock");
        hw << inputs;
        return hw.GetHash();
    };

    CInstantSendLock islock;
    BOOST_CHECK(islock.GetRequestId() == expected_id({}));

    const COutPoint first(uint256S("01"), 0);
    const COutPoint second(uint256S("02"), 1);
    islock.inputs = {first, second};
    const uint256 id = islock.GetRequestId();
    BOOST_CHECK(id == expected_id({first, second}));

    // Only the inputs and their order matter
    islock.txid = uint256S("03");
    BOOST_CHECK(islock.GetRequestId() == id);
    islock.inputs = {second, first};
    BOOST_CHECK(islock.GetRequestId() != id);
}

BOOST_AUTO_TEST_CASE(serialization)
{
    CBLSSecretKey key;
    key.MakeNewKey();
    CInstantSendLock islock;
    islock.inputs = {COutPoint(uint256S("01"), 7)};
    islock.txid = uint256S("02");
    islock.sig.Set(key.Sign(islock.txid));

    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << islock;
    // Input count, one outpoint, the transaction id and the signature
    BOOST_CHECK_EQUAL(ss.size(), 1U + 36U + 32U + 96U);

    CInstantSendLock deserialized;
    ss >> deserialized;
    BOOST_CHECK(ss.empty());
    BOOST_CHECK(deserialized.inputs == islock.inputs);
    BOOST_CHECK(deserialized.txid == islock.txid);
    BOOST_CHECK(deserialized.sig.Get().VerifyInsecure(key.GetPublicKey(), islock.txid));
    BOOST_CHECK(::SerializeHash(deserialized) == ::SerializeHash(islock));
}

BOOST_AUTO_TEST_SUITE_END()
