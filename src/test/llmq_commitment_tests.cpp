// Copyright (c) 2025 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <bls/bls.h>
#include <chainparams.h>
#include <consensus/params.h>
#include <consensus/validation.h>
#include <evo/specialtx.h>
#include <llmq/quorums_commitment.h>
#include <random.h>
#include <streams.h>
#include <test/test_gobyte.h>
#include <uint256.h>
#include <univalue.h>
#include <validation.h>
#include <version.h>

#include <boost/test/unit_test.hpp>

#include <memory>
#include <string>
#include <vector>

using llmq::CFinalCommitment;

namespace {
struct RegTestSetup : public BasicTestingSetup {
    RegTestSetup() : BasicTestingSetup(CBaseChainParams::REGTEST) {}
    const Consensus::LLMQParams& params{Params().GetConsensus().llmqs.at(Consensus::LLMQ_TEST)};
};

CBLSSecretKey MakeKey()
{
    CBLSSecretKey key;
    key.MakeNewKey();
    return key;
}

CFinalCommitment MakeFullCommitment(const Consensus::LLMQParams& params)
{
    CFinalCommitment commitment(params, InsecureRand256());
    commitment.signers.assign(params.size, true);
    commitment.validMembers.assign(params.size, true);
    commitment.quorumVvecHash = InsecureRand256();
    commitment.quorumPublicKey = MakeKey().GetPublicKey();
    commitment.quorumSig = MakeKey().Sign(InsecureRand256());
    commitment.membersSig = MakeKey().Sign(InsecureRand256());
    return commitment;
}

UniValue ToJson(const CFinalCommitment& commitment)
{
    UniValue json;
    commitment.ToJson(json);
    return json;
}

struct CommitmentBlockSetup : public TestChainDIP3Setup {
    CFinalCommitment NullCommitment(int type, int size, int quorumHeight = 10)
    {
        CFinalCommitment commitment;
        commitment.llmqType = static_cast<Consensus::LLMQType>(type);
        commitment.quorumHash = WITH_LOCK(cs_main, return chainActive[quorumHeight]->GetBlockHash());
        commitment.signers.resize(size);
        commitment.validMembers.resize(size);
        return commitment;
    }

    CMutableTransaction MakeTx(const CFinalCommitment& commitment)
    {
        llmq::CFinalCommitmentTxPayload payload;
        payload.nHeight = WITH_LOCK(cs_main, return chainActive.Height()) + 1;
        payload.commitment = commitment;
        CMutableTransaction tx;
        tx.nVersion = 3;
        tx.nType = TRANSACTION_QUORUM_COMMITMENT;
        SetTxPayload(tx, payload);
        return tx;
    }

    // The reason why a block with this commitment is refused, empty if it's valid
    std::string Check(const CFinalCommitment& commitment)
    {
        const CBlock block = CreateBlock({MakeTx(commitment)}, coinbaseKey);
        LOCK(cs_main);
        CValidationState state;
        TestBlockValidity(state, Params(), block, chainActive.Tip());
        return state.GetRejectReason();
    }

    // The same for the transaction alone. CreateBlock can't make blocks with invalid non-null commitments
    std::string CheckTx(const CFinalCommitment& commitment)
    {
        const CTransaction tx(MakeTx(commitment));
        LOCK(cs_main);
        CValidationState state;
        CheckSpecialTx(tx, chainActive.Tip(), state, *pcoinsTip);
        return state.GetRejectReason();
    }
};
} // namespace

BOOST_FIXTURE_TEST_SUITE(llmq_commitment_tests, RegTestSetup)

BOOST_AUTO_TEST_CASE(commitment_counting)
{
    CFinalCommitment commitment;
    BOOST_CHECK_EQUAL(commitment.CountSigners(), 0);
    BOOST_CHECK_EQUAL(commitment.CountValidMembers(), 0);

    commitment.signers = {true, false, true, true, false};
    commitment.validMembers = {true, true, false, true, true};
    BOOST_CHECK_EQUAL(commitment.CountSigners(), 3);
    BOOST_CHECK_EQUAL(commitment.CountValidMembers(), 4);

    commitment.signers.assign(10, false);
    commitment.validMembers.assign(10, true);
    BOOST_CHECK_EQUAL(commitment.CountSigners(), 0);
    BOOST_CHECK_EQUAL(commitment.CountValidMembers(), 10);
}

