// Copyright (c) 2026-2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <bls/bls.h>
#include <bls/bls_worker.h>
#include <chain.h>
#include <chainparams.h>
#include <crypto/common.h>
#include <evo/deterministicmns.h>
#include <evo/evodb.h>
#include <hash.h>
#include <llmq/quorums_dkgsession.h>
#include <llmq/quorums_dkgsessionhandler.h>
#include <llmq/quorums_dkgsessionmgr.h>
#include <llmq/quorums_utils.h>
#include <masternode/activemasternode.h>
#include <protocol.h>
#include <test/test_gobyte.h>
#include <validation.h>
#include <version.h>

#include <boost/test/unit_test.hpp>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace llmq;

namespace {
const size_t QUORUM_SIZE{5};
const size_t QUORUM_THRESHOLD{3};

/** A quorum of masternodes with known operator keys, in which we are the first member */
struct DKGTestingSetup : public TestingSetup {
    const size_t my_idx{0};

    CBLSWorker worker;
    uint256 quorum_hash;
    CBlockIndex quorum_index;
    std::vector<CDeterministicMNCPtr> mns;
    std::vector<CBLSSecretKey> operator_keys; //!< same order as mns
    BLSIdVector ids;                          //!< same order as mns
    std::unique_ptr<CDKGSession> session;

    DKGTestingSetup() : TestingSetup(CBaseChainParams::REGTEST)
    {
        worker.Start();
        UpdateLLMQTestParams(QUORUM_SIZE, QUORUM_THRESHOLD);

        // The quorum members are cached by block hash, so every test needs its own block
        quorum_hash = InsecureRand256();
        quorum_index.phashBlock = &quorum_hash;
        quorum_index.nHeight = 1;
        {
            LOCK(cs_main);
            quorum_index.pprev = chainActive.Genesis();
        }

        std::map<uint256, CBLSSecretKey> keys;
        CDeterministicMNList list(quorum_hash, quorum_index.nHeight, 0);
        for (size_t i = 0; i < QUORUM_SIZE; i++) {
            auto dmn = std::make_shared<CDeterministicMN>(i);
            dmn->proTxHash = InsecureRand256();
            dmn->collateralOutpoint = COutPoint(InsecureRand256(), 0);
            dmn->nOperatorReward = 0;

            CBLSSecretKey key;
            key.MakeNewKey();
            keys.emplace(dmn->proTxHash, key);

            auto state = std::make_shared<CDeterministicMNState>();
            WriteLE32(state->keyIDOwner.begin(), i + 1);
            state->pubKeyOperator.Set(key.GetPublicKey());
            state->UpdateConfirmedHash(dmn->proTxHash, InsecureRand256());
            dmn->pdmnState = state;
            list.AddMN(dmn);
        }
        evoDb->Write(std::make_pair(std::string("dmn_S"), quorum_hash), list);

        mns = CLLMQUtils::GetAllQuorumMembers(Consensus::LLMQ_TEST, &quorum_index);
        BOOST_REQUIRE_EQUAL(mns.size(), QUORUM_SIZE);
        for (const auto& dmn : mns) {
            operator_keys.emplace_back(keys.at(dmn->proTxHash));
            ids.emplace_back(CBLSId::FromHash(dmn->proTxHash));
        }

        activeMasternodeInfo.proTxHash = mns[my_idx]->proTxHash;
        activeMasternodeInfo.blsKeyOperator = std::make_unique<CBLSSecretKey>(operator_keys[my_idx]);
        session = NewSession(mns[my_idx]->proTxHash);
    }

    ~DKGTestingSetup()
    {
        session.reset();
        activeMasternodeInfo.blsKeyOperator.reset();
        activeMasternodeInfo.proTxHash.SetNull();
        worker.Stop();
    }

    std::unique_ptr<CDKGSession> NewSession(const uint256& pro_tx_hash)
    {
        const auto& params = Params().GetConsensus().llmqs.at(Consensus::LLMQ_TEST);
        auto ret = std::make_unique<CDKGSession>(params, worker, *quorumDKGSessionManager);
        BOOST_REQUIRE(ret->Init(&quorum_index, mns, pro_tx_hash));
        return ret;
    }

