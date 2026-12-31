// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <coinjoin/coinjoin-server.h>
#include <coinjoin/coinjoin.h>
#include <consensus/validation.h>
#include <key_io.h>
#include <keystore.h>
#include <llmq/quorums_instantsend.h>
#include <script/sign.h>
#include <script/standard.h>
#include <spork.h>
#include <test/test_gobyte.h>
#include <txmempool.h>
#include <univalue.h>
#include <util.h>
#include <utiltime.h>
#include <validation.h>

#include <atomic>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include <boost/test/unit_test.hpp>

namespace {
struct CollateralTestingSetup : public TestChain100Setup {
    CBasicKeyStore keystore;
    const CScript p2pkh{GetScriptForDestination(coinbaseKey.GetPubKey().GetID())};

    CollateralTestingSetup()
    {
        BOOST_REQUIRE(keystore.AddKey(coinbaseKey));
        // The first coinbase output is mature at this height, two more blocks mature two more of them
        CreateAndProcessBlock({}, coinbaseKey);
        CreateAndProcessBlock({}, coinbaseKey);
    }

    // Spends one output and leaves the collateral amount as the fee
    CMutableTransaction Spend(const CTransaction& from, uint32_t n) const
    {
        CMutableTransaction tx;
        tx.vin.emplace_back(COutPoint(from.GetHash(), n));
        tx.vout.emplace_back(from.vout[0].nValue - CCoinJoin::GetCollateralAmount(), p2pkh);
        BOOST_REQUIRE(SignSignature(keystore, from.vout[0].scriptPubKey, tx, 0, from.vout[0].nValue, SIGHASH_ALL));
        return tx;
    }

    CTransaction AddToMempool(const CMutableTransaction& tx) const
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_REQUIRE(AcceptToMemoryPool(mempool, state, MakeTransactionRef(tx), nullptr /* pfMissingInputs */, false /* bypass_limits */, 0 /* nAbsurdFee */));
        return CTransaction(tx);
    }
};

// Turns InstantSend on. Other tests may have added spork addresses, so this signs with as many keys as needed.
struct InstantSendCollateralTestingSetup : public CollateralTestingSetup {
    std::vector<CKey> spork_keys;

    InstantSendCollateralTestingSetup()
    {
        do {
            spork_keys.emplace_back();
            spork_keys.back().MakeNewKey(true);
            BOOST_REQUIRE(sporkManager.SetSporkAddress(EncodeDestination(spork_keys.back().GetPubKey().GetID())));
        } while (!sporkManager.SetMinSporkKeys(spork_keys.size()));
        SetInstantSendSpork(0);
        BOOST_REQUIRE(llmq::IsInstantSendEnabled());
    }

    ~InstantSendCollateralTestingSetup()
    {
        SetInstantSendSpork(4070908800ULL);
        sporkManager.Clear();
    }

    void SetInstantSendSpork(int64_t value) const
    {
        for (const auto& key : spork_keys) {
            BOOST_CHECK(sporkManager.SetPrivKey(EncodeSecret(key)));
            BOOST_CHECK(sporkManager.UpdateSpork(SPORK_2_INSTANTSEND_ENABLED, value, *connman));
        }
    }

    static void LockTransaction(const CTransaction& tx)
    {
        auto islock = std::make_shared<llmq::CInstantSendLock>();
        for (const auto& txin : tx.vin) islock->inputs.push_back(txin.prevout);
        islock->txid = tx.GetHash();
        llmq::quorumInstantSendManager->ProcessInstantSendLock(-1, ::SerializeHash(*islock), islock);
        BOOST_REQUIRE(llmq::quorumInstantSendManager->IsLocked(tx.GetHash()));
    }
};

//! Re-export the protected static validation helper so it can be called directly
struct InOutsChecker : CCoinJoinBaseSession {
    using CCoinJoinBaseSession::IsValidInOuts;
};
} // namespace

