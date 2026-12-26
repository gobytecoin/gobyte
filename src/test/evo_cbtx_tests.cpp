// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <test/test_gobyte.h>

#include <bls/bls.h>
#include <chain.h>
#include <chainparams.h>
#include <compat/endian.h>
#include <consensus/merkle.h>
#include <consensus/validation.h>
#include <evo/cbtx.h>
#include <evo/evodb.h>
#include <evo/specialtx.h>
#include <hash.h>
#include <llmq/quorums_blockprocessor.h>
#include <llmq/quorums_commitment.h>
#include <primitives/block.h>
#include <primitives/transaction.h>
#include <uint256.h>
#include <validation.h>

#include <cassert>
#include <cstdint>
#include <limits>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <boost/test/unit_test.hpp>

using llmq::CFinalCommitment;
using llmq::CFinalCommitmentTxPayload;

namespace {
// Mirrors private DB keys in llmq/quorums_blockprocessor.cpp so tests can install
// mined-commitment state without a full DKG/mining path.
const std::string DB_MINED_COMMITMENT = "q_mc";
const std::string DB_MINED_COMMITMENT_BY_INVERSED_HEIGHT = "q_mcih";

std::tuple<std::string, Consensus::LLMQType, uint32_t> BuildInversedHeightKey(Consensus::LLMQType llmqType, int nMinedHeight)
{
    return std::make_tuple(DB_MINED_COMMITMENT_BY_INVERSED_HEIGHT, llmqType,
        htobe32(std::numeric_limits<uint32_t>::max() - nMinedHeight));
}

// Store a mined commitment as if it was mined at mined_height for the genesis
// quorum base (quorumHeight 0). GetMinedCommitmentsUntilBlock iterates inverted-
// height keys in [pindex->nHeight, 0), so scan height must be >= mined_height
// and mined_height must be > 0 for the entry to be returned.
void WriteMinedCommitment(const CFinalCommitment& qc, const uint256& mined_block_hash, int mined_height)
{
    assert(mined_height > 0);
    const auto llmq_type = static_cast<Consensus::LLMQType>(qc.llmqType);
    evoDb->Write(std::make_pair(DB_MINED_COMMITMENT, std::make_pair(llmq_type, qc.quorumHash)), std::make_pair(qc, mined_block_hash));
    evoDb->Write(BuildInversedHeightKey(llmq_type, mined_height), /* quorumHeight */ 0);
}

CTransactionRef MakeCommitmentTx(const CFinalCommitment& qc, int height)
{
    CFinalCommitmentTxPayload payload;
    payload.nHeight = height;
    payload.commitment = qc;

    CMutableTransaction tx;
    tx.nVersion = 3;
    tx.nType = TRANSACTION_QUORUM_COMMITMENT;
    SetTxPayload(tx, payload);
    return MakeTransactionRef(std::move(tx));
}

CFinalCommitment MakeCommitment(const Consensus::LLMQParams& params, const uint256& quorum_hash)
{
    CBLSSecretKey key;
    key.MakeNewKey();

    CFinalCommitment qc(params, quorum_hash);
    qc.signers.assign(params.size, true);
    qc.validMembers.assign(params.size, true);
    qc.quorumVvecHash = InsecureRand256();
    qc.quorumPublicKey = key.GetPublicKey();
    qc.quorumSig = key.Sign(InsecureRand256());
    qc.membersSig = key.Sign(InsecureRand256());
    return qc;
}

CBlock MakeEmptyBlock()
{
    CBlock block;
    block.vtx.emplace_back(MakeTransactionRef(CMutableTransaction{}));
    return block;
}

void ExpectQuorumMerkleRoot(const CBlock& block, const CBlockIndex* pindex, const CFinalCommitment& qc)
{
    uint256 merkle_root;
    CValidationState state;
    BOOST_REQUIRE(CalcCbTxMerkleRootQuorums(block, pindex, merkle_root, state));
    BOOST_CHECK_EQUAL(merkle_root.ToString(), ComputeMerkleRoot({::SerializeHash(qc)}).ToString());
}

// Activate DIP0003 immediately so GetCommitmentsFromBlock accepts the payload
// at a low height without a long fake chain.
struct Dip3ActiveSetup : public TestingSetup {
    Dip3ActiveSetup() : TestingSetup(CBaseChainParams::REGTEST)
    {
        UpdateDIP3Parameters(1, 1);
    }
};
} // namespace

BOOST_AUTO_TEST_SUITE(evo_cbtx_tests)

// End to end: disconnecting the block that mined a commitment must make a replacement
// commitment for the same quorum base visible, even though the active base-block list
// that keys the cache is unchanged across the swap.
BOOST_FIXTURE_TEST_CASE(qc_hash_cache_invalidated_by_undoblock, Dip3ActiveSetup)
{
    LOCK(cs_main);

    const auto& params = Params().GetConsensus().llmqs.at(Consensus::LLMQ_TEST);
    CBlockIndex* pindex_genesis = chainActive.Genesis();
    BOOST_REQUIRE(pindex_genesis != nullptr);

    const CFinalCommitment qc_a = MakeCommitment(params, pindex_genesis->GetBlockHash());
    const CFinalCommitment qc_b = MakeCommitment(params, pindex_genesis->GetBlockHash());
    BOOST_REQUIRE(::SerializeHash(qc_a) != ::SerializeHash(qc_b));

    const uint256 mined_hash_a = InsecureRand256();
    const uint256 mined_hash_b = InsecureRand256();
    constexpr int mined_height = 1;

    {
        auto dbTx = evoDb->BeginTransaction();
        WriteMinedCommitment(qc_a, mined_hash_a, mined_height);
        dbTx->Commit();
    }

    CBlockIndex index_mined;
    index_mined.nHeight = mined_height;
    index_mined.pprev = pindex_genesis;
    index_mined.phashBlock = &mined_hash_a;

    CBlock block_with_qc = MakeEmptyBlock();
    block_with_qc.vtx.emplace_back(MakeCommitmentTx(qc_a, mined_height));
    const CBlock empty_block = MakeEmptyBlock();

    ExpectQuorumMerkleRoot(empty_block, &index_mined, qc_a);

    {
        auto dbTx = evoDb->BeginTransaction();
        BOOST_REQUIRE(llmq::quorumBlockProcessor->UndoBlock(block_with_qc, &index_mined));
        // Install the replacement while the disconnect transaction is still open.
        WriteMinedCommitment(qc_b, mined_hash_b, mined_height);
        dbTx->Commit();
    }

    ExpectQuorumMerkleRoot(empty_block, &index_mined, qc_b);
}

BOOST_AUTO_TEST_SUITE_END()