    template <typename Message>
    void FillHeader(Message& msg, size_t sender) const
    {
        msg.llmqType = Consensus::LLMQ_TEST;
        msg.quorumHash = quorum_hash;
        msg.proTxHash = mns[sender]->proTxHash;
    }

    /** If my_share is set, the sender encrypts it for us instead of the right share */
    CDKGContribution MakeContribution(size_t sender, const CBLSSecretKey* my_share = nullptr)
    {
        CDKGContribution qc;
        FillHeader(qc, sender);
        BLSSecretKeyVector shares;
        BOOST_REQUIRE(worker.GenerateContributions(QUORUM_THRESHOLD, ids, qc.vvec, shares));
        if (my_share != nullptr) {
            shares[my_idx] = *my_share;
        }
        qc.contributions = std::make_shared<CBLSIESMultiRecipientObjects<CBLSSecretKey>>();
        qc.contributions->InitEncrypt(QUORUM_SIZE);
        for (size_t i = 0; i < QUORUM_SIZE; i++) {
            BOOST_REQUIRE(qc.contributions->Encrypt(i, operator_keys[i].GetPublicKey(), shares[i], PROTOCOL_VERSION));
        }
        qc.sig = operator_keys[sender].Sign(qc.GetSignHash());
        return qc;
    }

    template <typename Message>
    static bool PreVerify(const CDKGSession& to, const Message& msg, bool& ban)
    {
        return to.PreVerifyMessage(::SerializeHash(msg), msg, ban);
    }

    /** Pass on a message in the same way as CDKGSessionHandler does */
    template <typename Message>
    static void Receive(CDKGSession& to, const Message& msg)
    {
        bool ban{false};
        BOOST_REQUIRE(PreVerify(to, msg, ban));
        to.ReceiveMessage(::SerializeHash(msg), msg, ban);
        BOOST_CHECK(!ban);
    }

    template <typename Message>
    static void CheckBanned(const CDKGSession& to, const Message& msg)
    {
        bool ban{false};
        BOOST_CHECK(!PreVerify(to, msg, ban));
        BOOST_CHECK(ban);
    }

    /** The members we complain about once all contributions were received */
    std::vector<bool> GetComplaints()
    {
        CDKGPendingMessages pending(10, MSG_QUORUM_COMPLAINT);
        session->VerifyAndComplain(pending);
        const auto msgs = pending.PopAndDeserializeMessages<CDKGComplaint>(10);
        if (msgs.empty()) {
            return std::vector<bool>(QUORUM_SIZE, false);
        }
        BOOST_REQUIRE_EQUAL(msgs.size(), 1U);
        BOOST_REQUIRE(msgs[0].second != nullptr);
        BOOST_CHECK(msgs[0].second->badMembers == std::vector<bool>(QUORUM_SIZE, false));
        return msgs[0].second->complainForMembers;
    }
};
} // namespace

BOOST_FIXTURE_TEST_SUITE(llmq_dkg_tests, DKGTestingSetup)

BOOST_AUTO_TEST_CASE(honest_members)
{
    for (size_t i = 0; i < QUORUM_SIZE; i++) {
        Receive(*session, MakeContribution(i));
    }
    BOOST_CHECK(GetComplaints() == std::vector<bool>(QUORUM_SIZE, false));

    CDKGPendingMessages pending(10, MSG_QUORUM_PREMATURE_COMMITMENT);
    session->VerifyAndCommit(pending);
    const auto msgs = pending.PopAndDeserializeMessages<CDKGPrematureCommitment>(10);
    BOOST_REQUIRE_EQUAL(msgs.size(), 1U);
    BOOST_REQUIRE(msgs[0].second != nullptr);
    BOOST_CHECK(msgs[0].second->validMembers == std::vector<bool>(QUORUM_SIZE, true));
}