// Puts the server into a session state without a running masternode
struct CCoinJoinServerTest {
    CCoinJoinServer server;
    CConnman& connman;

    explicit CCoinJoinServerTest(CConnman& connman_in) :
        connman(connman_in)
    {
        fMasternodeMode = true;
        server.fUnitTest = true;
    }
    ~CCoinJoinServerTest() { fMasternodeMode = false; }

    static int Denom() { return CCoinJoin::AmountToDenomination(CCoinJoin::GetSmallestDenomination()); }

    static CMutableTransaction MakeCollateral(uint32_t n)
    {
        CMutableTransaction tx;
        tx.vin.emplace_back(COutPoint(uint256S("c0"), n));
        tx.vout.emplace_back(COIN, CScript() << OP_TRUE);
        return tx;
    }

    PoolMessage CreateSession(const CMutableTransaction& collateral)
    {
        PoolMessage message{MSG_NOERR};
        const bool created = server.CreateNewSession(CCoinJoinAccept(Denom(), collateral), message, connman);
        // There is no message if a session exists already
        return created || message != MSG_NOERR ? message : ERR_MODE;
    }
    PoolMessage JoinSession(const CMutableTransaction& collateral)
    {
        PoolMessage message{MSG_NOERR};
        const bool joined = server.AddUserToExistingSession(CCoinJoinAccept(Denom(), collateral), message);
        BOOST_CHECK_EQUAL(joined, message == MSG_NOERR);
        return message;
    }

    void Seed(PoolState state, const std::vector<CMutableTransaction>& collaterals, const std::vector<CCoinJoinEntry>& entries)
    {
        LOCK(server.cs_coinjoin);
        server.SetNull();
        server.nSessionID = 1;
        server.nSessionDenom = Denom();
        for (const auto& collateral : collaterals) server.m_session_collaterals.Add(collateral);
        server.vecEntries = entries;
        server.SetState(state);
        server.nTimeLastSuccessfulStep = 0; // timed out
    }

    void StartCharging(const CMutableTransaction& collateral) { WITH_LOCK(server.cs_coinjoin, server.m_collaterals_being_charged.push_back(MakeTransactionRef(collateral))); }
    size_t CountCharging() { return WITH_LOCK(server.cs_coinjoin, return server.m_collaterals_being_charged.size()); }
    size_t CountParticipants() { return WITH_LOCK(server.cs_coinjoin, return server.m_session_collaterals.size()); }
    void Expire() { server.nTimeLastSuccessfulStep = 0; }
    void Reset() { WITH_LOCK(server.cs_coinjoin, server.SetNull()); }
    void CheckPool() { server.CheckPool(connman); }
    void CreateFinalTransaction(int session_id) { server.CreateFinalTransaction(connman, session_id, false /* charge_fees */); }
    void CommitFinalTransaction(int session_id) { server.CommitFinalTransaction(connman, session_id); }
};

BOOST_AUTO_TEST_SUITE(coinjoin_inouts_tests)

BOOST_FIXTURE_TEST_CASE(collateral_input_lookup, InstantSendCollateralTestingSetup)
{
    // An input from a block needs no lock
    BOOST_CHECK(CCoinJoin::IsCollateralValid(Spend(coinbaseTxns[0], 0)));

    // An input from the mempool needs one
    const CTransaction unlocked = AddToMempool(Spend(coinbaseTxns[1], 0));
    BOOST_CHECK(!CCoinJoin::IsCollateralValid(Spend(unlocked, 0)));
    const CTransaction locked = AddToMempool(Spend(coinbaseTxns[2], 0));
    LockTransaction(locked);
    BOOST_CHECK(CCoinJoin::IsCollateralValid(Spend(locked, 0)));

    // Unknown outputs of transactions in a block and in the mempool
    for (const CTransaction& tx : {coinbaseTxns[0], unlocked, locked}) {
        BOOST_CHECK(!CCoinJoin::IsCollateralValid(Spend(tx, tx.vout.size())));
        BOOST_CHECK(!CCoinJoin::IsCollateralValid(Spend(tx, std::numeric_limits<uint32_t>::max())));
    }

    // Already spent, in a block and in the mempool
    BOOST_CHECK(!CCoinJoin::IsCollateralValid(Spend(coinbaseTxns[1], 0)));
    AddToMempool(Spend(locked, 0));
    BOOST_CHECK(!CCoinJoin::IsCollateralValid(Spend(locked, 0)));
}