BOOST_AUTO_TEST_CASE(commitment_verify_sizes)
{
    CFinalCommitment commitment(params, uint256());
    BOOST_CHECK(commitment.VerifySizes(params));

    commitment.signers.resize(params.size + 1);
    BOOST_CHECK(!commitment.VerifySizes(params));

    commitment.signers.resize(params.size);
    commitment.validMembers.resize(params.size - 1);
    BOOST_CHECK(!commitment.VerifySizes(params));
}

BOOST_AUTO_TEST_CASE(commitment_serialization)
{
    const CFinalCommitment commitment = MakeFullCommitment(params);
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << commitment;

    CFinalCommitment deserialized;
    ss >> deserialized;
    BOOST_CHECK(ss.empty());

    BOOST_CHECK_EQUAL(commitment.nVersion, deserialized.nVersion);
    BOOST_CHECK_EQUAL(commitment.llmqType, deserialized.llmqType);
    BOOST_CHECK(commitment.quorumHash == deserialized.quorumHash);
    BOOST_CHECK(commitment.signers == deserialized.signers);
    BOOST_CHECK(commitment.validMembers == deserialized.validMembers);
    BOOST_CHECK(commitment.quorumPublicKey == deserialized.quorumPublicKey);
    BOOST_CHECK(commitment.quorumVvecHash == deserialized.quorumVvecHash);
    BOOST_CHECK(commitment.quorumSig == deserialized.quorumSig);
    BOOST_CHECK(commitment.membersSig == deserialized.membersSig);
}

BOOST_AUTO_TEST_CASE(commitment_json)
{
    CFinalCommitment commitment = MakeFullCommitment(params);
    commitment.signers[0] = false;
    UniValue json = ToJson(commitment);
    BOOST_CHECK_EQUAL(json["llmqType"].get_int(), int{Consensus::LLMQ_TEST});
    BOOST_CHECK_EQUAL(json["quorumHash"].get_str(), commitment.quorumHash.ToString());
    BOOST_CHECK_EQUAL(json["signersCount"].get_int(), params.size - 1);
    BOOST_CHECK_EQUAL(json["validMembersCount"].get_int(), params.size);
    BOOST_CHECK_EQUAL(json["quorumPublicKey"].get_str(), commitment.quorumPublicKey.ToString());
    BOOST_CHECK_EQUAL(json["quorumSig"].get_str(), commitment.quorumSig.ToString());
    BOOST_CHECK_EQUAL(json["membersSig"].get_str(), commitment.membersSig.ToString());

    // The bits of each byte are written lowest first, and the last byte is padded with zeros
    commitment.signers.clear();
    commitment.validMembers = {true, false, true, false, true, false, true, false};
    json = ToJson(commitment);
    BOOST_CHECK_EQUAL(json["signers"].get_str(), "");
    BOOST_CHECK_EQUAL(json["validMembers"].get_str(), "55");

    commitment.signers = {false, true, false, true, false, true, false, true};
    commitment.validMembers = {true, true, true, true, true};
    json = ToJson(commitment);
    BOOST_CHECK_EQUAL(json["signers"].get_str(), "aa");
    BOOST_CHECK_EQUAL(json["validMembers"].get_str(), "1f");
}

BOOST_AUTO_TEST_CASE(commitment_null)
{
    // The type, the quorum hash and unset bits don't make a commitment non-null
    const CFinalCommitment null_commitment(params, InsecureRand256());
    BOOST_CHECK(null_commitment.IsNull());
    BOOST_CHECK(null_commitment.VerifyNull());

    // Every other field does
    std::vector<CFinalCommitment> commitments(6, null_commitment);
    commitments[0].signers[0] = true;
    commitments[1].validMembers[0] = true;
    commitments[2].quorumPublicKey = MakeKey().GetPublicKey();
    commitments[3].quorumVvecHash = InsecureRand256();
    commitments[4].quorumSig = MakeKey().Sign(InsecureRand256());
    commitments[5].membersSig = MakeKey().Sign(InsecureRand256());
    for (const auto& commitment : commitments) {
        BOOST_CHECK(!commitment.IsNull());
        BOOST_CHECK(!commitment.VerifyNull());
    }

    // A null commitment still needs a known type and the right sizes
    CFinalCommitment wrong_type{null_commitment};
    wrong_type.llmqType = Consensus::LLMQ_NONE;
    BOOST_CHECK(wrong_type.IsNull());
    BOOST_CHECK(!wrong_type.VerifyNull());

    CFinalCommitment wrong_size{null_commitment};
    wrong_size.signers.resize(params.size + 1);
    BOOST_CHECK(wrong_size.IsNull());
    BOOST_CHECK(!wrong_size.VerifyNull());
}