// The signatures of a batch are aggregated, and only valid ones can be. Anybody can send these messages, so
// this has to be found out before the batch verification.
BOOST_AUTO_TEST_CASE(invalid_signature)
{
    CDKGContribution contribution{MakeContribution(1)};
    contribution.sig = CBLSSignature();
    CheckBanned(*session, contribution);

    CDKGComplaint complaint(Params().GetConsensus().llmqs.at(Consensus::LLMQ_TEST));
    FillHeader(complaint, 1);
    CheckBanned(*session, complaint);
    complaint.sig = operator_keys[1].Sign(complaint.GetSignHash());
    bool ban{false};
    BOOST_CHECK(PreVerify(*session, complaint, ban));

    CDKGJustification justification;
    FillHeader(justification, 1);
    justification.contributions.emplace_back(0, operator_keys[1]);
    CheckBanned(*session, justification);
    justification.sig = operator_keys[1].Sign(justification.GetSignHash());
    BOOST_CHECK(PreVerify(*session, justification, ban));
}

// A share can be decrypted and still not be a valid key. Only its sender may be complained about.
BOOST_AUTO_TEST_CASE(invalid_share)
{
    const CBLSSecretKey invalid_share;
    for (size_t i = 0; i < QUORUM_SIZE; i++) {
        Receive(*session, i == 2 ? MakeContribution(i, &invalid_share) : MakeContribution(i));
    }
    std::vector<bool> expected(QUORUM_SIZE, false);
    expected[2] = true;
    BOOST_CHECK(GetComplaints() == expected);
}

// Copying only the verification vector gives shares that don't belong to it. The member it was copied from
// did nothing wrong.
BOOST_AUTO_TEST_CASE(copied_verification_vector)
{
    const CDKGContribution original{MakeContribution(1)};
    for (size_t i = 0; i < QUORUM_SIZE; i++) {
        CDKGContribution qc{i == 1 ? original : MakeContribution(i)};
        if (i == 2) {
            qc.vvec = original.vvec;
            qc.sig = operator_keys[i].Sign(qc.GetSignHash());
        }
        Receive(*session, qc);
    }
    std::vector<bool> expected(QUORUM_SIZE, false);
    expected[2] = true;
    BOOST_CHECK(GetComplaints() == expected);
}

// Copying the encrypted shares as well gives a contribution that verifies. The quorum verification vector can't
// be built from both, so the others must continue without them.
BOOST_AUTO_TEST_CASE(copied_contribution)
{
    const CDKGContribution original{MakeContribution(1)};
    for (size_t i = 0; i < QUORUM_SIZE; i++) {
        CDKGContribution qc{i == 1 ? original : MakeContribution(i)};
        if (i == 2) {
            qc.vvec = original.vvec;
            qc.contributions = original.contributions;
            qc.sig = operator_keys[i].Sign(qc.GetSignHash());
        }
        Receive(*session, qc);
    }
    BOOST_CHECK(GetComplaints() == std::vector<bool>(QUORUM_SIZE, false));

    CDKGPendingMessages pending(10, MSG_QUORUM_PREMATURE_COMMITMENT);
    session->VerifyAndCommit(pending);
    const auto msgs = pending.PopAndDeserializeMessages<CDKGPrematureCommitment>(10);
    BOOST_REQUIRE_EQUAL(msgs.size(), 1U);
    BOOST_REQUIRE(msgs[0].second != nullptr);
    std::vector<bool> expected(QUORUM_SIZE, true);
    expected[1] = false;
    expected[2] = false;
    BOOST_CHECK(msgs[0].second->validMembers == expected);
}

BOOST_AUTO_TEST_CASE(justification_index)
{
    CDKGJustification justification;
    FillHeader(justification, 1);
    justification.contributions.emplace_back(QUORUM_SIZE - 1, operator_keys[1]);
    justification.sig = operator_keys[1].Sign(justification.GetSignHash());
    bool ban{false};
    BOOST_CHECK(PreVerify(*session, justification, ban));

    // The first index after the last member
    justification.contributions[0].first = QUORUM_SIZE;
    justification.sig = operator_keys[1].Sign(justification.GetSignHash());
    CheckBanned(*session, justification);
}

