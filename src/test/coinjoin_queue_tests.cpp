// Copyright (c) 2025 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <bls/bls.h>
#include <coinjoin/coinjoin.h>
#include <primitives/transaction.h>
#include <test/test_gobyte.h>
#include <timedata.h>
#include <uint256.h>
#include <utiltime.h>

#include <boost/test/unit_test.hpp>

namespace {
struct QueueTestingSetup : public BasicTestingSetup {
    QueueTestingSetup()
    {
        CCoinJoin::InitStandardDenominations();
        SetMockTime(1700000000);
    }
    ~QueueTestingSetup() { SetMockTime(0); }

    CCoinJoinQueue MakeQueue(int64_t offset) const
    {
        const int denom = CCoinJoin::AmountToDenomination(CCoinJoin::GetSmallestDenomination());
        return CCoinJoinQueue(denom, COutPoint(uint256S("aa"), 1), GetAdjustedTime() + offset, false);
    }
};

class TestManager : public CCoinJoinBaseManager
{
public:
    void Add(const CCoinJoinQueue& queue)
    {
        LOCK(cs_vecqueue);
        vecCoinJoinQueue.push_back(queue);
    }
    using CCoinJoinBaseManager::CheckQueue;
};
} // namespace

BOOST_FIXTURE_TEST_SUITE(coinjoin_queue_tests, QueueTestingSetup)

BOOST_AUTO_TEST_CASE(queue_check_signature)
{
    CBLSSecretKey key;
    key.MakeNewKey();
    CBLSSecretKey other_key;
    other_key.MakeNewKey();

    CCoinJoinQueue queue = MakeQueue(0);
    BOOST_CHECK(!queue.CheckSignature(key.GetPublicKey()));
    queue.vchSig = key.Sign(queue.GetSignatureHash()).ToByteVector();
    BOOST_CHECK(queue.CheckSignature(key.GetPublicKey()));
    BOOST_CHECK(!queue.CheckSignature(other_key.GetPublicKey()));

    // The signature covers every field that is sent
    CCoinJoinQueue changed{queue};
    changed.fReady = true;
    BOOST_CHECK(!changed.CheckSignature(key.GetPublicKey()));
    changed = queue;
    changed.nTime++;
    BOOST_CHECK(!changed.CheckSignature(key.GetPublicKey()));
    changed = queue;
    changed.nDenom++;
    BOOST_CHECK(!changed.CheckSignature(key.GetPublicKey()));
    changed = queue;
    changed.masternodeOutpoint.n++;
    BOOST_CHECK(!changed.CheckSignature(key.GetPublicKey()));
}

BOOST_AUTO_TEST_CASE(queue_denominations)
{
    for (const CAmount amount : CCoinJoin::GetStandardDenominations()) {
        const int denom = CCoinJoin::AmountToDenomination(amount);
        BOOST_CHECK(CCoinJoin::IsValidDenomination(denom));
        BOOST_CHECK_EQUAL(CCoinJoin::DenominationToAmount(denom), amount);
    }
    BOOST_CHECK(!CCoinJoin::IsValidDenomination(0));
    BOOST_CHECK(!CCoinJoin::IsValidDenomination(-1));
    BOOST_CHECK(!CCoinJoin::IsValidDenomination(999));
}

BOOST_AUTO_TEST_CASE(queue_time_bounds)
{
    for (const int64_t offset : {0, COINJOIN_QUEUE_TIMEOUT, -COINJOIN_QUEUE_TIMEOUT}) {
        BOOST_CHECK(!MakeQueue(offset).IsTimeOutOfBounds());
    }
    for (const int64_t offset : {COINJOIN_QUEUE_TIMEOUT + 1, -COINJOIN_QUEUE_TIMEOUT - 1}) {
        BOOST_CHECK(MakeQueue(offset).IsTimeOutOfBounds());
    }
}

BOOST_AUTO_TEST_CASE(manager_removes_old_queues)
{
    TestManager manager;
    manager.Add(MakeQueue(0));
    manager.Add(MakeQueue(-COINJOIN_QUEUE_TIMEOUT - 1));
    BOOST_CHECK_EQUAL(manager.GetQueueSize(), 2);
    manager.CheckQueue();
    BOOST_CHECK_EQUAL(manager.GetQueueSize(), 1);
}

BOOST_AUTO_TEST_CASE(manager_tries_each_queue_once)
{
    TestManager manager;
    manager.Add(MakeQueue(-COINJOIN_QUEUE_TIMEOUT - 1));
    const CCoinJoinQueue queue = MakeQueue(0);
    manager.Add(queue);

    CCoinJoinQueue result;
    BOOST_CHECK(manager.GetQueueItemAndTry(result));
    BOOST_CHECK(result == queue);
    BOOST_CHECK(!manager.GetQueueItemAndTry(result));
}

BOOST_AUTO_TEST_SUITE_END()