BOOST_FIXTURE_TEST_CASE(collateral_has_one_input_and_one_output, CollateralTestingSetup)
{
    // Each one pays the collateral fee from mature coinbase outputs and passes every other check
    const auto make_collateral = [&](size_t inputs, size_t outputs) {
        CMutableTransaction tx;
        CAmount value_in{0};
        for (size_t i = 0; i < inputs; ++i) {
            tx.vin.emplace_back(COutPoint(coinbaseTxns[i].GetHash(), 0));
            value_in += coinbaseTxns[i].vout[0].nValue;
        }
        const CAmount value_out{value_in - CCoinJoin::GetCollateralAmount()};
        for (size_t i = 0; i < outputs; ++i) {
            tx.vout.emplace_back(i == 0 ? value_out - CAmount(outputs - 1) * COIN : COIN, p2pkh);
        }
        for (size_t i = 0; i < inputs; ++i) {
            BOOST_REQUIRE(SignSignature(keystore, coinbaseTxns[i], tx, i, SIGHASH_ALL));
        }
        return CTransaction(tx);
    };

    BOOST_CHECK(CCoinJoin::IsCollateralValid(make_collateral(1, 1)));
    BOOST_CHECK(!CCoinJoin::IsCollateralValid(make_collateral(2, 1)));
    BOOST_CHECK(!CCoinJoin::IsCollateralValid(make_collateral(1, 2)));
}

BOOST_FIXTURE_TEST_CASE(validation_uses_session_denom_snapshot, TestingSetup)
{
    const int session_denom{CCoinJoin::AmountToDenomination(CCoinJoin::GetSmallestDenomination())};
    const std::vector<CTxIn> vin{CTxIn(COutPoint(uint256S("1"), 0))};
    const std::vector<CTxOut> vout{CTxOut(CCoinJoin::GetSmallestDenomination(), GetScriptForDestination(CKeyID(uint160(std::vector<unsigned char>(20, 1)))))};
    PoolMessage message{MSG_NOERR};
    bool consume_collateral{false};

    // Outputs matching the captured denomination pass the denom check and fail only later on the unknown input
    BOOST_CHECK(!InOutsChecker::IsValidInOuts(vin, vout, session_denom, message, &consume_collateral));
    BOOST_CHECK_EQUAL(message, ERR_MISSING_TX);
    BOOST_CHECK(!consume_collateral);

    // A mismatched captured denomination is rejected up front and flags the entry's collateral for consumption
    const int other_denom{CCoinJoin::AmountToDenomination(CCoinJoin::GetStandardDenominations().front())};
    BOOST_REQUIRE(other_denom != session_denom);
    BOOST_CHECK(!InOutsChecker::IsValidInOuts(vin, vout, other_denom, message, &consume_collateral));
    BOOST_CHECK_EQUAL(message, ERR_DENOM);
    BOOST_CHECK(consume_collateral);
}