// Nodes that are not in the quorum also process its messages, but don't mark members without a contribution as bad
BOOST_AUTO_TEST_CASE(justification_without_contribution)
{
    const auto observer = NewSession(uint256());

    CDKGComplaint complaint(Params().GetConsensus().llmqs.at(Consensus::LLMQ_TEST));
    FillHeader(complaint, 1);
    complaint.complainForMembers[2] = true;
    complaint.sig = operator_keys[1].Sign(complaint.GetSignHash());
    Receive(*observer, complaint);

    CDKGJustification justification;
    FillHeader(justification, 2);
    justification.contributions.emplace_back(1, operator_keys[2]);
    justification.sig = operator_keys[2].Sign(justification.GetSignHash());
    Receive(*observer, justification);
    BOOST_CHECK(observer->GetMember(mns[2]->proTxHash)->bad);
}

BOOST_AUTO_TEST_CASE(pending_message_limits)
{
    CDKGPendingMessages pending(2, MSG_QUORUM_CONTRIB, 100);
    int count{0};
    auto push = [&](NodeId from, const uint256& proTxHash, size_t size = 10) {
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss << count++;
        ss.resize(size);
        pending.PushPendingMessage(from, proTxHash, ss);
    };
    auto pop = [&] { return pending.PopPendingMessages(100).size(); };
    const uint256 mn1 = uint256S("1"), mn2 = uint256S("2");

    // The limit is for the masternode. It doesn't help to use another connection.
    for (NodeId id = 0; id < 5; id++) push(id, mn1);
    BOOST_CHECK_EQUAL(pop(), 2U);
    push(6, mn1);
    BOOST_CHECK_EQUAL(pop(), 0U);
    push(7, mn2);
    BOOST_CHECK_EQUAL(pop(), 1U);

    // All unverified peers share one limit, and there is none for our own messages
    for (NodeId id = 10; id < 15; id++) push(id, uint256());
    BOOST_CHECK_EQUAL(pop(), 2U);
    for (int i = 0; i < 5; i++) push(-1, uint256(), 200);
    BOOST_CHECK_EQUAL(pop(), 5U);

    // Large messages and duplicates don't count
    pending.Clear();
    push(1, mn1, 101);
    for (int i = 0; i < 3; i++) {
        count = 1000;
        push(1, mn1);
    }
    BOOST_CHECK_EQUAL(pop(), 1U);
    push(1, mn1, 100);
    BOOST_CHECK_EQUAL(pop(), 1U);
}

// One invalid signature makes the whole batch fail. Only the node that sent it may be punished.
BOOST_AUTO_TEST_CASE(batch_with_invalid_signature)
{
    auto make_batch = [&](const std::vector<NodeId>& nodes, size_t invalid) {
        std::vector<std::pair<NodeId, std::shared_ptr<CDKGComplaint>>> batch;
        for (size_t i = 0; i < nodes.size(); i++) {
            auto msg = std::make_shared<CDKGComplaint>(Params().GetConsensus().llmqs.at(Consensus::LLMQ_TEST));
            FillHeader(*msg, i);
            msg->sig = operator_keys[i == invalid ? i + 1 : i].Sign(msg->GetSignHash());
            batch.emplace_back(nodes[i], msg);
        }
        return batch;
    };
    const std::vector<NodeId> nodes{10, 11, 12};
    BOOST_CHECK(BatchVerifyMessageSigs(*session, make_batch(nodes, nodes.size())).empty());
    for (size_t i = 0; i < nodes.size(); i++) {
        BOOST_CHECK(BatchVerifyMessageSigs(*session, make_batch(nodes, i)) == std::set<NodeId>{nodes[i]});
    }
    BOOST_CHECK(BatchVerifyMessageSigs(*session, make_batch({10, 10, 10}, 1)) == std::set<NodeId>{10});
}

BOOST_AUTO_TEST_SUITE_END()
