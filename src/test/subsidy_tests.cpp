// Copyright (c) 2014-2018 The Dash Core developers
// Copyright (c) 2017-2021 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <chainparams.h>
#include <validation.h>

#include <test/test_gobyte.h>

#include <boost/test/unit_test.hpp>

BOOST_FIXTURE_TEST_SUITE(subsidy_tests, TestingSetup)

BOOST_AUTO_TEST_CASE(block_subsidy_test)
{
    const auto chainParams = CreateChainParams(CBaseChainParams::MAIN);

    uint32_t nPrevBits;
    int32_t nPrevHeight;
    CAmount nSubsidy;

    // details for block 4249 (subsidy returned will be for block 4250)
    nPrevBits = 0x1c00b09d;
    nPrevHeight = 4249;
    nSubsidy = GetBlockSubsidy(nPrevBits, nPrevHeight, chainParams->GetConsensus(), false);
    BOOST_CHECK_EQUAL(nSubsidy, 1500000000ULL);

    // details for block 4501 (subsidy returned will be for block 4502)
    nPrevBits = 0x1c00cc69;
    nPrevHeight = 4501;
    nSubsidy = GetBlockSubsidy(nPrevBits, nPrevHeight, chainParams->GetConsensus(), false);
    BOOST_CHECK_EQUAL(nSubsidy, 1500000000ULL);

    // details for block 5464 (subsidy returned will be for block 5465)
    nPrevBits = 0x1c013c67;
    nPrevHeight = 5464;
    nSubsidy = GetBlockSubsidy(nPrevBits, nPrevHeight, chainParams->GetConsensus(), false);
    BOOST_CHECK_EQUAL(nSubsidy, 1500000000ULL);

    // details for block 5465 (subsidy returned will be for block 5466)
    nPrevBits = 0x1c014538;
    nPrevHeight = 5465;
    nSubsidy = GetBlockSubsidy(nPrevBits, nPrevHeight, chainParams->GetConsensus(), false);
    BOOST_CHECK_EQUAL(nSubsidy, 1500000000ULL);

    // details for block 17588 (subsidy returned will be for block 17589)
    nPrevBits = 0x1c00982f;
    nPrevHeight = 17588;
    nSubsidy = GetBlockSubsidy(nPrevBits, nPrevHeight, chainParams->GetConsensus(), false);
    BOOST_CHECK_EQUAL(nSubsidy, 1500000000ULL);

    // details for block 99999 (subsidy returned will be for block 100000)
    nPrevBits = 0x1c02587d;
    nPrevHeight = 99999;
    nSubsidy = GetBlockSubsidy(nPrevBits, nPrevHeight, chainParams->GetConsensus(), false);
    BOOST_CHECK_EQUAL(nSubsidy, 1500000000ULL);

    // details for block 210239 (subsidy returned will be for block 210240)
    nPrevBits = 0x1c0145e0;
    nPrevHeight = 210239;
    nSubsidy = GetBlockSubsidy(nPrevBits, nPrevHeight, chainParams->GetConsensus(), false);
    BOOST_CHECK_EQUAL(nSubsidy, 1350000000ULL);

    // 1st subsidy reduction happens here

    // details for block 210240 (subsidy returned will be for block 210241)
    nPrevBits = 0x1c0152ea;
    nPrevHeight = 210240;
    nSubsidy = GetBlockSubsidy(nPrevBits, nPrevHeight, chainParams->GetConsensus(), false);
    BOOST_CHECK_EQUAL(nSubsidy, 1237500000ULL);
}

// The masternode share of the block reward is 50%, then 60% after block 124000 and 70% after block 141280. The miner gets
// the rest. The expected amounts are written out on purpose instead of being calculated like GetMasternodePayment() does.
BOOST_AUTO_TEST_CASE(masternode_payment_test)
{
    const CAmount reward = 1500000000; // 15 GBX

    BOOST_CHECK_EQUAL(GetMasternodePayment(123999, reward), 750000000);
    BOOST_CHECK_EQUAL(GetMasternodePayment(124000, reward), 750000000);
    BOOST_CHECK_EQUAL(GetMasternodePayment(124001, reward), 900000000);
    BOOST_CHECK_EQUAL(GetMasternodePayment(141280, reward), 900000000);
    BOOST_CHECK_EQUAL(GetMasternodePayment(141281, reward), 1050000000);
    BOOST_CHECK_EQUAL(GetMasternodePayment(10000000, reward), 1050000000);

    // Dash's block reward reallocation doesn't exist on GoByte, so its activation height changes nothing
    BOOST_CHECK_EQUAL(GetMasternodePayment(10000000, reward, 200000), 1050000000);
    BOOST_CHECK_EQUAL(GetMasternodePayment(123999, reward, 200000), 750000000);

    // Each part is rounded down
    BOOST_CHECK_EQUAL(GetMasternodePayment(10000000, 19), 11);
}

BOOST_AUTO_TEST_SUITE_END()
