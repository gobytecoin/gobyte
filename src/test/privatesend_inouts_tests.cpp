// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <base58.h>
#include <consensus/validation.h>
#include <keystore.h>
#include <llmq/quorums_instantsend.h>
#include <privatesend/privatesend.h>
#include <script/sign.h>
#include <script/standard.h>
#include <spork.h>
#include <test/test_gobyte.h>
#include <txmempool.h>
#include <validation.h>

#include <limits>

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
        tx.vout.emplace_back(from.vout[0].nValue - CPrivateSend::GetCollateralAmount(), p2pkh);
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
            BOOST_CHECK(sporkManager.SetPrivKey(CBitcoinSecret(key).ToString()));
            BOOST_CHECK(sporkManager.UpdateSpork(SPORK_2_INSTANTSEND_ENABLED, value, *connman));
        }
    }

    static void LockTransaction(const CTransaction& tx)
    {
        llmq::CInstantSendLock islock;
        for (const auto& txin : tx.vin) islock.inputs.push_back(txin.prevout);
        islock.txid = tx.GetHash();
        llmq::quorumInstantSendManager->ProcessInstantSendLock(-1, ::SerializeHash(islock), islock);
        BOOST_REQUIRE(llmq::quorumInstantSendManager->IsLocked(tx.GetHash()));
    }
};
} // namespace

BOOST_AUTO_TEST_SUITE(privatesend_inouts_tests)

BOOST_FIXTURE_TEST_CASE(collateral_input_lookup, InstantSendCollateralTestingSetup)
{
    // An input from a block needs no lock
    BOOST_CHECK(CPrivateSend::IsCollateralValid(Spend(coinbaseTxns[0], 0)));

    // An input from the mempool needs one
    const CTransaction unlocked = AddToMempool(Spend(coinbaseTxns[1], 0));
    BOOST_CHECK(!CPrivateSend::IsCollateralValid(Spend(unlocked, 0)));
    const CTransaction locked = AddToMempool(Spend(coinbaseTxns[2], 0));
    LockTransaction(locked);
    BOOST_CHECK(CPrivateSend::IsCollateralValid(Spend(locked, 0)));

    // Unknown outputs of transactions in a block and in the mempool
    for (const CTransaction& tx : {coinbaseTxns[0], unlocked, locked}) {
        BOOST_CHECK(!CPrivateSend::IsCollateralValid(Spend(tx, tx.vout.size())));
        BOOST_CHECK(!CPrivateSend::IsCollateralValid(Spend(tx, std::numeric_limits<uint32_t>::max())));
    }

    // Already spent, in a block and in the mempool
    BOOST_CHECK(!CPrivateSend::IsCollateralValid(Spend(coinbaseTxns[1], 0)));
    AddToMempool(Spend(locked, 0));
    BOOST_CHECK(!CPrivateSend::IsCollateralValid(Spend(locked, 0)));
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
        const CAmount value_out{value_in - CPrivateSend::GetCollateralAmount()};
        for (size_t i = 0; i < outputs; ++i) {
            tx.vout.emplace_back(i == 0 ? value_out - CAmount(outputs - 1) * COIN : COIN, p2pkh);
        }
        for (size_t i = 0; i < inputs; ++i) {
            BOOST_REQUIRE(SignSignature(keystore, coinbaseTxns[i], tx, i, SIGHASH_ALL));
        }
        return CTransaction(tx);
    };

    BOOST_CHECK(CPrivateSend::IsCollateralValid(make_collateral(1, 1)));
    BOOST_CHECK(!CPrivateSend::IsCollateralValid(make_collateral(2, 1)));
    BOOST_CHECK(!CPrivateSend::IsCollateralValid(make_collateral(1, 2)));
}

BOOST_AUTO_TEST_SUITE_END()
