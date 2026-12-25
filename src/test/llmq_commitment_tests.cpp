// Copyright (c) 2025 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <bls/bls.h>
#include <chainparams.h>
#include <consensus/params.h>
#include <llmq/quorums_commitment.h>
#include <random.h>
#include <streams.h>
#include <test/test_gobyte.h>
#include <uint256.h>
#include <univalue.h>
#include <version.h>

#include <boost/test/unit_test.hpp>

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

BOOST_AUTO_TEST_SUITE_END()
