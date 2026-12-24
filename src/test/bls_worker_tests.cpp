// Copyright (c) 2026-2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <bls/bls.h>
#include <bls/bls_worker.h>
#include <crypto/common.h>
#include <test/test_gobyte.h>

#include <boost/test/unit_test.hpp>

#include <chrono>
#include <future>
#include <vector>

namespace {
struct BLSWorkerTestingSetup : public BasicTestingSetup {
    CBLSWorker worker;
    BLSWorkerTestingSetup() { worker.Start(); }
    ~BLSWorkerTestingSetup() { worker.Stop(); }
};
} // namespace

BOOST_FIXTURE_TEST_SUITE(bls_worker_tests, BLSWorkerTestingSetup)

// The parallel results must be the same as adding up the keys one by one
BOOST_AUTO_TEST_CASE(aggregate_keys)
{
    BLSSecretKeyVector secret_keys(300);
    BLSPublicKeyVector public_keys;
    for (auto& secret_key : secret_keys) {
        secret_key.MakeNewKey();
        public_keys.emplace_back(secret_key.GetPublicKey());
    }

    // The aggregator works in batches of 16 and starts another round once it has 16 results, so more
    // than 256 keys are needed to reach every path
    for (const size_t count : {1, 2, 16, 17, 256, 300}) {
        CBLSSecretKey expected_secret{secret_keys[0]};
        CBLSPublicKey expected_public{public_keys[0]};
        for (size_t i = 1; i < count; i++) {
            expected_secret.AggregateInsecure(secret_keys[i]);
            expected_public.AggregateInsecure(public_keys[i]);
        }

        // Keep several aggregations in flight at the same time
        std::vector<std::future<CBLSSecretKey>> secret_results;
        std::vector<std::future<CBLSPublicKey>> public_results;
        for (int i = 0; i < 20; i++) {
            secret_results.emplace_back(worker.AsyncAggregateSecretKeys(secret_keys, 0, count, true));
            public_results.emplace_back(worker.AsyncAggregatePublicKeys(public_keys, 0, count, true));
        }
        for (auto& result : secret_results) {
            BOOST_CHECK(result.get() == expected_secret);
        }
        for (auto& result : public_results) {
            BOOST_CHECK(result.get() == expected_public);
        }
        BOOST_CHECK(worker.AggregateSecretKeys(secret_keys, 0, count, false) == expected_secret);
        BOOST_CHECK(worker.AggregatePublicKeys(public_keys, 0, count, false) == expected_public);
    }
}

// Only the contribution that was tampered with may be rejected
BOOST_AUTO_TEST_CASE(verify_contribution_shares)
{
    const size_t quorum_size{20};
    const size_t invalid_index{9};

    BLSIdVector ids;
    for (size_t i = 0; i < quorum_size; i++) {
        uint256 id;
        WriteLE64(id.begin(), i + 1);
        ids.emplace_back(id);
    }

    std::vector<BLSVerificationVectorPtr> vvecs(quorum_size);
    BLSSecretKeyVector shares;
    for (size_t i = 0; i < quorum_size; i++) {
        BLSSecretKeyVector member_shares;
        BOOST_REQUIRE(worker.GenerateContributions(quorum_size / 2 + 1, ids, vvecs[i], member_shares));
        shares.emplace_back(member_shares[0]);
    }
    BLSSecretKeyVector tampered_shares{shares};
    tampered_shares[invalid_index].MakeNewKey();

    const std::vector<bool> all_valid(quorum_size, true);
    std::vector<bool> one_invalid(quorum_size, true);
    one_invalid[invalid_index] = false;

    for (const bool parallel : {false, true}) {
        for (const bool aggregated : {false, true}) {
            BOOST_CHECK(worker.VerifyContributionShares(ids[0], vvecs, shares, parallel, aggregated) == all_valid);
            BOOST_CHECK(worker.VerifyContributionShares(ids[0], vvecs, tampered_shares, parallel, aggregated) == one_invalid);
        }
    }
}

// Nothing to verify must give an empty result instead of leaving the caller waiting
BOOST_AUTO_TEST_CASE(verify_no_contribution_shares)
{
    uint256 id;
    WriteLE64(id.begin(), 1);
    for (const bool parallel : {false, true}) {
        for (const bool aggregated : {false, true}) {
            auto result = worker.AsyncVerifyContributionShares(CBLSId(id), {}, {}, parallel, aggregated);
            BOOST_REQUIRE(result.wait_for(std::chrono::seconds(10)) == std::future_status::ready);
            BOOST_CHECK(result.get().empty());
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()
