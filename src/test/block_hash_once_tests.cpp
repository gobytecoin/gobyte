// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <chainparams.h>
#include <clientversion.h>
#include <compat/endian.h>
#include <consensus/validation.h>
#include <pow.h>
#include <protocol.h>
#include <streams.h>
#include <primitives/block.h>
#include <validation.h>
#include <validationinterface.h>

#include <test/test_gobyte.h>

#include <boost/test/unit_test.hpp>

// A GoByte block hash is a NeoScrypt hash, about 230 µs of CPU each, so the
// validation code must compute it once per header and once per block. These
// tests count the block hashes that the public validation functions compute.

// --enable-debug builds recompute every passed-in hash to check it
// (ASSERT_IF_DEBUG), so there the counts are only lower bounds.
#ifdef DEBUG_CORE
#define CHECK_HASH_COUNT(count, expected) BOOST_CHECK_GE(count, expected)
#else
#define CHECK_HASH_COUNT(count, expected) BOOST_CHECK_EQUAL(count, expected)
#endif

namespace {

/** Number of block hashes computed while running fn(). */
template <typename Fn>
uint64_t CountBlockHashes(Fn fn)
{
    SyncWithValidationInterfaceQueue();
    const uint64_t before = g_block_hash_count.load();
    fn();
    SyncWithValidationInterfaceQueue();
    return g_block_hash_count.load() - before;
}

/** A header that extends prev, with a valid proof of work. */
CBlockHeader MineChildHeader(const CBlockHeader& prev)
{
    CBlockHeader header = prev;
    header.hashPrevBlock = prev.GetHash();
    header.nTime = prev.nTime + 1;
    header.nNonce = 0;
    while (!CheckProofOfWork(header.GetHash(), header.nBits, Params().GetConsensus())) {
        ++header.nNonce;
    }
    return header;
}

int TipHeight()
{
    LOCK(cs_main);
    return chainActive.Height();
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(block_hash_once_tests, TestChain100Setup)

BOOST_AUTO_TEST_CASE(new_headers_cost_one_hash_each)
{
    const CScript script_pub_key = CScript() << ToByteVector(coinbaseKey.GetPubKey()) << OP_CHECKSIG;
    const CBlock block = CreateBlock({}, script_pub_key);
    const std::vector<CBlockHeader> headers{block.GetBlockHeader(), MineChildHeader(block.GetBlockHeader())};

    CValidationState state;
    bool accepted = false;
    const uint64_t hashes = CountBlockHashes([&] {
        accepted = ProcessNewBlockHeaders(headers, state, Params());
    });

    BOOST_CHECK(accepted);
    CHECK_HASH_COUNT(hashes, 2U);
}

BOOST_AUTO_TEST_CASE(new_block_on_tip_costs_one_hash)
{
    const CScript script_pub_key = CScript() << ToByteVector(coinbaseKey.GetPubKey()) << OP_CHECKSIG;
    const auto block = std::make_shared<const CBlock>(CreateBlock({}, script_pub_key));
    const int height_before = TipHeight();

    bool accepted = false;
    const uint64_t hashes = CountBlockHashes([&] {
        accepted = ProcessNewBlock(Params(), block, /*fForceProcessing=*/true, /*fNewBlock=*/nullptr);
    });

    BOOST_CHECK(accepted);
    BOOST_CHECK_EQUAL(TipHeight(), height_before + 1);
    CHECK_HASH_COUNT(hashes, 1U);
}

BOOST_AUTO_TEST_CASE(block_reconnected_from_disk_costs_one_hash)
{
    CBlockIndex* tip = nullptr;
    CValidationState state;
    {
        LOCK(cs_main);
        tip = chainActive.Tip();
        BOOST_CHECK(InvalidateBlock(state, Params(), tip));
    }
    BOOST_CHECK(ActivateBestChain(state, Params()));
    BOOST_CHECK_EQUAL(TipHeight(), tip->nHeight - 1);

    // The block is read back from disk, which must check it against its
    // index entry: that one hash is all that connecting it may cost.
    bool reconnected = false;
    const uint64_t hashes = CountBlockHashes([&] {
        {
            LOCK(cs_main);
            ResetBlockFailureFlags(tip);
        }
        reconnected = ActivateBestChain(state, Params());
    });

    BOOST_CHECK(reconnected);
    BOOST_CHECK_EQUAL(TipHeight(), tip->nHeight);
    CHECK_HASH_COUNT(hashes, 1U);
}

BOOST_AUTO_TEST_CASE(block_loaded_from_block_file_costs_one_hash)
{
    const CScript script_pub_key = CScript() << ToByteVector(coinbaseKey.GetPubKey()) << OP_CHECKSIG;
    const CBlock block = CreateBlock({}, script_pub_key);
    const uint256 block_hash = block.GetHash();

    // A block file as -reindex and -loadblock read it: message start, size, block.
    CDataStream block_data(SER_DISK, CLIENT_VERSION);
    block_data << block;
    const uint32_t block_size = htole32(block_data.size()); // little-endian, as on disk
    FILE* file = tmpfile();
    BOOST_REQUIRE(file);
    fwrite(Params().MessageStart(), 1, CMessageHeader::MESSAGE_START_SIZE, file);
    fwrite(&block_size, sizeof(block_size), 1, file);
    fwrite(block_data.data(), 1, block_data.size(), file);
    rewind(file);

    const uint64_t hashes = CountBlockHashes([&] {
        LoadExternalBlockFile(Params(), file); // closes file
    });

    {
        LOCK(cs_main);
        const CBlockIndex* pindex = LookupBlockIndex(block_hash);
        BOOST_REQUIRE(pindex);
        BOOST_CHECK(pindex->nStatus & BLOCK_HAVE_DATA);
    }
    CHECK_HASH_COUNT(hashes, 1U);
}

BOOST_AUTO_TEST_SUITE_END()
