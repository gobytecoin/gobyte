// Copyright (c) 2018-2021 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <test/test_gobyte.h>

#include <base58.h>
#include <consensus/merkle.h>
#include <keystore.h>
#include <messagesigner.h>
#include <miner.h>
#include <netbase.h>
#include <policy/policy.h>
#include <pow.h>
#include <script/interpreter.h>
#include <script/sign.h>
#include <script/standard.h>
#include <spork.h>
#include <txmempool.h>
#include <validation.h>

#include <evo/deterministicmns.h>
#include <evo/providertx.h>
#include <evo/specialtx.h>

#include <llmq/quorums_utils.h>

#include <boost/test/unit_test.hpp>

typedef std::map<COutPoint, std::pair<int, CAmount>> SimpleUTXOMap;

static SimpleUTXOMap BuildSimpleUtxoMap(const std::vector<CTransaction>& txs)
{
    SimpleUTXOMap utxos;
    for (size_t i = 0; i < txs.size(); i++) {
        auto& tx = txs[i];
        for (size_t j = 0; j < tx.vout.size(); j++) {
            utxos.emplace(COutPoint(tx.GetHash(), j), std::make_pair((int)i + 1, tx.vout[j].nValue));
        }
    }
    return utxos;
}

static std::vector<COutPoint> SelectUTXOs(SimpleUTXOMap& utoxs, CAmount amount, CAmount& changeRet)
{
    changeRet = 0;

    std::vector<COutPoint> selectedUtxos;
    CAmount selectedAmount = 0;
    while (!utoxs.empty()) {
        bool found = false;
        for (auto it = utoxs.begin(); it != utoxs.end(); ++it) {
            if (chainActive.Height() - it->second.first < 101) {
                continue;
            }

            found = true;
            selectedAmount += it->second.second;
            selectedUtxos.emplace_back(it->first);
            utoxs.erase(it);
            break;
        }
        BOOST_ASSERT(found);
        if (selectedAmount >= amount) {
            changeRet = selectedAmount - amount;
            break;
        }
    }

    return selectedUtxos;
}

static void FundTransaction(CMutableTransaction& tx, SimpleUTXOMap& utoxs, const CScript& scriptPayout, CAmount amount, const CKey& coinbaseKey)
{
    CAmount change;
    auto inputs = SelectUTXOs(utoxs, amount, change);
    for (size_t i = 0; i < inputs.size(); i++) {
        tx.vin.emplace_back(CTxIn(inputs[i]));
    }
    tx.vout.emplace_back(CTxOut(amount, scriptPayout));
    if (change != 0) {
        tx.vout.emplace_back(CTxOut(change, scriptPayout));
    }
}

static void SignTransaction(CMutableTransaction& tx, const CKey& coinbaseKey)
{
    CBasicKeyStore tempKeystore;
    tempKeystore.AddKeyPubKey(coinbaseKey, coinbaseKey.GetPubKey());

    for (size_t i = 0; i < tx.vin.size(); i++) {
        CTransactionRef txFrom;
        uint256 hashBlock;
        BOOST_ASSERT(GetTransaction(tx.vin[i].prevout.hash, txFrom, Params().GetConsensus(), hashBlock));
        BOOST_ASSERT(SignSignature(tempKeystore, *txFrom, tx, i, SIGHASH_ALL));
    }
}

// GoByte's regtest blocks pay 15 GBX, except block 1, which pays 850000 GBX. Split that one, so that there
// are enough coins to register masternodes.
static CMutableTransaction CreateSplitTx(SimpleUTXOMap& utxos, const CTransaction& txFirstCoinbase, const CKey& coinbaseKey)
{
    const CAmount amount = 1000 * COIN;
    const CTxOut& out = txFirstCoinbase.vout[0];
    BOOST_ASSERT(out.nValue == 850000 * COIN);

    CMutableTransaction tx;
    tx.vin.emplace_back(CTxIn(COutPoint(txFirstCoinbase.GetHash(), 0)));
    for (CAmount left = out.nValue; left >= amount; left -= amount) {
        tx.vout.emplace_back(CTxOut(amount, out.scriptPubKey));
    }
    SignTransaction(tx, coinbaseKey);

    utxos.clear();
    for (size_t i = 0; i < tx.vout.size(); i++) {
        // not a coinbase, so it can be spent right away
        utxos.emplace(COutPoint(tx.GetHash(), i), std::make_pair(1, tx.vout[i].nValue));
    }
    return tx;
}

static CMutableTransaction CreateProRegTx(SimpleUTXOMap& utxos, int port, const CScript& scriptPayout, const CKey& coinbaseKey, CKey& ownerKeyRet, CBLSSecretKey& operatorKeyRet, uint16_t nOperatorReward = 0)
{
    ownerKeyRet.MakeNewKey(true);
    operatorKeyRet.MakeNewKey();

    CProRegTx proTx;
    proTx.collateralOutpoint.n = 0;
    proTx.addr = LookupNumeric("1.1.1.1", port);
    proTx.keyIDOwner = ownerKeyRet.GetPubKey().GetID();
    proTx.pubKeyOperator = operatorKeyRet.GetPublicKey();
    proTx.keyIDVoting = ownerKeyRet.GetPubKey().GetID();
    proTx.nOperatorReward = nOperatorReward;
    proTx.scriptPayout = scriptPayout;

    CMutableTransaction tx;
    tx.nVersion = 3;
    tx.nType = TRANSACTION_PROVIDER_REGISTER;
    FundTransaction(tx, utxos, scriptPayout, 1000 * COIN, coinbaseKey);
    proTx.inputsHash = CalcTxInputsHash(tx);
    SetTxPayload(tx, proTx);
    SignTransaction(tx, coinbaseKey);

    return tx;
}

static CMutableTransaction CreateProUpServTx(SimpleUTXOMap& utxos, const uint256& proTxHash, const CBLSSecretKey& operatorKey, int port, const CScript& scriptOperatorPayout, const CKey& coinbaseKey)
{
    CProUpServTx proTx;
    proTx.proTxHash = proTxHash;
    proTx.addr = LookupNumeric("1.1.1.1", port);
    proTx.scriptOperatorPayout = scriptOperatorPayout;

    CMutableTransaction tx;
    tx.nVersion = 3;
    tx.nType = TRANSACTION_PROVIDER_UPDATE_SERVICE;
    FundTransaction(tx, utxos, GetScriptForDestination(coinbaseKey.GetPubKey().GetID()), 1 * COIN, coinbaseKey);
    proTx.inputsHash = CalcTxInputsHash(tx);
    proTx.sig = operatorKey.Sign(::SerializeHash(proTx));
    SetTxPayload(tx, proTx);
    SignTransaction(tx, coinbaseKey);

    return tx;
}

static CMutableTransaction CreateProUpRegTx(SimpleUTXOMap& utxos, const uint256& proTxHash, const CKey& mnKey, const CBLSPublicKey& pubKeyOperator, const CKeyID& keyIDVoting, const CScript& scriptPayout, const CKey& coinbaseKey)
{
    CProUpRegTx proTx;
    proTx.proTxHash = proTxHash;
    proTx.pubKeyOperator = pubKeyOperator;
    proTx.keyIDVoting = keyIDVoting;
    proTx.scriptPayout = scriptPayout;

    CMutableTransaction tx;
    tx.nVersion = 3;
    tx.nType = TRANSACTION_PROVIDER_UPDATE_REGISTRAR;
    FundTransaction(tx, utxos, GetScriptForDestination(coinbaseKey.GetPubKey().GetID()), 1 * COIN, coinbaseKey);
    proTx.inputsHash = CalcTxInputsHash(tx);
    CHashSigner::SignHash(::SerializeHash(proTx), mnKey, proTx.vchSig);
    SetTxPayload(tx, proTx);
    SignTransaction(tx, coinbaseKey);

    return tx;
}