BOOST_FIXTURE_TEST_CASE(server_timeout_resets_only_sessions_that_cannot_advance, TestingSetup)
{
    // The final collateral, entry or signature can arrive after the scheduler's own CheckPool()
    // snapshot. A timed-out session that can still advance must be left for the next tick
    // instead of being discarded, and one that cannot must still be reset.
    const size_t min = CCoinJoin::GetMinPoolParticipants();
    struct Case {
        std::string name;
        PoolState state;
        bool timed_out;
        bool queue_ready;
        size_t entries;
        size_t collaterals;
        bool signatures_complete;
        bool reset;
    };
    const std::vector<Case> cases{
        {"not timed out", POOL_STATE_SIGNING, false, false, min, min, false, false},
        {"ready queue", POOL_STATE_QUEUE, true, true, 0, min, false, false},
        {"queue not ready", POOL_STATE_QUEUE, true, false, 0, min - 1, false, true},
        {"every entry in", POOL_STATE_ACCEPTING_ENTRIES, true, false, min, min, false, false},
        {"enough entries, one straggler", POOL_STATE_ACCEPTING_ENTRIES, true, false, min, min + 1, false, false},
        {"too few entries", POOL_STATE_ACCEPTING_ENTRIES, true, false, min - 1, min, false, true},
        {"every input signed", POOL_STATE_SIGNING, true, false, min, min, true, false},
        {"a signature missing", POOL_STATE_SIGNING, true, false, min, min, false, true},
    };
    for (const auto& c : cases) {
        CoinJoinSessionProgress session;
        session.state = c.state;
        session.timed_out = c.timed_out;
        session.queue_ready = c.queue_ready;
        session.entries = c.entries;
        session.collaterals = c.collaterals;
        session.signatures_complete = c.signatures_complete;
        BOOST_CHECK_MESSAGE(ShouldResetTimedOutSession(session) == c.reset, c.name);
    }
}

BOOST_FIXTURE_TEST_CASE(server_admits_each_collateral_once, TestingSetup)
{
    CCoinJoinServerTest test(*connman);
    const CMutableTransaction first = CCoinJoinServerTest::MakeCollateral(0);
    BOOST_CHECK_EQUAL(test.CreateSession(first), MSG_NOERR);

    // The same coin again, also if the transaction is another one
    BOOST_CHECK_EQUAL(test.JoinSession(first), ERR_ALREADY_HAVE);
    CMutableTransaction resigned = first;
    resigned.vout[0].nValue -= 1;
    BOOST_REQUIRE(resigned.GetHash() != first.GetHash());
    BOOST_CHECK_EQUAL(test.JoinSession(resigned), ERR_ALREADY_HAVE);
    BOOST_CHECK_EQUAL(test.CountParticipants(), 1);
    BOOST_CHECK_EQUAL(test.JoinSession(CCoinJoinServerTest::MakeCollateral(1)), MSG_NOERR);
    BOOST_CHECK_EQUAL(test.CountParticipants(), 2);

    // The next session may use it again, but not while it is being charged
    test.Reset();
    test.StartCharging(first);
    BOOST_CHECK_EQUAL(test.CreateSession(resigned), ERR_INVALID_COLLATERAL);
    BOOST_CHECK_EQUAL(test.server.GetState(), int{POOL_STATE_IDLE});
    BOOST_CHECK_EQUAL(test.CreateSession(CCoinJoinServerTest::MakeCollateral(1)), MSG_NOERR);
    BOOST_CHECK_EQUAL(test.JoinSession(resigned), ERR_INVALID_COLLATERAL);
}

