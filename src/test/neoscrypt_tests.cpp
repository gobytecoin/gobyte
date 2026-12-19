// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <primitives/block.h>
#include <test/test_gobyte.h>
#include <uint256.h>

#include <boost/test/unit_test.hpp>

BOOST_FIXTURE_TEST_SUITE(neoscrypt_tests, BasicTestingSetup)

namespace {
struct HeaderVector {
    const char* name;
    int32_t version;
    const char* prev_hash;
    const char* merkle_root;
    uint32_t time;
    uint32_t bits;
    uint32_t nonce;
    const char* expected_hash;
};

// Expected hashes come from outside this code: the genesis hashes that
// chainparams.cpp asserts, and mainnet blocks as reported by a GoByte node
// (blockchain.gobyte.network, 20 Dec 2026). CBlockHeader::GetHash() is the
// NeoScrypt proof-of-work hash, so any change in NeoScrypt's output breaks these.
const HeaderVector HEADER_VECTORS[] = {
    {"mainnet genesis", 1, "0000000000000000000000000000000000000000000000000000000000000000",
     "dc9a719dc1bcda39107ea55424f00cab512170a1cb69efa08531f483f2399f21", 1510848000, 0x1e0ffff0, 1631855u,
     "0000033b01055cf8df90b01a14734cae92f7039b9b0e48887b4e33a469d7bc07"},
    {"testnet genesis", 1, "0000000000000000000000000000000000000000000000000000000000000000",
     "dc9a719dc1bcda39107ea55424f00cab512170a1cb69efa08531f483f2399f21", 1774483200, 0x1e0ffff0, 359663u,
     "00000b103faa9ba192192fa8905fc5b8a11bf79026fa089f8c0742cb79559b56"},
    {"regtest genesis", 1, "0000000000000000000000000000000000000000000000000000000000000000",
     "dc9a719dc1bcda39107ea55424f00cab512170a1cb69efa08531f483f2399f21", 1510727100, 0x1e0ffff0, 901219u,
     "00000dbc9aa1686b4dfb177300185c6a3e0b13d1d4d346c5bccdd19fdf9ebc5a"},
    {"mainnet block 1", 0x20000000, "0000033b01055cf8df90b01a14734cae92f7039b9b0e48887b4e33a469d7bc07",
     "a0d06cd65fd7feef3b4223cc926ec2b8320a0ddddf8779c6571ce169826dd58f", 1510848001, 0x1e0ffff0, 320604u,
     "00000c8a1ff01bae3f3875c81cb14115429af5744643b34b4ad1cbb7d2d59ca2"},
    {"mainnet block 700", 0x20000000, "0000000002bbca0cfcb4ee3a23ab05191a5da6aea5bc9431977d02dbeb75a150",
     "ceaf0527c1482e3ca9071c82e2b9373b1675ff18654c1b3886e5fd969a4dc813", 1511055040, 0x1c04141c, 2111646208u,
     "00000000021be6c199a86b56133c331c1bb4568ba62dd801d7ba38af5cb12e6d"},
    {"mainnet block 100000", 0x20000000, "0000000000ec2975b554bc56b37a7afa1ac476ada589009a84561df5fd2760b5",
     "a5cf9209295b620d3c63dda9ad31df43c4eb78cc6c4a2bb87b58e156a8e93abd", 1526688796, 0x1b7f84e2, 326975488u,
     "00000000003cdff575eb21e972bb193c1838616daaf07c19754402d8fece9c4a"},
    {"mainnet block 1000000", 0x20000000, "000000003a24c0241dc923cb7ddbc4038ef8a4d7e8faf5b136c2e92eef6b18b3",
     "7c7c0ee29b594ab3859114793a4699fb72a1c9caff4212a93eb38a0af08b4e74", 1670958131, 0x1c3c98a8, 2896248673u,
     "000000003b8b14f45163b27c455c3c884c3876822ef59f6a5523865f0db8a578"},
    {"mainnet block 1688000", 0x20000000, "000000000473af6b9507ced16f7e7aef7854ce40bf05df66b508814eecd22c10",
     "9a3b87c6becf4d1d90407e8c021ff857287352e1fa50b9401e137d87c7f632ae", 1797708410, 0x1d061176, 568004097u,
     "000000028d793980e79121ed51785ca079b495979cf74b39dc0b1800a5a89186"},
};
} // namespace

BOOST_AUTO_TEST_CASE(known_block_hashes)
{
    for (const HeaderVector& v : HEADER_VECTORS) {
        CBlockHeader header;
        header.nVersion = v.version;
        header.hashPrevBlock = uint256S(v.prev_hash);
        header.hashMerkleRoot = uint256S(v.merkle_root);
        header.nTime = v.time;
        header.nBits = v.bits;
        header.nNonce = v.nonce;
        BOOST_CHECK_MESSAGE(header.GetHash() == uint256S(v.expected_hash),
                            v.name << ": got " << header.GetHash().ToString() << ", expected " << v.expected_hash);
    }
}

BOOST_AUTO_TEST_SUITE_END()