static CMutableTransaction CreateProUpRevTx(SimpleUTXOMap& utxos, const uint256& proTxHash, const CBLSSecretKey& operatorKey, const CKey& coinbaseKey)
{
    CProUpRevTx proTx;
    proTx.proTxHash = proTxHash;

    CMutableTransaction tx;
    tx.nVersion = 3;
    tx.nType = TRANSACTION_PROVIDER_UPDATE_REVOKE;
    FundTransaction(tx, utxos, GetScriptForDestination(coinbaseKey.GetPubKey().GetID()), 1 * COIN, coinbaseKey);
    proTx.inputsHash = CalcTxInputsHash(tx);
    proTx.sig = operatorKey.Sign(::SerializeHash(proTx));
    SetTxPayload(tx, proTx);
    SignTransaction(tx, coinbaseKey);

    return tx;
}

template <typename ProTx>
static CMutableTransaction MalleateProTxPayout(const CMutableTransaction& tx)
{
    ProTx proTx;
    GetTxPayload(tx, proTx);

    CKey key;
    key.MakeNewKey(false);
    proTx.scriptPayout = GetScriptForDestination(key.GetPubKey().GetID());

    CMutableTransaction tx2 = tx;
    SetTxPayload(tx2, proTx);

    return tx2;
}

static CScript GenerateRandomAddress()
{
    CKey key;
    key.MakeNewKey(false);
    return GetScriptForDestination(key.GetPubKey().GetID());
}

