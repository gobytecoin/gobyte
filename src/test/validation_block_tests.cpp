// Copyright (c) 2018 The Bitcoin Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <boost/test/unit_test.hpp>

#include <chain.h>
#include <chainparams.h>
#include <consensus/merkle.h>
#include <consensus/validation.h>
#include <miner.h>
#include <pow.h>
#include <test/test_gobyte.h>
#include <validation.h>

struct RegtestingSetup : public TestingSetup {
    RegtestingSetup() : TestingSetup(CBaseChainParams::REGTEST) {}
};

BOOST_FIXTURE_TEST_SUITE(validation_block_tests, RegtestingSetup)

std::shared_ptr<CBlock> Block(const uint256& prev_hash)
{
    static int i = 0;
    static uint64_t time = Params().GenesisBlock().nTime;

    CScript pubKey;
    pubKey << i++ << OP_TRUE;

    auto ptemplate = BlockAssembler(Params()).CreateNewBlock(pubKey);
    auto pblock = std::make_shared<CBlock>(ptemplate->block);
    pblock->hashPrevBlock = prev_hash;
    pblock->nTime = ++time;

    // The template is for the block after the current tip, which may pay the premine. Use an amount that is valid at
    // every height instead.
    CMutableTransaction coinbase(*pblock->vtx[0]);
    coinbase.vout[0].nValue = 1 * COIN;
    pblock->vtx[0] = MakeTransactionRef(std::move(coinbase));

    return pblock;
}

std::shared_ptr<CBlock> FinalizeBlock(std::shared_ptr<CBlock> pblock)
{
    pblock->hashMerkleRoot = BlockMerkleRoot(*pblock);

    while (!CheckProofOfWork(pblock->GetHash(), pblock->nBits, Params().GetConsensus())) {
        ++(pblock->nNonce);
    }

    return pblock;
}

// If the failure flags of a block are reset, its failed ancestor must not stay in the list of failed blocks. Otherwise the
// next header on top of this block stops the node with a failed assertion.
BOOST_AUTO_TEST_CASE(reset_block_failure_flags_forgets_failed_ancestor)
{
    const auto block = FinalizeBlock(Block(Params().GenesisBlock().GetHash()));
    BOOST_REQUIRE(ProcessNewBlock(Params(), block, true, nullptr));

    CValidationState state;
    const CBlockHeader child_header = FinalizeBlock(Block(block->GetHash()))->GetBlockHeader();
    BOOST_REQUIRE(ProcessNewBlockHeaders({child_header}, state, Params()));

    {
        LOCK(cs_main);
        BOOST_REQUIRE(InvalidateBlock(state, Params(), mapBlockIndex.at(block->GetHash())));
        BOOST_REQUIRE(ResetBlockFailureFlags(mapBlockIndex.at(child_header.GetHash())));
    }

    const CBlockHeader grandchild_header = FinalizeBlock(Block(child_header.GetHash()))->GetBlockHeader();
    BOOST_CHECK(ProcessNewBlockHeaders({grandchild_header}, state, Params()));
}

// The descendants of an invalid block stay invalid if only the flags of another branch and of the common ancestor are reset.
BOOST_AUTO_TEST_CASE(reset_block_failure_flags_keeps_other_branch_failed)
{
    const auto block = FinalizeBlock(Block(Params().GenesisBlock().GetHash()));
    BOOST_REQUIRE(ProcessNewBlock(Params(), block, true, nullptr));
    const auto child = FinalizeBlock(Block(block->GetHash()));
    BOOST_REQUIRE(ProcessNewBlock(Params(), child, true, nullptr));

    CValidationState state;
    const CBlockHeader other_header = FinalizeBlock(Block(block->GetHash()))->GetBlockHeader();
    BOOST_REQUIRE(ProcessNewBlockHeaders({other_header}, state, Params()));

    LOCK(cs_main);
    BOOST_REQUIRE_EQUAL(chainActive.Tip()->GetBlockHash().ToString(), child->GetHash().ToString());
    BOOST_REQUIRE(InvalidateBlock(state, Params(), mapBlockIndex.at(block->GetHash())));
    BOOST_REQUIRE(mapBlockIndex.at(child->GetHash())->nStatus & BLOCK_FAILED_CHILD);
    BOOST_REQUIRE(ResetBlockFailureFlags(mapBlockIndex.at(other_header.GetHash())));

    BOOST_CHECK(!(mapBlockIndex.at(block->GetHash())->nStatus & BLOCK_FAILED_MASK));
    BOOST_CHECK(mapBlockIndex.at(child->GetHash())->nStatus & BLOCK_FAILED_VALID);
}

// Resetting the failure flags of a block also resets them for its ancestors. An ancestor that has more work than the tip
// has to become a candidate for the best chain again, also if the block itself can't be one because only its header is known.
BOOST_AUTO_TEST_CASE(reset_block_failure_flags_restores_ancestor)
{
    const auto block = FinalizeBlock(Block(Params().GenesisBlock().GetHash()));
    BOOST_REQUIRE(ProcessNewBlock(Params(), block, true, nullptr));

    CValidationState state;
    const CBlockHeader child_header = FinalizeBlock(Block(block->GetHash()))->GetBlockHeader();
    BOOST_REQUIRE(ProcessNewBlockHeaders({child_header}, state, Params()));

    {
        LOCK(cs_main);
        BOOST_REQUIRE_EQUAL(chainActive.Tip()->GetBlockHash().ToString(), block->GetHash().ToString());
        BOOST_REQUIRE(InvalidateBlock(state, Params(), mapBlockIndex.at(block->GetHash())));
        BOOST_REQUIRE_EQUAL(chainActive.Height(), 0);
        BOOST_REQUIRE(ResetBlockFailureFlags(mapBlockIndex.at(child_header.GetHash())));
    }
    BOOST_REQUIRE(ActivateBestChain(state, Params()));

    LOCK(cs_main);
    BOOST_CHECK_EQUAL(chainActive.Tip()->GetBlockHash().ToString(), block->GetHash().ToString());
}

BOOST_AUTO_TEST_SUITE_END()
