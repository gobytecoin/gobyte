// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <primitives/block.h>
#include <test/test_gobyte.h>
#include <uint256.h>

#include <vector>

#include <boost/test/unit_test.hpp>

BOOST_FIXTURE_TEST_SUITE(block_hash_tests, BasicTestingSetup)

namespace {
// Mainnet block 1688000
CBlockHeader MainnetHeader()
{
    CBlockHeader header;
    header.nVersion = 0x20000000;
    header.hashPrevBlock = uint256S("000000000473af6b9507ced16f7e7aef7854ce40bf05df66b508814eecd22c10");
    header.hashMerkleRoot = uint256S("9a3b87c6becf4d1d90407e8c021ff857287352e1fa50b9401e137d87c7f632ae");
    header.nTime = 1797708410;
    header.nBits = 0x1d061176;
    header.nNonce = 568004097;
    return header;
}
const uint256 MAINNET_HASH = uint256S("000000028d793980e79121ed51785ca079b495979cf74b39dc0b1800a5a89186");
} // namespace

BOOST_AUTO_TEST_CASE(kept_hash)
{
    const CBlockHeader header = MainnetHeader();
    BOOST_CHECK_EQUAL(header.GetHash().ToString(), MAINNET_HASH.ToString());
    // The second call uses the kept hash, and so does a copy
    BOOST_CHECK_EQUAL(header.GetHash().ToString(), MAINNET_HASH.ToString());
    const CBlockHeader copy = header;
    BOOST_CHECK_EQUAL(copy.GetHash().ToString(), MAINNET_HASH.ToString());
}

// The kept hash must not be used after any field has changed
BOOST_AUTO_TEST_CASE(changed_header)
{
    const CBlockHeader original = MainnetHeader();
    original.GetHash();

    std::vector<CBlockHeader> headers(6, original);
    headers[0].nVersion++;
    headers[1].hashPrevBlock = uint256S("01");
    headers[2].hashMerkleRoot = uint256S("01");
    headers[3].nTime++;
    headers[4].nBits++;
    headers[5].nNonce++;
    for (const CBlockHeader& header : headers) {
        BOOST_CHECK(header.GetHash() != MAINNET_HASH);
    }

    // Changing it back gives the first hash again
    headers[5].nNonce--;
    BOOST_CHECK_EQUAL(headers[5].GetHash().ToString(), MAINNET_HASH.ToString());
}

BOOST_AUTO_TEST_SUITE_END()