BOOST_FIXTURE_TEST_CASE(null_commitment_of_inactive_type, CommitmentBlockSetup)
{
    const int unknown = 99;
    const int known = Consensus::LLMQ_12_67; // starts with the masternode reset
    const int size = Params().GetConsensus().llmqs.at(Consensus::LLMQ_12_67).size;
    BOOST_REQUIRE(!Params().GetConsensus().llmqs.count(static_cast<Consensus::LLMQType>(unknown)));

    CFinalCommitment nonNull = NullCommitment(known, size);
    nonNull.quorumVvecHash = InsecureRand256();
    CFinalCommitment nonNullUnknown = nonNull;
    nonNullUnknown.llmqType = static_cast<Consensus::LLMQType>(unknown);

    // The block at this height is the last one that is checked like in version 0.16
    const int nResetHeight = WITH_LOCK(cs_main, return chainActive.Height()) + 3;
    UpdateMasternodeResetParameters(nResetHeight, 1);

    while (true) {
        const int nHeight = WITH_LOCK(cs_main, return chainActive.Height()) + 1;
        BOOST_TEST_MESSAGE("block " << nHeight);
        const bool lenient = nHeight <= nResetHeight;
        BOOST_CHECK_EQUAL(Check(NullCommitment(unknown, 0)), lenient ? "" : "bad-qc-type");
        BOOST_CHECK_EQUAL(Check(NullCommitment(unknown, 400)), lenient ? "" : "bad-qc-type");
        BOOST_CHECK_EQUAL(Check(NullCommitment(known, size)), lenient ? "" : "bad-qc-not-allowed");
        BOOST_CHECK_EQUAL(Check(NullCommitment(known, size + 1)), lenient ? "" : "bad-qc-invalid-null");

        // Always refused: other commitments of these types, unknown quorum blocks, wrong sizes for an active type
        BOOST_CHECK_EQUAL(CheckTx(nonNull), "bad-qc-invalid");
        BOOST_CHECK_EQUAL(CheckTx(nonNullUnknown), "bad-qc-type");
        CFinalCommitment noQuorumBlock = NullCommitment(unknown, 0);
        noQuorumBlock.quorumHash = InsecureRand256();
        BOOST_CHECK_EQUAL(Check(noQuorumBlock), "bad-qc-quorum-hash");
        BOOST_CHECK_EQUAL(Check(NullCommitment(Consensus::LLMQ_TEST, 0)), "bad-qc-invalid-null");

        if (!lenient) {
            break;
        }

        // Connect such a block, and disconnect it once
        const CBlock block = CreateBlock({MakeTx(NullCommitment(unknown, 5))}, coinbaseKey);
        ProcessNewBlock(Params(), std::make_shared<const CBlock>(block), true, nullptr);
        BOOST_REQUIRE(WITH_LOCK(cs_main, return chainActive.Tip()->GetBlockHash()) == block.GetHash());
        {
            LOCK(cs_main);
            CValidationState state;
            BOOST_REQUIRE(InvalidateBlock(state, Params(), chainActive.Tip()));
        }
        BOOST_REQUIRE_EQUAL(WITH_LOCK(cs_main, return chainActive.Height()), nHeight - 1);
        CreateAndProcessBlock({}, coinbaseKey);
        BOOST_REQUIRE_EQUAL(WITH_LOCK(cs_main, return chainActive.Height()), nHeight);
    }
}

BOOST_AUTO_TEST_SUITE_END()
