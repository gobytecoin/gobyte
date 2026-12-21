// Copyright (c) 2017 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <validation.h>
#include <txmempool.h>
#include <amount.h>
#include <chainparams.h>
#include <consensus/validation.h>
#include <primitives/transaction.h>
#include <script/interpreter.h>
#include <script/script.h>
#include <test/test_gobyte.h>

#include <boost/test/unit_test.hpp>


BOOST_AUTO_TEST_SUITE(txvalidation_tests)

/**
 * Ensure that the mempool won't accept coinbase transactions.
 */
BOOST_FIXTURE_TEST_CASE(tx_mempool_reject_coinbase, TestChain100Setup)
{
    CScript scriptPubKey = CScript() << ToByteVector(coinbaseKey.GetPubKey()) << OP_CHECKSIG;
    CMutableTransaction coinbaseTx;

    coinbaseTx.nVersion = 1;
    coinbaseTx.vin.resize(1);
    coinbaseTx.vout.resize(1);
    coinbaseTx.vin[0].scriptSig = CScript() << OP_11 << OP_EQUAL;
    coinbaseTx.vout[0].nValue = 1 * CENT;
    coinbaseTx.vout[0].scriptPubKey = scriptPubKey;

    assert(CTransaction(coinbaseTx).IsCoinBase());

    CValidationState state;

    LOCK(cs_main);

    unsigned int initialPoolSize = mempool.size();

    BOOST_CHECK_EQUAL(
            false,
            AcceptToMemoryPool(mempool, state, MakeTransactionRef(coinbaseTx),
                nullptr /* pfMissingInputs */,
                true /* bypass_limits */,
                0 /* nAbsurdFee */));

    // Check that the transaction hasn't been added to mempool.
    BOOST_CHECK_EQUAL(mempool.size(), initialPoolSize);

    // Check that the validation state reflects the unsuccessful attempt.
    BOOST_CHECK(state.IsInvalid());
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "coinbase");

    int nDoS;
    BOOST_CHECK_EQUAL(state.IsInvalid(nDoS), true);
    BOOST_CHECK_EQUAL(nDoS, 100);
}

static CMutableTransaction SpendCoinbase(const CTransaction& coinbase, const CKey& key, const CScript& scriptPubKey, int16_t nVersion)
{
    CMutableTransaction tx;
    tx.nVersion = nVersion;
    tx.vin.resize(1);
    tx.vin[0].prevout = COutPoint(coinbase.GetHash(), 0);
    tx.vout.resize(1);
    tx.vout[0].nValue = 1 * CENT;
    tx.vout[0].scriptPubKey = scriptPubKey;
    std::vector<unsigned char> vchSig;
    const uint256 hash = SignatureHash(scriptPubKey, tx, 0, SIGHASH_ALL, 0, SIGVERSION_BASE);
    BOOST_REQUIRE(key.Sign(hash, vchSig));
    vchSig.push_back((unsigned char)SIGHASH_ALL);
    tx.vin[0].scriptSig << vchSig;
    return tx;
}

/**
 * Ensure that a negative nVersion is rejected by the mempool and in a block once DIP3 is active.
 */
BOOST_FIXTURE_TEST_CASE(tx_reject_negative_version, TestChainDIP3Setup)
{
    const CScript scriptPubKey = CScript() << ToByteVector(coinbaseKey.GetPubKey()) << OP_CHECKSIG;
    const CMutableTransaction tx = SpendCoinbase(coinbaseTxns[0], coinbaseKey, scriptPubKey, -1);

    int height;
    {
        LOCK(cs_main);
        BOOST_REQUIRE(chainActive.Height() + 1 >= Params().GetConsensus().DIP0003Height);
        CValidationState state;
        BOOST_CHECK(!AcceptToMemoryPool(mempool, state, MakeTransactionRef(tx),
            nullptr /* pfMissingInputs */,
            true /* bypass_limits */,
            0 /* nAbsurdFee */));
        BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-txns-version");
        int nDoS;
        BOOST_CHECK(state.IsInvalid(nDoS));
        BOOST_CHECK_EQUAL(nDoS, 100);
        height = chainActive.Height();
    }

    const CBlock block = CreateAndProcessBlock({tx}, scriptPubKey);
    {
        LOCK(cs_main);
        BOOST_CHECK_EQUAL(chainActive.Height(), height);
        BOOST_CHECK(chainActive.Tip()->GetBlockHash() != block.GetHash());
    }

    // Control: the same spend with a valid version is accepted, so the block above failed only on nVersion
    const CMutableTransaction tx_valid = SpendCoinbase(coinbaseTxns[0], coinbaseKey, scriptPubKey, 1);
    const CBlock block_valid = CreateAndProcessBlock({tx_valid}, scriptPubKey);
    {
        LOCK(cs_main);
        BOOST_CHECK_EQUAL(chainActive.Height(), height + 1);
        BOOST_CHECK(chainActive.Tip()->GetBlockHash() == block_valid.GetHash());
    }
}

/**
 * Before DIP3 the rule does not apply: a block with a negative nVersion is accepted, and the transaction
 * keeps its version, type and hash when the block is read back from disk.
 */
BOOST_FIXTURE_TEST_CASE(tx_negative_version_before_dip3, TestChainDIP3BeforeActivationSetup)
{
    const CScript scriptPubKey = CScript() << ToByteVector(coinbaseKey.GetPubKey()) << OP_CHECKSIG;
    const CMutableTransaction tx = SpendCoinbase(coinbaseTxns[0], coinbaseKey, scriptPubKey, -1);
    {
        LOCK(cs_main);
        BOOST_REQUIRE(chainActive.Height() + 1 < Params().GetConsensus().DIP0003Height);
    }

    const CBlock block = CreateAndProcessBlock({tx}, scriptPubKey);
    LOCK(cs_main);
    BOOST_REQUIRE(chainActive.Tip()->GetBlockHash() == block.GetHash());
    CBlock block_read;
    BOOST_REQUIRE(ReadBlockFromDisk(block_read, chainActive.Tip(), Params().GetConsensus()));
    BOOST_REQUIRE_EQUAL(block_read.vtx.size(), 2U);
    BOOST_CHECK_EQUAL(block_read.vtx[1]->nVersion, -1);
    BOOST_CHECK_EQUAL(block_read.vtx[1]->nType, TRANSACTION_NORMAL);
    BOOST_CHECK(block_read.vtx[1]->GetHash() == CTransaction(tx).GetHash());
}

BOOST_AUTO_TEST_SUITE_END()
