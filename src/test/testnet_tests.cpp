// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <chain.h>
#include <chainparams.h>
#include <pow.h>
#include <primitives/block.h>
#include <test/test_gobyte.h>
#include <uint256.h>

#include <vector>

#include <boost/test/unit_test.hpp>

// 0.16 and 0.17 must agree on the rules of the testnet, or its chain splits. This file is the same in both branches.

namespace {
struct TestnetSetup : public BasicTestingSetup {
    TestnetSetup() : BasicTestingSetup(CBaseChainParams::TESTNET) {}
};
} // namespace

BOOST_FIXTURE_TEST_SUITE(testnet_tests, TestnetSetup)

BOOST_AUTO_TEST_CASE(params)
{
    const Consensus::Params& params = Params().GetConsensus();
    BOOST_CHECK_EQUAL(params.hashGenesisBlock.ToString(), "00000ddd596c404b39e67d2bc047c1b088ffdab5adf8d5c8e77a9f23689c900b");
    BOOST_CHECK_EQUAL(params.BIP34Height, 17);
    BOOST_CHECK_EQUAL(params.BIP65Height, 100);
    BOOST_CHECK_EQUAL(params.BIP66Height, 100);
    BOOST_CHECK_EQUAL(params.DIP0001Height, 400);
    BOOST_CHECK_EQUAL(params.DIP0003Height, 500);
    BOOST_CHECK_EQUAL(params.DIP0003EnforcementHeight, 600);
    BOOST_CHECK_EQUAL(params.nPowDGWHeight, 650);
    BOOST_CHECK_EQUAL(params.DIP0008Height, 700);
    BOOST_CHECK_EQUAL(params.nMasternodePaymentsIncreaseBlock, 800);
    BOOST_CHECK_EQUAL(params.nBudgetPaymentsStartBlock, 900);
    BOOST_CHECK_EQUAL(params.nSuperblockStartBlock, 1000);

    // Quorums that work with a small number of masternodes
    BOOST_CHECK_EQUAL(params.llmqTypeChainLocks, Consensus::LLMQ_DEVNET);
    BOOST_CHECK_EQUAL(params.llmqTypeInstantSend, Consensus::LLMQ_DEVNET);
    BOOST_CHECK_EQUAL(params.llmqs.at(Consensus::LLMQ_DEVNET).size, 10);
    BOOST_CHECK_EQUAL(params.llmqs.at(Consensus::LLMQ_DEVNET).minSize, 7);
    BOOST_CHECK_EQUAL(params.llmqs.at(Consensus::LLMQ_DEVNET).threshold, 6);

    for (const auto pos : {Consensus::DEPLOYMENT_CSV, Consensus::DEPLOYMENT_BIP147}) {
        BOOST_CHECK_EQUAL(params.vDeployments[pos].nWindowSize, 100);
        BOOST_CHECK_EQUAL(params.vDeployments[pos].nThresholdStart, 50);
    }
}

// The expected values were calculated outside of this code
BOOST_AUTO_TEST_CASE(difficulty)
{
    struct TestCase {
        int height;          // of the last block
        int64_t spacing;     // seconds between the blocks before
        int64_t gap;         // seconds between the last block and the new one
        unsigned int expected;
    };
    const std::vector<TestCase> test_cases{
        // Dark Gravity Wave, at the old height 2900 of 0.16's special rule too
        {649, 150, 150, 0x1d00f554},
        {2899, 150, 150, 0x1d00f554},
        {2900, 150, 150, 0x1d00f554},
        {5000, 150, 600, 0x1d00f554},
        {5000, 60, 150, 0x1c6221c0},
        {5000, 10, 150, 0x1c555500},
        {5000, 1000, 150, 0x1d02fffd},
        // More than 10 minutes after the last block: ten times easier
        {649, 150, 601, 0x1d09fff6},
        {5000, 150, 601, 0x1d09fff6},
        {5000, 150, 7200, 0x1d09fff6},
        // More than 2 hours after the last block: the minimum difficulty
        {649, 150, 7201, 0x1e0fffff},
        {5000, 150, 7201, 0x1e0fffff},
        // Before block 650 a block more than 5 minutes after the last one can have the minimum difficulty
        {648, 150, 301, 0x1e0fffff},
        {648, 150, 300, 0x1d00ffff},
    };
    for (const TestCase& test : test_cases) {
        std::vector<CBlockIndex> blocks(30);
        for (size_t i = 0; i < blocks.size(); i++) {
            blocks[i].pprev = i ? &blocks[i - 1] : nullptr;
            blocks[i].nHeight = test.height - static_cast<int>(blocks.size() - 1 - i);
            blocks[i].nTime = 1800000000 + i * test.spacing;
            blocks[i].nBits = 0x1d00ffff;
        }
        CBlockHeader header;
        header.nTime = blocks.back().nTime + test.gap;
        BOOST_CHECK_MESSAGE(GetNextWorkRequired(&blocks.back(), &header, Params().GetConsensus()) == test.expected,
            strprintf("height %d, spacing %d, gap %d: got %08x, expected %08x", test.height, test.spacing, test.gap,
                GetNextWorkRequired(&blocks.back(), &header, Params().GetConsensus()), test.expected));
    }
}

BOOST_AUTO_TEST_SUITE_END()