static CDeterministicMNCPtr FindPayoutDmn(const CBlock& block)
{
    auto dmnList = deterministicMNManager->GetListAtChainTip();

    for (const auto& txout : block.vtx[0]->vout) {
        CDeterministicMNCPtr found;
        dmnList.ForEachMN(true, [&](const CDeterministicMNCPtr& dmn) {
            if (found == nullptr && txout.scriptPubKey == dmn->pdmnState->scriptPayout) {
                found = dmn;
            }
        });
        if (found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

static bool CheckTransactionSignature(const CMutableTransaction& tx)
{
    for (unsigned int i = 0; i < tx.vin.size(); i++) {
        const auto& txin = tx.vin[i];
        CTransactionRef txFrom;
        uint256 hashBlock;
        BOOST_ASSERT(GetTransaction(txin.prevout.hash, txFrom, Params().GetConsensus(), hashBlock));

        CAmount amount = txFrom->vout[txin.prevout.n].nValue;
        if (!VerifyScript(txin.scriptSig, txFrom->vout[txin.prevout.n].scriptPubKey, STANDARD_SCRIPT_VERIFY_FLAGS, MutableTransactionSignatureChecker(&tx, i, amount))) {
            return false;
        }
    }
    return true;
}

BOOST_AUTO_TEST_SUITE(evo_dip3_activation_tests)

BOOST_FIXTURE_TEST_CASE(dip3_activation, TestChainDIP3BeforeActivationSetup)
{
    auto utxos = BuildSimpleUtxoMap(coinbaseTxns);
    CKey ownerKey;
    CBLSSecretKey operatorKey;
    CTxDestination payoutDest = DecodeDestination("nAN7kvf6nCo8B1DS74ZoXtowF6FunD3g7X");
    auto tx = CreateProRegTx(utxos, 1, GetScriptForDestination(payoutDest), coinbaseKey, ownerKey, operatorKey);
    std::vector<CMutableTransaction> txns = {tx};

    int nHeight = chainActive.Height();

    // We start one block before DIP3 activation, so mining a block with a DIP3 transaction should fail
    auto block = std::make_shared<CBlock>(CreateBlock(txns, coinbaseKey));
    ProcessNewBlock(Params(), block, true, nullptr);
    BOOST_ASSERT(chainActive.Height() == nHeight);
    BOOST_ASSERT(block->GetHash() != chainActive.Tip()->GetBlockHash());
    BOOST_ASSERT(!deterministicMNManager->GetListAtChainTip().HasMN(tx.GetHash()));

    // This block should activate DIP3
    CreateAndProcessBlock({}, coinbaseKey);
    BOOST_ASSERT(chainActive.Height() == nHeight + 1);

    // Mining a block with a DIP3 transaction should succeed now
    block = std::make_shared<CBlock>(CreateBlock(txns, coinbaseKey));
    ProcessNewBlock(Params(), block, true, nullptr);
    deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
    BOOST_ASSERT(chainActive.Height() == nHeight + 2);
    BOOST_ASSERT(block->GetHash() == chainActive.Tip()->GetBlockHash());
    BOOST_ASSERT(deterministicMNManager->GetListAtChainTip().HasMN(tx.GetHash()));
}

BOOST_FIXTURE_TEST_CASE(dip3_protx, TestChainDIP3Setup)
{
    CKey sporkKey;
    sporkKey.MakeNewKey(false);
    sporkManager.SetSporkAddress(EncodeDestination(sporkKey.GetPubKey().GetID()));
    sporkManager.SetPrivKey(EncodeSecret(sporkKey));

    auto utxos = BuildSimpleUtxoMap(coinbaseTxns);
    CreateAndProcessBlock({CreateSplitTx(utxos, coinbaseTxns[0], coinbaseKey)}, coinbaseKey);

    int nHeight = chainActive.Height();
    int port = 1;

    std::vector<uint256> dmnHashes;
    std::map<uint256, CKey> ownerKeys;
    std::map<uint256, CBLSSecretKey> operatorKeys;

    // register one MN per block
    for (size_t i = 0; i < 6; i++) {
        CKey ownerKey;
        CBLSSecretKey operatorKey;
        auto tx = CreateProRegTx(utxos, port++, GenerateRandomAddress(), coinbaseKey, ownerKey, operatorKey);
        dmnHashes.emplace_back(tx.GetHash());
        ownerKeys.emplace(tx.GetHash(), ownerKey);
        operatorKeys.emplace(tx.GetHash(), operatorKey);

        // also verify that payloads are not malleable after they have been signed
        // the form of ProRegTx we use here is one with a collateral included, so there is no signature inside the
        // payload itself. This means, we need to rely on script verification, which takes the hash of the extra payload
        // into account
        auto tx2 = MalleateProTxPayout<CProRegTx>(tx);
        CValidationState dummyState;
        // Technically, the payload is still valid...
        BOOST_ASSERT(CheckProRegTx(tx, chainActive.Tip(), dummyState, *pcoinsTip.get()));
        BOOST_ASSERT(CheckProRegTx(tx2, chainActive.Tip(), dummyState, *pcoinsTip.get()));
        // But the signature should not verify anymore
        BOOST_ASSERT(CheckTransactionSignature(tx));
        BOOST_ASSERT(!CheckTransactionSignature(tx2));

        CreateAndProcessBlock({tx}, coinbaseKey);
        deterministicMNManager->UpdatedBlockTip(chainActive.Tip());

        BOOST_ASSERT(chainActive.Height() == nHeight + 1);
        BOOST_ASSERT(deterministicMNManager->GetListAtChainTip().HasMN(tx.GetHash()));

        nHeight++;
    }

    int DIP0003EnforcementHeightBackup = Params().GetConsensus().DIP0003EnforcementHeight;
    const_cast<Consensus::Params&>(Params().GetConsensus()).DIP0003EnforcementHeight = chainActive.Height() + 1;
    CreateAndProcessBlock({}, coinbaseKey);
    deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
    nHeight++;

    // check MN reward payments
    for (size_t i = 0; i < 20; i++) {
        auto dmnExpectedPayee = deterministicMNManager->GetListAtChainTip().GetMNPayee();

        CBlock block = CreateAndProcessBlock({}, coinbaseKey);
        deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
        BOOST_ASSERT(!block.vtx.empty());

        auto dmnPayout = FindPayoutDmn(block);
        BOOST_ASSERT(dmnPayout != nullptr);
        BOOST_CHECK_EQUAL(dmnPayout->proTxHash.ToString(), dmnExpectedPayee->proTxHash.ToString());

        nHeight++;
    }

    // register multiple MNs per block
    for (size_t i = 0; i < 3; i++) {
        std::vector<CMutableTransaction> txns;
        for (size_t j = 0; j < 3; j++) {
            CKey ownerKey;
            CBLSSecretKey operatorKey;
            auto tx = CreateProRegTx(utxos, port++, GenerateRandomAddress(), coinbaseKey, ownerKey, operatorKey);
            dmnHashes.emplace_back(tx.GetHash());
            ownerKeys.emplace(tx.GetHash(), ownerKey);
            operatorKeys.emplace(tx.GetHash(), operatorKey);
            txns.emplace_back(tx);
        }
        CreateAndProcessBlock(txns, coinbaseKey);
        deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
        BOOST_ASSERT(chainActive.Height() == nHeight + 1);

        for (size_t j = 0; j < 3; j++) {
            BOOST_ASSERT(deterministicMNManager->GetListAtChainTip().HasMN(txns[j].GetHash()));
        }

        nHeight++;
    }

    // test ProUpServTx
    auto tx = CreateProUpServTx(utxos, dmnHashes[0], operatorKeys[dmnHashes[0]], 1000, CScript(), coinbaseKey);
    CreateAndProcessBlock({tx}, coinbaseKey);
    deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
    BOOST_ASSERT(chainActive.Height() == nHeight + 1);
    nHeight++;

    auto dmn = deterministicMNManager->GetListAtChainTip().GetMN(dmnHashes[0]);
    BOOST_ASSERT(dmn != nullptr && dmn->pdmnState->addr.GetPort() == 1000);

    // test ProUpRevTx
    tx = CreateProUpRevTx(utxos, dmnHashes[0], operatorKeys[dmnHashes[0]], coinbaseKey);
    CreateAndProcessBlock({tx}, coinbaseKey);
    deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
    BOOST_ASSERT(chainActive.Height() == nHeight + 1);
    nHeight++;

    dmn = deterministicMNManager->GetListAtChainTip().GetMN(dmnHashes[0]);
    BOOST_ASSERT(dmn != nullptr && dmn->pdmnState->GetBannedHeight() == nHeight);

    // test that the revoked MN does not get paid anymore
    for (size_t i = 0; i < 20; i++) {
        auto dmnExpectedPayee = deterministicMNManager->GetListAtChainTip().GetMNPayee();
        BOOST_ASSERT(dmnExpectedPayee->proTxHash != dmnHashes[0]);

        CBlock block = CreateAndProcessBlock({}, coinbaseKey);
        deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
        BOOST_ASSERT(!block.vtx.empty());

        auto dmnPayout = FindPayoutDmn(block);
        BOOST_ASSERT(dmnPayout != nullptr);
        BOOST_CHECK_EQUAL(dmnPayout->proTxHash.ToString(), dmnExpectedPayee->proTxHash.ToString());

        nHeight++;
    }

    // test reviving the MN
    CBLSSecretKey newOperatorKey;
    newOperatorKey.MakeNewKey();
    dmn = deterministicMNManager->GetListAtChainTip().GetMN(dmnHashes[0]);
    tx = CreateProUpRegTx(utxos, dmnHashes[0], ownerKeys[dmnHashes[0]], newOperatorKey.GetPublicKey(), ownerKeys[dmnHashes[0]].GetPubKey().GetID(), dmn->pdmnState->scriptPayout, coinbaseKey);
    // check malleability protection again, but this time by also relying on the signature inside the ProUpRegTx
    auto tx2 = MalleateProTxPayout<CProUpRegTx>(tx);
    CValidationState dummyState;
    BOOST_ASSERT(CheckProUpRegTx(tx, chainActive.Tip(), dummyState, *pcoinsTip.get()));
    BOOST_ASSERT(!CheckProUpRegTx(tx2, chainActive.Tip(), dummyState, *pcoinsTip.get()));
    BOOST_ASSERT(CheckTransactionSignature(tx));
    BOOST_ASSERT(!CheckTransactionSignature(tx2));
    // now process the block
    CreateAndProcessBlock({tx}, coinbaseKey);
    deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
    BOOST_ASSERT(chainActive.Height() == nHeight + 1);
    nHeight++;

    tx = CreateProUpServTx(utxos, dmnHashes[0], newOperatorKey, 100, CScript(), coinbaseKey);
    CreateAndProcessBlock({tx}, coinbaseKey);
    deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
    BOOST_ASSERT(chainActive.Height() == nHeight + 1);
    nHeight++;

    dmn = deterministicMNManager->GetListAtChainTip().GetMN(dmnHashes[0]);
    BOOST_ASSERT(dmn != nullptr && dmn->pdmnState->addr.GetPort() == 100);
    BOOST_ASSERT(dmn != nullptr && !dmn->pdmnState->IsBanned());

    // test that the revived MN gets payments again
    bool foundRevived = false;
    for (size_t i = 0; i < 20; i++) {
        auto dmnExpectedPayee = deterministicMNManager->GetListAtChainTip().GetMNPayee();
        if (dmnExpectedPayee->proTxHash == dmnHashes[0]) {
            foundRevived = true;
        }

        CBlock block = CreateAndProcessBlock({}, coinbaseKey);
        deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
        BOOST_ASSERT(!block.vtx.empty());

        auto dmnPayout = FindPayoutDmn(block);
        BOOST_ASSERT(dmnPayout != nullptr);
        BOOST_CHECK_EQUAL(dmnPayout->proTxHash.ToString(), dmnExpectedPayee->proTxHash.ToString());

        nHeight++;
    }
    BOOST_ASSERT(foundRevived);

    const_cast<Consensus::Params&>(Params().GetConsensus()).DIP0003EnforcementHeight = DIP0003EnforcementHeightBackup;
}

BOOST_FIXTURE_TEST_CASE(dip3_test_mempool_reorg, TestChainDIP3Setup)
{
    int nHeight = chainActive.Height();
    auto utxos = BuildSimpleUtxoMap(coinbaseTxns);

    CKey ownerKey;
    CKey payoutKey;
    CKey collateralKey;
    CBLSSecretKey operatorKey;

    ownerKey.MakeNewKey(true);
    payoutKey.MakeNewKey(true);
    collateralKey.MakeNewKey(true);
    operatorKey.MakeNewKey();

    auto scriptPayout = GetScriptForDestination(payoutKey.GetPubKey().GetID());
    auto scriptCollateral = GetScriptForDestination(collateralKey.GetPubKey().GetID());

    // Create a MN with an external collateral
    CMutableTransaction tx_collateral;
    FundTransaction(tx_collateral, utxos, scriptCollateral, 1000 * COIN, coinbaseKey);
    SignTransaction(tx_collateral, coinbaseKey);

    auto block = std::make_shared<CBlock>(CreateBlock({tx_collateral}, coinbaseKey));
    BOOST_ASSERT(ProcessNewBlock(Params(), block, true, nullptr));
    deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
    BOOST_ASSERT(chainActive.Height() == nHeight + 1);
    BOOST_ASSERT(block->GetHash() == chainActive.Tip()->GetBlockHash());

    CProRegTx payload;
    payload.addr = LookupNumeric("1.1.1.1", 1);
    payload.keyIDOwner = ownerKey.GetPubKey().GetID();
    payload.pubKeyOperator = operatorKey.GetPublicKey();
    payload.keyIDVoting = ownerKey.GetPubKey().GetID();
    payload.scriptPayout = scriptPayout;

    for (size_t i = 0; i < tx_collateral.vout.size(); ++i) {
        if (tx_collateral.vout[i].nValue == 1000 * COIN) {
            payload.collateralOutpoint = COutPoint(tx_collateral.GetHash(), i);
            break;
        }
    }

    CMutableTransaction tx_reg;
    tx_reg.nVersion = 3;
    tx_reg.nType = TRANSACTION_PROVIDER_REGISTER;
    FundTransaction(tx_reg, utxos, scriptPayout, 1000 * COIN, coinbaseKey);
    payload.inputsHash = CalcTxInputsHash(tx_reg);
    CMessageSigner::SignMessage(payload.MakeSignString(), payload.vchSig, collateralKey);
    SetTxPayload(tx_reg, payload);
    SignTransaction(tx_reg, coinbaseKey);

    CTxMemPool testPool;
    TestMemPoolEntryHelper entry;
    LOCK(testPool.cs);

    // Create ProUpServ and test block reorg which double-spend ProRegTx
    auto tx_up_serv = CreateProUpServTx(utxos, tx_reg.GetHash(), operatorKey, 2, CScript(), coinbaseKey);
    testPool.addUnchecked(tx_up_serv.GetHash(), entry.FromTx(tx_up_serv));
    // A disconnected block would insert ProRegTx back into mempool
    testPool.addUnchecked(tx_reg.GetHash(), entry.FromTx(tx_reg));
    BOOST_CHECK_EQUAL(testPool.size(), 2U);

    // Create a tx that will double-spend ProRegTx
    CMutableTransaction tx_reg_ds;
    tx_reg_ds.vin = tx_reg.vin;
    tx_reg_ds.vout.emplace_back(0, CScript() << OP_RETURN);
    SignTransaction(tx_reg_ds, coinbaseKey);

    // Check mempool as if a new block with tx_reg_ds was connected instead of the old one with tx_reg
    std::vector<CTransactionRef> block_reorg;
    block_reorg.emplace_back(std::make_shared<CTransaction>(tx_reg_ds));
    testPool.removeForBlock(block_reorg, nHeight + 2, chainActive.Tip());
    BOOST_CHECK_EQUAL(testPool.size(), 0U);
}

// After a reorganization, a registration and the transaction with its collateral can both be in the mempool. A conflict of the
// registration is not a conflict of the collateral.
BOOST_FIXTURE_TEST_CASE(dip3_test_mempool_reorg_collateral, TestChainDIP3Setup)
{
    auto utxos = BuildSimpleUtxoMap(coinbaseTxns);
    const CScript script = GenerateRandomAddress();

    CMutableTransaction tx_collateral;
    FundTransaction(tx_collateral, utxos, script, 1000 * COIN, coinbaseKey);
    tx_collateral.vout.emplace_back(1 * COIN, script);

    // The registration also spends the change of the collateral transaction
    CMutableTransaction tx_reg;
    tx_reg.nVersion = 3;
    tx_reg.nType = TRANSACTION_PROVIDER_REGISTER;
    FundTransaction(tx_reg, utxos, script, 1 * COIN, coinbaseKey);
    tx_reg.vin.emplace_back(COutPoint(tx_collateral.GetHash(), tx_collateral.vout.size() - 1));

    CKey ownerKey;
    CBLSSecretKey operatorKey;
    ownerKey.MakeNewKey(true);
    operatorKey.MakeNewKey();
    CProRegTx payload;
    payload.addr = LookupNumeric("1.1.1.1", 1);
    payload.keyIDOwner = ownerKey.GetPubKey().GetID();
    payload.pubKeyOperator = operatorKey.GetPublicKey();
    payload.keyIDVoting = ownerKey.GetPubKey().GetID();
    payload.scriptPayout = script;
    payload.collateralOutpoint = COutPoint(tx_collateral.GetHash(), 0);
    payload.inputsHash = CalcTxInputsHash(tx_reg);
    SetTxPayload(tx_reg, payload);

    // Spends only the other input of the registration
    CMutableTransaction tx_reg_ds;
    tx_reg_ds.vin.emplace_back(tx_reg.vin[0]);
    tx_reg_ds.vout.emplace_back(0, CScript() << OP_RETURN);

    CTxMemPool testPool;
    TestMemPoolEntryHelper entry;
    LOCK(testPool.cs);
    testPool.addUnchecked(tx_collateral.GetHash(), entry.FromTx(tx_collateral));
    testPool.addUnchecked(tx_reg.GetHash(), entry.FromTx(tx_reg));
    BOOST_CHECK_EQUAL(testPool.size(), 2U);

    testPool.removeForBlock({MakeTransactionRef(CMutableTransaction()), MakeTransactionRef(tx_reg_ds)}, chainActive.Height() + 1, chainActive.Tip());
    BOOST_CHECK_EQUAL(testPool.size(), 1U);
    BOOST_CHECK(testPool.exists(tx_collateral.GetHash()));

    // Nothing is left of the registration after the mempool was cleared
    testPool.addUnchecked(tx_reg.GetHash(), entry.FromTx(tx_reg));
    BOOST_CHECK(testPool.existsProviderTxConflict(tx_reg));
    testPool.clear();
    BOOST_CHECK(!testPool.existsProviderTxConflict(tx_reg));
}

// A ProRegTx is invalid after its collateral was spent. It must leave the mempool, and must not stop the creation of blocks if it
// is still there for any reason.
BOOST_FIXTURE_TEST_CASE(dip3_test_mempool_spent_collateral, TestChainDIP3Setup)
{
    auto utxos = BuildSimpleUtxoMap(coinbaseTxns);
    const CScript scriptCollateral = GetScriptForDestination(coinbaseKey.GetPubKey().GetID());

    CMutableTransaction tx_collateral;
    FundTransaction(tx_collateral, utxos, scriptCollateral, 1000 * COIN, coinbaseKey);
    SignTransaction(tx_collateral, coinbaseKey);
    CreateAndProcessBlock({tx_collateral}, coinbaseKey);
    deterministicMNManager->UpdatedBlockTip(chainActive.Tip());

    CKey ownerKey;
    CBLSSecretKey operatorKey;
    ownerKey.MakeNewKey(true);
    operatorKey.MakeNewKey();
    CProRegTx payload;
    payload.addr = LookupNumeric("1.1.1.1", 1);
    payload.keyIDOwner = ownerKey.GetPubKey().GetID();
    payload.pubKeyOperator = operatorKey.GetPublicKey();
    payload.keyIDVoting = ownerKey.GetPubKey().GetID();
    payload.scriptPayout = GenerateRandomAddress();
    payload.collateralOutpoint = COutPoint(tx_collateral.GetHash(), 0);
    const CAmount fee = 10000;
    CMutableTransaction tx_reg;
    tx_reg.nVersion = 3;
    tx_reg.nType = TRANSACTION_PROVIDER_REGISTER;
    FundTransaction(tx_reg, utxos, GenerateRandomAddress(), 1000 * COIN, coinbaseKey);
    tx_reg.vout[0].nValue -= fee;
    payload.inputsHash = CalcTxInputsHash(tx_reg);
    CMessageSigner::SignMessage(payload.MakeSignString(), payload.vchSig, coinbaseKey);
    SetTxPayload(tx_reg, payload);
    SignTransaction(tx_reg, coinbaseKey);

    CMutableTransaction tx_spend;
    tx_spend.vin.emplace_back(payload.collateralOutpoint);
    tx_spend.vout.emplace_back(1000 * COIN, GenerateRandomAddress());
    SignTransaction(tx_spend, coinbaseKey);
    auto block = std::make_shared<CBlock>(CreateBlock({tx_spend}, coinbaseKey));

    TestMemPoolEntryHelper entry;
    auto add_registration = [&]() {
        LOCK2(cs_main, mempool.cs);
        mempool.addUnchecked(tx_reg.GetHash(), entry.Fee(fee).FromTx(tx_reg));
    };
    auto template_has_registration = [&]() {
        auto pblocktemplate = BlockAssembler(Params()).CreateNewBlock(GenerateRandomAddress());
        for (const auto& tx : pblocktemplate->block.vtx) {
            if (tx->GetHash() == tx_reg.GetHash()) return true;
        }
        return false;
    };

    add_registration();
    BOOST_CHECK(template_has_registration());

    const int nHeight = chainActive.Height();
    ProcessNewBlock(Params(), block, true, nullptr);
    deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
    BOOST_REQUIRE_EQUAL(chainActive.Height(), nHeight + 1);
    BOOST_CHECK(!mempool.exists(tx_reg.GetHash()));

    // Even if it's there, it's only left out
    add_registration();
    BOOST_CHECK(!template_has_registration());

    // Somebody spends a collateral that the ProRegTx has created itself. Both are valid.
    CKey ownerKey2;
    CBLSSecretKey operatorKey2;
    auto tx_reg2 = CreateProRegTx(utxos, 2, GenerateRandomAddress(), coinbaseKey, ownerKey2, operatorKey2);
    CProRegTx payload2;
    BOOST_REQUIRE(GetTxPayload(tx_reg2, payload2));
    CMutableTransaction tx_spend2;
    tx_spend2.vin.emplace_back(COutPoint(tx_reg2.GetHash(), payload2.collateralOutpoint.n));
    CTxMemPool testPool;
    LOCK(testPool.cs);
    testPool.addUnchecked(tx_reg2.GetHash(), entry.FromTx(tx_reg2));
    testPool.removeProTxConflicts(tx_spend2, deterministicMNManager->GetListAtChainTip());
    BOOST_CHECK(testPool.exists(tx_reg2.GetHash()));
}

// A new operator key or a revocation makes all pending updates of the masternode invalid. If one of them spends an output of
// another one, removing the first one removes both.
BOOST_FIXTURE_TEST_CASE(dip3_test_mempool_key_changed_conflict_chain, TestChainDIP3Setup)
{
    auto utxos = BuildSimpleUtxoMap(coinbaseTxns);
    const CScript scriptPayout = GetScriptForDestination(coinbaseKey.GetPubKey().GetID());

    // Only the hash matters, so the registration doesn't have to be mined
    CKey ownerKey;
    CBLSSecretKey operatorKey;
    const uint256 proTxHash = CreateProRegTx(utxos, 1, scriptPayout, coinbaseKey, ownerKey, operatorKey).GetHash();

    auto tx_parent = CreateProUpServTx(utxos, proTxHash, operatorKey, 2, CScript(), coinbaseKey);

    CMutableTransaction tx_child;
    tx_child.nVersion = 3;
    tx_child.nType = TRANSACTION_PROVIDER_UPDATE_SERVICE;
    tx_child.vin.emplace_back(COutPoint(tx_parent.GetHash(), 0));
    tx_child.vout.emplace_back(0, scriptPayout);

    CProUpServTx payload;
    payload.proTxHash = proTxHash;
    payload.addr = LookupNumeric("1.1.1.1", 3);
    payload.inputsHash = CalcTxInputsHash(tx_child);
    payload.sig = operatorKey.Sign(::SerializeHash(payload));
    SetTxPayload(tx_child, payload);

    // The conflicts are removed in the order of their hashes. The parent has to be the first one.
    CBasicKeyStore keystore;
    keystore.AddKeyPubKey(coinbaseKey, coinbaseKey.GetPubKey());
    bool parent_first{false};
    for (CAmount fee = 1000; fee < 101000 && !parent_first; ++fee) {
        tx_child.vout[0].nValue = tx_parent.vout[0].nValue - fee;
        BOOST_REQUIRE(SignSignature(keystore, tx_parent, tx_child, 0, SIGHASH_ALL));
        parent_first = tx_parent.GetHash() < tx_child.GetHash();
    }
    BOOST_REQUIRE(parent_first);

    auto tx_revoke = CreateProUpRevTx(utxos, proTxHash, operatorKey, coinbaseKey);

    TestMemPoolEntryHelper entry;
    LOCK2(cs_main, mempool.cs);
    mempool.addUnchecked(tx_parent.GetHash(), entry.FromTx(tx_parent));
    mempool.addUnchecked(tx_child.GetHash(), entry.FromTx(tx_child));
    BOOST_CHECK_EQUAL(mempool.size(), 2U);

    mempool.removeForBlock({MakeTransactionRef(CMutableTransaction()), MakeTransactionRef(tx_revoke)}, chainActive.Height() + 1, chainActive.Tip());
    BOOST_CHECK_EQUAL(mempool.size(), 0U);
}

BOOST_FIXTURE_TEST_CASE(dip3_test_mempool_dual_proregtx, TestChainDIP3Setup)
{
    int nHeight = chainActive.Height();
    auto utxos = BuildSimpleUtxoMap(coinbaseTxns);

    // Create a MN
    CKey ownerKey1;
    CBLSSecretKey operatorKey1;
    auto tx_reg1 = CreateProRegTx(utxos, 1, GenerateRandomAddress(), coinbaseKey, ownerKey1, operatorKey1);

    // Create a MN with an external collateral that references tx_reg1
    CKey ownerKey;
    CKey payoutKey;
    CKey collateralKey;
    CBLSSecretKey operatorKey;

    ownerKey.MakeNewKey(true);
    payoutKey.MakeNewKey(true);
    collateralKey.MakeNewKey(true);
    operatorKey.MakeNewKey();

    auto scriptPayout = GetScriptForDestination(payoutKey.GetPubKey().GetID());
    auto scriptCollateral = GetScriptForDestination(collateralKey.GetPubKey().GetID());

    CProRegTx payload;
    payload.addr = LookupNumeric("1.1.1.1", 2);
    payload.keyIDOwner = ownerKey.GetPubKey().GetID();
    payload.pubKeyOperator = operatorKey.GetPublicKey();
    payload.keyIDVoting = ownerKey.GetPubKey().GetID();
    payload.scriptPayout = scriptPayout;

    for (size_t i = 0; i < tx_reg1.vout.size(); ++i) {
        if (tx_reg1.vout[i].nValue == 1000 * COIN) {
            payload.collateralOutpoint = COutPoint(tx_reg1.GetHash(), i);
            break;
        }
    }

    CMutableTransaction tx_reg2;
    tx_reg2.nVersion = 3;
    tx_reg2.nType = TRANSACTION_PROVIDER_REGISTER;
    FundTransaction(tx_reg2, utxos, scriptPayout, 1000 * COIN, coinbaseKey);
    payload.inputsHash = CalcTxInputsHash(tx_reg2);
    CMessageSigner::SignMessage(payload.MakeSignString(), payload.vchSig, collateralKey);
    SetTxPayload(tx_reg2, payload);
    SignTransaction(tx_reg2, coinbaseKey);

    CTxMemPool testPool;
    TestMemPoolEntryHelper entry;
    LOCK(testPool.cs);

    testPool.addUnchecked(tx_reg1.GetHash(), entry.FromTx(tx_reg1));
    BOOST_CHECK_EQUAL(testPool.size(), 1U);
    BOOST_CHECK(testPool.existsProviderTxConflict(tx_reg2));
}

// A ProRegTx with the collateral of an existing masternode replaces it. Updates of the old masternode can't be in the same
// block after it, so the mempool must not have both. Otherwise no block can be created.
BOOST_FIXTURE_TEST_CASE(dip3_test_mempool_replaced_masternode, TestChainDIP3Setup)
{
    auto utxos = BuildSimpleUtxoMap(coinbaseTxns);

    CKey collateralKey;
    collateralKey.MakeNewKey(true);
    auto scriptCollateral = GetScriptForDestination(collateralKey.GetPubKey().GetID());

    auto mine = [&](const CMutableTransaction& tx) {
        const int nHeight = chainActive.Height();
        CreateAndProcessBlock({tx}, coinbaseKey);
        deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
        BOOST_REQUIRE_EQUAL(chainActive.Height(), nHeight + 1);
    };

    CMutableTransaction tx_collateral;
    FundTransaction(tx_collateral, utxos, scriptCollateral, 1000 * COIN, coinbaseKey);
    SignTransaction(tx_collateral, coinbaseKey);
    mine(tx_collateral);
    COutPoint collateral;
    for (size_t i = 0; i < tx_collateral.vout.size(); ++i) {
        if (tx_collateral.vout[i].nValue == 1000 * COIN) {
            collateral = COutPoint(tx_collateral.GetHash(), i);
            break;
        }
    }

    auto register_mn = [&](int port, CKey& ownerKey, CBLSSecretKey& operatorKey) {
        ownerKey.MakeNewKey(true);
        operatorKey.MakeNewKey();
        CProRegTx payload;
        payload.addr = LookupNumeric("1.1.1.1", port);
        payload.keyIDOwner = ownerKey.GetPubKey().GetID();
        payload.pubKeyOperator = operatorKey.GetPublicKey();
        payload.keyIDVoting = ownerKey.GetPubKey().GetID();
        payload.scriptPayout = GenerateRandomAddress();
        payload.collateralOutpoint = collateral;
        CMutableTransaction tx;
        tx.nVersion = 3;
        tx.nType = TRANSACTION_PROVIDER_REGISTER;
        FundTransaction(tx, utxos, GenerateRandomAddress(), 1 * COIN, coinbaseKey);
        payload.inputsHash = CalcTxInputsHash(tx);
        CMessageSigner::SignMessage(payload.MakeSignString(), payload.vchSig, collateralKey);
        SetTxPayload(tx, payload);
        SignTransaction(tx, coinbaseKey);
        return tx;
    };

    CKey ownerKey, ownerKey2;
    CBLSSecretKey operatorKey, operatorKey2, newOperatorKey;
    newOperatorKey.MakeNewKey();
    auto tx_reg = register_mn(1, ownerKey, operatorKey);
    mine(tx_reg);
    const uint256 proTxHash = tx_reg.GetHash();
    BOOST_REQUIRE(deterministicMNManager->GetListAtChainTip().HasMN(proTxHash));

    auto tx_replace = register_mn(3, ownerKey2, operatorKey2);
    CMutableTransaction tx_spend;
    tx_spend.vin.emplace_back(collateral);
    const std::vector<CMutableTransaction> updates{
        CreateProUpServTx(utxos, proTxHash, operatorKey, 2, CScript(), coinbaseKey),
        CreateProUpRegTx(utxos, proTxHash, ownerKey, newOperatorKey.GetPublicKey(), ownerKey.GetPubKey().GetID(), GenerateRandomAddress(), coinbaseKey),
        CreateProUpRevTx(utxos, proTxHash, operatorKey, coinbaseKey)};

    for (const auto& tx_update : updates) {
        // This is why they are a conflict
        {
            LOCK2(cs_main, deterministicMNManager->cs);
            CBlock block;
            block.vtx.emplace_back(MakeTransactionRef(CMutableTransaction()));
            block.vtx.emplace_back(MakeTransactionRef(tx_replace));
            block.vtx.emplace_back(MakeTransactionRef(tx_update));
            CValidationState state;
            CDeterministicMNList list;
            BOOST_CHECK(!deterministicMNManager->BuildNewListFromBlock(block, chainActive.Tip(), state, *pcoinsTip.get(), list, false));
            BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-protx-hash");
        }

        CTxMemPool testPool;
        TestMemPoolEntryHelper entry;
        LOCK(testPool.cs);
        BOOST_CHECK(!testPool.existsProviderTxConflict(tx_replace));
        BOOST_CHECK(!testPool.existsProviderTxConflict(tx_update));

        testPool.addUnchecked(tx_replace.GetHash(), entry.FromTx(tx_replace));
        BOOST_CHECK(testPool.existsProviderTxConflict(tx_update));
        testPool.removeRecursive(tx_replace);
        BOOST_CHECK_EQUAL(testPool.size(), 0U);

        testPool.addUnchecked(tx_update.GetHash(), entry.FromTx(tx_update));
        BOOST_CHECK(testPool.existsProviderTxConflict(tx_replace));

        // If a reorganization mines a registration on the block before this one, the collateral has no masternode yet, although
        // the list at the tip has one. Nothing is replaced.
        for (const auto& tx : {tx_reg, tx_replace, tx_spend}) {
            testPool.removeForBlock({MakeTransactionRef(CMutableTransaction()), MakeTransactionRef(tx)}, chainActive.Height(), chainActive.Tip()->pprev);
            BOOST_CHECK_EQUAL(testPool.size(), 1U);
        }

        // Without its collateral, the masternode is gone
        testPool.removeForBlock({MakeTransactionRef(CMutableTransaction()), MakeTransactionRef(tx_spend)}, chainActive.Height() + 1, chainActive.Tip());
        BOOST_CHECK_EQUAL(testPool.size(), 0U);
        testPool.addUnchecked(tx_update.GetHash(), entry.FromTx(tx_update));

        // If somebody else mines the replacement, the update has to go
        testPool.removeForBlock({MakeTransactionRef(CMutableTransaction()), MakeTransactionRef(tx_replace)}, chainActive.Height() + 1, chainActive.Tip());
        BOOST_CHECK_EQUAL(testPool.size(), 0U);
    }

    // A reorganization removes the blocks with an update and with a replacement of the masternode. The masternode still exists on
    // the new branch, so both are valid again, but only one of them can come back. At this time, the masternode manager still has
    // the list of the old branch.
    for (const auto& tx_update : updates) {
        mine(tx_update);
        CBlockIndex* pindex_update = chainActive.Tip();
        mine(tx_replace);
        BOOST_REQUIRE(!deterministicMNManager->GetListAtChainTip().HasMN(proTxHash));
        BOOST_REQUIRE(deterministicMNManager->GetListAtChainTip().HasMN(tx_replace.GetHash()));
        CValidationState state;
        {
            LOCK(cs_main);
            BOOST_REQUIRE(InvalidateBlock(state, Params(), pindex_update));
            BOOST_REQUIRE(deterministicMNManager->GetListForBlock(chainActive.Tip()).HasMN(proTxHash));
        }
        BOOST_CHECK(mempool.exists(tx_update.GetHash()));
        BOOST_CHECK(!mempool.exists(tx_replace.GetHash()));
        mempool.clear();
        deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
    }
}

// A reorg can remove a masternode. Its updates are invalid then and must leave the mempool. Updates of other masternodes stay.
BOOST_FIXTURE_TEST_CASE(dip3_test_mempool_reorg_updates, TestChainDIP3Setup)
{
    auto utxos = BuildSimpleUtxoMap(coinbaseTxns);
    CKey ownerKey;
    CBLSSecretKey operatorKey, operatorKeyStays;
    const auto tx_reg_stays = CreateProRegTx(utxos, 1, GenerateRandomAddress(), coinbaseKey, ownerKey, operatorKeyStays);
    CreateAndProcessBlock({tx_reg_stays}, coinbaseKey);
    deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
    const int nHeight = chainActive.Height();

    const auto tx_reg = CreateProRegTx(utxos, 2, GenerateRandomAddress(), coinbaseKey, ownerKey, operatorKey);
    CreateAndProcessBlock({tx_reg}, coinbaseKey);
    deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
    BOOST_REQUIRE_EQUAL(chainActive.Height(), nHeight + 1);
    BOOST_REQUIRE(deterministicMNManager->GetListAtChainTip().HasMN(tx_reg_stays.GetHash()));
    BOOST_REQUIRE(deterministicMNManager->GetListAtChainTip().HasMN(tx_reg.GetHash()));

    const auto tx_update_stays = CreateProUpServTx(utxos, tx_reg_stays.GetHash(), operatorKeyStays, 3, CScript(), coinbaseKey);
    const auto tx_update = CreateProUpServTx(utxos, tx_reg.GetHash(), operatorKey, 4, CScript(), coinbaseKey);
    TestMemPoolEntryHelper entry;
    entry.Time(GetTime()); // otherwise they expire when the reorg limits the size of the mempool
    {
        LOCK2(cs_main, mempool.cs);
        mempool.addUnchecked(tx_update_stays.GetHash(), entry.FromTx(tx_update_stays));
        mempool.addUnchecked(tx_update.GetHash(), entry.FromTx(tx_update));
    }

    CValidationState state;
    {
        LOCK(cs_main);
        BOOST_REQUIRE(InvalidateBlock(state, Params(), chainActive.Tip()));
    }
    BOOST_REQUIRE_EQUAL(chainActive.Height(), nHeight);
    BOOST_CHECK(!mempool.exists(tx_update.GetHash()));
    BOOST_CHECK(mempool.exists(tx_update_stays.GetHash()));
}

struct MasternodeResetSetup : public TestChainDIP3Setup {
    struct Masternode {
        uint256 proTxHash;
        CBLSSecretKey operatorKey;
        int port;
    };

    SimpleUTXOMap utxos;
    int nextPort{1};

    MasternodeResetSetup() : utxos(BuildSimpleUtxoMap(coinbaseTxns))
    {
        Mine({CreateSplitTx(utxos, coinbaseTxns[0], coinbaseKey)});
    }

    void Mine(const std::vector<CMutableTransaction>& txns)
    {
        const int nHeight = chainActive.Height();
        // A new address for every block, so that a block never equals one that was invalidated before
        CreateAndProcessBlock(txns, GenerateRandomAddress());
        deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
        BOOST_REQUIRE_EQUAL(chainActive.Height(), nHeight + 1);
    }

    void MineUntil(int nHeight)
    {
        while (chainActive.Height() < nHeight) {
            Mine({});
        }
        BOOST_REQUIRE_EQUAL(chainActive.Height(), nHeight);
    }

    void DisconnectUntil(int nHeight)
    {
        CValidationState state;
        {
            LOCK(cs_main);
            BOOST_REQUIRE(InvalidateBlock(state, Params(), chainActive[nHeight + 1]));
        }
        deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
        BOOST_REQUIRE_EQUAL(chainActive.Height(), nHeight);
    }

    Masternode Register()
    {
        CKey ownerKey;
        Masternode mn;
        mn.port = nextPort++;
        auto tx = CreateProRegTx(utxos, mn.port, GenerateRandomAddress(), coinbaseKey, ownerKey, mn.operatorKey);
        mn.proTxHash = tx.GetHash();
        Mine({tx});
        return mn;
    }

    // The same address and payout as before, as an operator would send it only to show that the masternode is active
    CMutableTransaction Update(const Masternode& mn)
    {
        return CreateProUpServTx(utxos, mn.proTxHash, mn.operatorKey, mn.port, CScript(), coinbaseKey);
    }

    static bool IsEnabled(const Masternode& mn)
    {
        auto mnList = deterministicMNManager->GetListAtChainTip();
        BOOST_REQUIRE(mnList.HasMN(mn.proTxHash));
        return mnList.IsMNValid(mn.proTxHash);
    }
};

BOOST_FIXTURE_TEST_CASE(masternode_reset, MasternodeResetSetup)
{
    const Masternode inactive = Register();
    const Masternode updatedTooEarly = Register();
    const Masternode updatedFirst = Register();
    const Masternode updatedLast = Register();
    const Masternode updatedAtReset = Register();

    const int nWindow = 8;
    const int nResetHeight = chainActive.Height() + 20;
    const int nWindowStart = nResetHeight - nWindow;
    UpdateMasternodeResetParameters(nResetHeight, nWindow);

    MineUntil(nWindowStart - 2);
    Mine({Update(updatedTooEarly)}); // the last block before the window
    Mine({Update(updatedFirst)});    // the first block of the window
    BOOST_CHECK_EQUAL(chainActive.Height(), nWindowStart);
    const Masternode registered = Register();
    MineUntil(nResetHeight - 2);
    Mine({Update(updatedLast)}); // the last block of the window
    BOOST_CHECK_EQUAL(chainActive.Height(), nResetHeight - 1);
    BOOST_CHECK_EQUAL(deterministicMNManager->GetListAtChainTip().GetValidMNsCount(), 6);

    auto checkReset = [&]() {
        BOOST_CHECK(!IsEnabled(inactive));
        BOOST_CHECK(!IsEnabled(updatedTooEarly));
        BOOST_CHECK(IsEnabled(updatedFirst));
        BOOST_CHECK(IsEnabled(updatedLast));
        BOOST_CHECK(IsEnabled(registered));
        BOOST_CHECK(IsEnabled(updatedAtReset));
        const auto mnList = deterministicMNManager->GetListForBlock(WITH_LOCK(cs_main, return chainActive[nResetHeight]));
        BOOST_CHECK_EQUAL(mnList.GetMN(inactive.proTxHash)->pdmnState->GetBannedHeight(), nResetHeight);
        // An update in the block of the reset brings the masternode back right away
        BOOST_CHECK_EQUAL(mnList.GetMN(updatedAtReset.proTxHash)->pdmnState->nPoSeRevivedHeight, nResetHeight);
        BOOST_CHECK_EQUAL(mnList.GetMN(updatedLast.proTxHash)->pdmnState->nPoSeRevivedHeight, -1);
    };
    const auto updateAtReset = Update(updatedAtReset);
    Mine({updateAtReset});
    checkReset();

    // The reset happens only once
    MineUntil(nResetHeight + 50);
    checkReset();

    // A banned masternode comes back with a ProUpServTx
    Mine({Update(inactive)});
    BOOST_CHECK(IsEnabled(inactive));
    BOOST_CHECK(!IsEnabled(updatedTooEarly));

    // Disconnecting the block of the reset enables all masternodes again, connecting another one bans them again
    DisconnectUntil(nResetHeight - 1);
    BOOST_CHECK_EQUAL(deterministicMNManager->GetListAtChainTip().GetValidMNsCount(), 6);
    Mine({updateAtReset});
    checkReset();

    // On a chain without the last update, this masternode is banned too
    DisconnectUntil(nResetHeight - 2);
    MineUntil(nResetHeight);
    BOOST_CHECK(!IsEnabled(inactive));
    BOOST_CHECK(!IsEnabled(updatedTooEarly));
    BOOST_CHECK(IsEnabled(updatedFirst));
    BOOST_CHECK(!IsEnabled(updatedLast));
    BOOST_CHECK(IsEnabled(registered));
    BOOST_CHECK(!IsEnabled(updatedAtReset));
}

BOOST_FIXTURE_TEST_CASE(masternode_reset_params, BasicTestingSetup)
{
    const auto mainParams = CreateChainParams(CBaseChainParams::MAIN);
    const auto& mainnet = mainParams->GetConsensus();
    BOOST_CHECK_EQUAL(mainnet.nMasternodeResetHeight, 1720000);
    BOOST_CHECK_EQUAL(mainnet.nMasternodeResetWindow, 16128);
    BOOST_CHECK(!mainnet.IsMasternodeResetActive(1719999));
    BOOST_CHECK(mainnet.IsMasternodeResetActive(1720000));
    BOOST_CHECK_EQUAL(mainnet.GetGovernanceMinQuorum(1719999), 10);
    BOOST_CHECK_EQUAL(mainnet.GetGovernanceMinQuorum(1720000), 15);
    BOOST_CHECK_EQUAL(mainnet.GetChainLocksLLMQType(1719999), Consensus::LLMQ_400_60);
    BOOST_CHECK_EQUAL(mainnet.GetChainLocksLLMQType(1720000), Consensus::LLMQ_12_67);

    for (const auto& network : {CBaseChainParams::MAIN, CBaseChainParams::TESTNET}) {
        const auto chainParams = CreateChainParams(network);
        const auto& consensus = chainParams->GetConsensus();
        BOOST_CHECK_EQUAL(consensus.llmqTypeMasternodeReset, Consensus::LLMQ_12_67);
        const auto& llmq = consensus.llmqs.at(Consensus::LLMQ_12_67);
        BOOST_CHECK_EQUAL(llmq.size, 12);
        BOOST_CHECK_EQUAL(llmq.minSize, 9);
        BOOST_CHECK_EQUAL(llmq.threshold, 8);
    }
}

static bool IsDIP0020Active()
{
    LOCK(cs_main);
    return VersionBitsState(chainActive.Tip(), Params().GetConsensus(), Consensus::DEPLOYMENT_DIP0020, versionbitscache) == ThresholdState::ACTIVE;
}

static void SetDIP0020StartTime(int64_t nStartTime)
{
    LOCK(cs_main);
    UpdateVersionBitsParameters(Consensus::DEPLOYMENT_DIP0020, nStartTime, 999999999999LL, 10, 8, 6, 5);
    versionbitscache.Clear();
    llmq::llmq_versionbitscache.Clear();
}

// The owner and the operator of a masternode can use the same payout address. With an operator reward of 50%, the
// coinbase then has two identical outputs. A miner could leave out one of them and keep the money, because both
// payments matched the same output. DIP0020 ends that. Based on mn_payment_multiplicity_v24_boundary of Dash #7377.
BOOST_FIXTURE_TEST_CASE(mn_payment_multiplicity_dip0020_boundary, MasternodeResetSetup)
{
    // It is active on regtest by now. Move it to the future, and start the payee checks before block 1500.
    SetDIP0020StartTime(999999999998LL);
    UpdateBudgetParameters(240, 300, 400);
    BOOST_REQUIRE(!IsDIP0020Active());

    const CScript sharedScript = GenerateRandomAddress();
    CKey ownerKey;
    CBLSSecretKey operatorKey;
    auto txReg = CreateProRegTx(utxos, 1, sharedScript, coinbaseKey, ownerKey, operatorKey, 5000);
    Mine({txReg});
    Mine({CreateProUpServTx(utxos, txReg.GetHash(), operatorKey, 1, sharedScript, coinbaseKey)});
    MineUntil(Params().GetConsensus().DIP0003EnforcementHeight);

    // Both halves are only equal if the reward is an even number
    auto createBlockWithDuplicate = [&]() {
        for (int i = 0; i < 500; i++) {
            CBlock block = CreateBlock({}, GenerateRandomAddress());
            std::vector<CTxOut> payments;
            for (const auto& txout : block.vtx[0]->vout) {
                if (txout.scriptPubKey == sharedScript) payments.emplace_back(txout);
            }
            BOOST_REQUIRE_EQUAL(payments.size(), 2);
            if (payments[0] == payments[1]) return block;
            Mine({});
        }
        BOOST_REQUIRE_MESSAGE(false, "no block with two identical payments");
        return CBlock();
    };

    // Pays only one of the two, and gives the rest to the miner
    auto mergePayments = [&](const CBlock& block) {
        CBlock merged = block;
        CMutableTransaction tx(*merged.vtx[0]);
        BOOST_REQUIRE(tx.vout[0].scriptPubKey != sharedScript);
        for (auto it = tx.vout.begin(); it != tx.vout.end(); ++it) {
            if (it->scriptPubKey == sharedScript) {
                tx.vout[0].nValue += it->nValue;
                tx.vout.erase(it);
                break;
            }
        }
        merged.vtx[0] = MakeTransactionRef(tx);
        merged.hashMerkleRoot = BlockMerkleRoot(merged);
        while (!CheckProofOfWork(merged.GetHash(), merged.nBits, Params().GetConsensus())) ++merged.nNonce;
        return merged;
    };

    auto process = [&](const CBlock& block) {
        ProcessNewBlock(Params(), std::make_shared<const CBlock>(block), true, nullptr);
        deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
        return chainActive.Tip()->GetBlockHash() == block.GetHash();
    };

    // Before the activation, a block with only one of the payments is valid
    CBlock merged = mergePayments(createBlockWithDuplicate());
    BOOST_REQUIRE(!IsDIP0020Active());
    BOOST_CHECK(process(merged));

    SetDIP0020StartTime(chainActive.Tip()->GetMedianTimePast() + 1);
    for (int i = 0; i < 500 && !IsDIP0020Active(); i++) {
        Mine({});
    }
    BOOST_REQUIRE(IsDIP0020Active());

    // Now it needs both
    const CBlock block = createBlockWithDuplicate();
    merged = mergePayments(block);
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_CHECK(!TestBlockValidity(state, Params(), merged, chainActive.Tip()));
        BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-cb-payee");
    }
    BOOST_CHECK(!process(merged));
    BOOST_CHECK(process(block));
}

BOOST_FIXTURE_TEST_CASE(dip3_verify_db, TestChainDIP3Setup)
{
    int nHeight = chainActive.Height();
    auto utxos = BuildSimpleUtxoMap(coinbaseTxns);

    CKey ownerKey;
    CKey payoutKey;
    CKey collateralKey;
    CBLSSecretKey operatorKey;

    ownerKey.MakeNewKey(true);
    payoutKey.MakeNewKey(true);
    collateralKey.MakeNewKey(true);
    operatorKey.MakeNewKey();

    auto scriptPayout = GetScriptForDestination(payoutKey.GetPubKey().GetID());
    auto scriptCollateral = GetScriptForDestination(collateralKey.GetPubKey().GetID());

    // Create a MN with an external collateral
    CMutableTransaction tx_collateral;
    FundTransaction(tx_collateral, utxos, scriptCollateral, 1000 * COIN, coinbaseKey);
    SignTransaction(tx_collateral, coinbaseKey);

    auto block = std::make_shared<CBlock>(CreateBlock({tx_collateral}, coinbaseKey));
    BOOST_ASSERT(ProcessNewBlock(Params(), block, true, nullptr));
    deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
    BOOST_ASSERT(chainActive.Height() == nHeight + 1);
    BOOST_ASSERT(block->GetHash() == chainActive.Tip()->GetBlockHash());

    CProRegTx payload;
    payload.addr = LookupNumeric("1.1.1.1", 1);
    payload.keyIDOwner = ownerKey.GetPubKey().GetID();
    payload.pubKeyOperator = operatorKey.GetPublicKey();
    payload.keyIDVoting = ownerKey.GetPubKey().GetID();
    payload.scriptPayout = scriptPayout;

    for (size_t i = 0; i < tx_collateral.vout.size(); ++i) {
        if (tx_collateral.vout[i].nValue == 1000 * COIN) {
            payload.collateralOutpoint = COutPoint(tx_collateral.GetHash(), i);
            break;
        }
    }

    CMutableTransaction tx_reg;
    tx_reg.nVersion = 3;
    tx_reg.nType = TRANSACTION_PROVIDER_REGISTER;
    FundTransaction(tx_reg, utxos, scriptPayout, 1000 * COIN, coinbaseKey);
    payload.inputsHash = CalcTxInputsHash(tx_reg);
    CMessageSigner::SignMessage(payload.MakeSignString(), payload.vchSig, collateralKey);
    SetTxPayload(tx_reg, payload);
    SignTransaction(tx_reg, coinbaseKey);

    auto tx_reg_hash = tx_reg.GetHash();

    block = std::make_shared<CBlock>(CreateBlock({tx_reg}, coinbaseKey));
    BOOST_ASSERT(ProcessNewBlock(Params(), block, true, nullptr));
    deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
    BOOST_ASSERT(chainActive.Height() == nHeight + 2);
    BOOST_ASSERT(block->GetHash() == chainActive.Tip()->GetBlockHash());
    BOOST_ASSERT(deterministicMNManager->GetListAtChainTip().HasMN(tx_reg_hash));

    // Now spend the collateral while updating the same MN
    SimpleUTXOMap collateral_utxos;
    collateral_utxos.emplace(payload.collateralOutpoint, std::make_pair(1, 1000));
    auto proUpRevTx = CreateProUpRevTx(collateral_utxos, tx_reg_hash, operatorKey, collateralKey);

    block = std::make_shared<CBlock>(CreateBlock({proUpRevTx}, coinbaseKey));
    BOOST_ASSERT(ProcessNewBlock(Params(), block, true, nullptr));
    deterministicMNManager->UpdatedBlockTip(chainActive.Tip());
    BOOST_ASSERT(chainActive.Height() == nHeight + 3);
    BOOST_ASSERT(block->GetHash() == chainActive.Tip()->GetBlockHash());
    BOOST_ASSERT(!deterministicMNManager->GetListAtChainTip().HasMN(tx_reg_hash));

    // Verify db consistency
    BOOST_ASSERT(CVerifyDB().VerifyDB(Params(), pcoinsTip.get(), 4, 2));
}

BOOST_AUTO_TEST_SUITE_END()
