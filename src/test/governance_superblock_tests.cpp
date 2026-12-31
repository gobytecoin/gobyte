// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <amount.h>
#include <chainparams.h>
#include <governance/governance-classes.h>
#include <governance/governance-object.h>
#include <key_io.h>
#include <primitives/transaction.h>
#include <script/script.h>
#include <script/standard.h>
#include <uint256.h>
#include <utilstrencodings.h>
#include <utiltime.h>

#include <test/test_gobyte.h>

#include <univalue.h>

#include <boost/test/unit_test.hpp>

#include <string>

struct SuperblockRegtestSetup : public BasicTestingSetup {
    SuperblockRegtestSetup() :
        BasicTestingSetup(CBaseChainParams::REGTEST) {}
};

BOOST_FIXTURE_TEST_SUITE(governance_superblock_tests, SuperblockRegtestSetup)

// Regression test for: CSuperblock::IsValid was matching expected payments
// against coinbase outputs using a forward scan that re-started at the
// previously matched index, which allowed two adjacent expected payments
// with identical scriptPubKey and amount to both match the same coinbase
// output. Each expected payment must consume a distinct output.
BOOST_AUTO_TEST_CASE(isvalid_duplicate_payments_require_distinct_outputs)
{
    const auto& consensus = Params().GetConsensus();
    const int nBlockHeight = consensus.nSuperblockStartBlock + consensus.nSuperblockCycle;
    BOOST_REQUIRE(CSuperblock::IsValidBlockHeight(nBlockHeight));

    const CTxDestination dest{CKeyID(uint160(std::vector<unsigned char>(20, 1)))};
    const CScript scriptPayee = GetScriptForDestination(dest);
    const CAmount nPayAmount = 1 * COIN;

    // Two identical expected payments (same script, same amount).
    UniValue data(UniValue::VOBJ);
    data.pushKV("type", GOVERNANCE_OBJECT_TRIGGER);
    data.pushKV("event_block_height", nBlockHeight);
    data.pushKV("payment_addresses", EncodeDestination(dest) + "|" + EncodeDestination(dest));
    data.pushKV("payment_amounts", "1|1");
    data.pushKV("proposal_hashes", uint256().ToString() + "|" + uint256().ToString());
    CSuperblock sb(CGovernanceObject(uint256(), 1, GetTime(), uint256(), HexStr(data.write())), uint256());
    BOOST_REQUIRE_EQUAL(sb.CountPayments(), 2);
    BOOST_REQUIRE_EQUAL(sb.GetPaymentsTotalAmount(), 2 * nPayAmount);

    const CScript scriptMinerOrMN = CScript() << OP_RETURN;
    const CAmount blockReward = 500 * COIN;

    CMutableTransaction txOneOutput;
    txOneOutput.vout.emplace_back(blockReward + nPayAmount, scriptMinerOrMN); // the miner keeps the second payment
    txOneOutput.vout.emplace_back(nPayAmount, scriptPayee);

    CMutableTransaction txTwoOutputs;
    txTwoOutputs.vout.emplace_back(blockReward, scriptMinerOrMN);
    txTwoOutputs.vout.emplace_back(nPayAmount, scriptPayee);
    txTwoOutputs.vout.emplace_back(nPayAmount, scriptPayee);

    // From DIP0020 on, the second expected payment must find an output of its own.
    BOOST_CHECK(!sb.IsValid(CTransaction(txOneOutput), nBlockHeight, blockReward, /*strict_multiplicity=*/true));
    BOOST_CHECK(sb.IsValid(CTransaction(txTwoOutputs), nBlockHeight, blockReward, /*strict_multiplicity=*/true));

    // Before, both blocks must stay valid, to avoid changing consensus for already-validated history.
    BOOST_CHECK(sb.IsValid(CTransaction(txOneOutput), nBlockHeight, blockReward, /*strict_multiplicity=*/false));
    BOOST_CHECK(sb.IsValid(CTransaction(txTwoOutputs), nBlockHeight, blockReward, /*strict_multiplicity=*/false));
}

BOOST_AUTO_TEST_SUITE_END()
