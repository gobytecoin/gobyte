// Copyright (c) 2025 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <llmq/quorums_utils.h>
#include <test/test_gobyte.h>
#include <uint256.h>

#include <boost/test/unit_test.hpp>

using llmq::CLLMQUtils;

BOOST_FIXTURE_TEST_SUITE(llmq_utils_tests, BasicTestingSetup)

// Both members of a pair must agree on which of them opens the connection
BOOST_AUTO_TEST_CASE(deterministic_outbound_connection)
{
    int first_count{0};
    for (int i = 0; i < 200; i++) {
        const uint256 first = InsecureRand256();
        const uint256 second = InsecureRand256();
        const uint256 result = CLLMQUtils::DeterministicOutboundConnection(first, second);
        BOOST_CHECK(result == first || result == second);
        BOOST_CHECK(result == CLLMQUtils::DeterministicOutboundConnection(second, first));
        if (result == (first < second ? first : second)) first_count++;
    }
    // Members with a low hash must not get all the connections
    BOOST_CHECK(first_count > 50 && first_count < 150);
}

BOOST_AUTO_TEST_CASE(deterministic_outbound_connection_edge_cases)
{
    const uint256 null_hash;
    const uint256 hash = InsecureRand256();
    const uint256 result = CLLMQUtils::DeterministicOutboundConnection(null_hash, hash);
    BOOST_CHECK(result == null_hash || result == hash);
    BOOST_CHECK(result == CLLMQUtils::DeterministicOutboundConnection(hash, null_hash));
    BOOST_CHECK(CLLMQUtils::DeterministicOutboundConnection(null_hash, null_hash) == null_hash);
    BOOST_CHECK(CLLMQUtils::DeterministicOutboundConnection(hash, hash) == hash);
}

BOOST_AUTO_TEST_SUITE_END()