BOOST_FIXTURE_TEST_CASE(server_only_completes_the_current_session, TestingSetup)
{
    CCoinJoinServerTest test(*connman);
    std::vector<CMutableTransaction> collaterals;
    std::vector<CCoinJoinEntry> entries;
    for (int i = 0; i < CCoinJoin::GetMinPoolParticipants(); ++i) {
        collaterals.push_back(CCoinJoinServerTest::MakeCollateral(i));
        entries.emplace_back(std::vector<CTxDSIn>(1), std::vector<CTxOut>(1), CTransaction(collaterals.back()));
    }

    // A decision for a session that is gone must not change the one that replaced it
    test.Seed(POOL_STATE_ACCEPTING_ENTRIES, collaterals, entries);
    test.CreateFinalTransaction(2);
    BOOST_CHECK_EQUAL(test.server.GetState(), int{POOL_STATE_ACCEPTING_ENTRIES});
    test.CommitFinalTransaction(1); // not signing yet
    BOOST_CHECK_EQUAL(test.server.GetState(), int{POOL_STATE_ACCEPTING_ENTRIES});
    BOOST_CHECK_EQUAL(test.server.GetEntriesCount(), CCoinJoin::GetMinPoolParticipants());

    test.Seed(POOL_STATE_SIGNING, collaterals, entries);
    test.CommitFinalTransaction(2);
    BOOST_CHECK_EQUAL(test.server.GetState(), int{POOL_STATE_SIGNING});
    BOOST_CHECK_EQUAL(test.server.GetEntriesCount(), CCoinJoin::GetMinPoolParticipants());

    // The current one is completed. Its transaction isn't valid, so it is just reset.
    test.CommitFinalTransaction(1);
    BOOST_CHECK_EQUAL(test.server.GetState(), int{POOL_STATE_IDLE});
    BOOST_CHECK_EQUAL(test.server.GetEntriesCount(), 0);
}

BOOST_FIXTURE_TEST_CASE(server_signing_timeout_charges_each_offender_once, CollateralTestingSetup)
{
    struct DeterministicRandom {
        const bool previous{g_mock_deterministic_tests};
        DeterministicRandom() { g_mock_deterministic_tests = true; }
        ~DeterministicRandom() { g_mock_deterministic_tests = previous; }
    } deterministic_random;
    BOOST_REQUIRE_LE(GetRandInt(100), 33);

    // Participant 0 left 3 inputs unsigned. That is one offender of three, not three.
    CCoinJoinServerTest test(*connman);
    std::vector<CMutableTransaction> collaterals;
    std::vector<CCoinJoinEntry> entries;
    for (int participant = 0; participant < 3; ++participant) {
        collaterals.push_back(Spend(coinbaseTxns[participant], 0));
        std::vector<CTxDSIn> inputs(3);
        for (auto& input : inputs) input.fHasSig = participant != 0;
        entries.emplace_back(inputs, std::vector<CTxOut>(3), CTransaction(collaterals.back()));
    }
    test.Seed(POOL_STATE_SIGNING, collaterals, entries);
    test.server.CheckTimeout(*connman);
    BOOST_CHECK_EQUAL(test.server.GetState(), int{POOL_STATE_IDLE});
    for (int participant = 0; participant < 3; ++participant) {
        BOOST_CHECK_EQUAL(mempool.exists(collaterals[participant].GetHash()), participant == 0);
    }
    // The collateral isn't reserved anymore
    BOOST_CHECK_EQUAL(test.CountCharging(), 0);
}

// Messages, the scheduler and RPC use the server at the same time. ThreadSanitizer finds unlocked data here.
BOOST_FIXTURE_TEST_CASE(server_threads, TestingSetup)
{
    CCoinJoinServerTest test(*connman);
    std::atomic<bool> stop{false};
    std::thread scheduler_thread([&] {
        while (!stop) {
            test.CheckPool();
            test.server.CheckTimeout(*connman);
        }
    });
    std::thread rpc_thread([&] {
        while (!stop) {
            UniValue info;
            test.server.GetJsonInfo(info);
        }
    });
    int sessions{0};
    for (uint32_t i = 0; i < 3000; ++i) {
        // The scheduler thread resets sessions in between, so each of these can fail
        if (test.CreateSession(CCoinJoinServerTest::MakeCollateral(2 * i)) == MSG_NOERR) ++sessions;
        test.JoinSession(CCoinJoinServerTest::MakeCollateral(2 * i + 1));
        test.Expire();
        if (i % 3 == 0) test.Reset();
    }
    stop = true;
    scheduler_thread.join();
    rpc_thread.join();
    BOOST_CHECK_GT(sessions, 0);
}

BOOST_AUTO_TEST_SUITE_END()
