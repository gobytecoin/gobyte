// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <crypto/neoscrypt.h>
#include <primitives/block.h>
#include <test/test_gobyte.h>
#include <uint256.h>
#include <utilstrencodings.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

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
     "dc9a719dc1bcda39107ea55424f00cab512170a1cb69efa08531f483f2399f21", 1798156800, 0x1e0ffff0, 1087363u,
     "00000ddd596c404b39e67d2bc047c1b088ffdab5adf8d5c8e77a9f23689c900b"},
    {"testnet genesis before December 2026", 1, "0000000000000000000000000000000000000000000000000000000000000000",
     "dc9a719dc1bcda39107ea55424f00cab512170a1cb69efa08531f483f2399f21", 1774483200, 0x1e0ffff0, 359663u,
     "00000b103faa9ba192192fa8905fc5b8a11bf79026fa089f8c0742cb79559b56"},
    {"regtest genesis before #70", 1, "0000000000000000000000000000000000000000000000000000000000000000",
     "dc9a719dc1bcda39107ea55424f00cab512170a1cb69efa08531f483f2399f21", 1510727100, 0x1e0ffff0, 901219u,
     "00000dbc9aa1686b4dfb177300185c6a3e0b13d1d4d346c5bccdd19fdf9ebc5a"},
    {"regtest genesis", 1, "0000000000000000000000000000000000000000000000000000000000000000",
     "dc9a719dc1bcda39107ea55424f00cab512170a1cb69efa08531f483f2399f21", 1510727100, 0x207fffff, 0u,
     "5d9817ad30d724370d977acc4dbbff2e4acf07e6b2410d3cfbf31ca3d31a962f"},
    {"devnet base genesis", 1, "0000000000000000000000000000000000000000000000000000000000000000",
     "dc9a719dc1bcda39107ea55424f00cab512170a1cb69efa08531f483f2399f21", 1621860500, 0x207fffff, 1u,
     "00a6bff2cee47a109694a4d4535386f6a3b700f7125c9dcee52530b419618aa5"},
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

namespace {
std::vector<unsigned char> Bytes(size_t len)
{
    std::vector<unsigned char> v(len);
    for (size_t i = 0; i < len; ++i)
        v[i] = static_cast<unsigned char>(i);
    return v;
}

struct ProfileVector {
    unsigned int profile;
    const char* expected_hex;
};

// Input is the bytes 0x00..0x4f. Expected outputs come from the NeoScrypt code
// that shipped in GoByte 0.16.x, built with Clang 18, Clang 21 and GCC 12 (all
// three agree; that code hashes the mainnet genesis correctly with these
// compilers). Profiles other than 0x0 are not used by GoByte, but they must
// keep their meaning: bit 0 selects Salsa20/8 with N=1024, r=1, and bit 31
// overrides N and r from bits 8-12 (N = 2^(n+1)) and 5-7 (r = 2^r).
const ProfileVector PROFILE_VECTORS[] = {
    {0x00000000, "7258961afb33fd12d00cacb8d63f4f4f52bb6917043865dd24a08f578853122d"},
    {0x00000001, "e7b750adf02489d88d7ee8e76009516ce44d36c4a07d7cfae4c4cba498a64b3c"},
    {0x80000320, "20ddbfb5c9ec4f6c1dd6803a8e33fec881e83090ace575cb1e7a96712afef827"}, // N=16, r=2
    {0x80000400, "6ea5d7654dbb9fe61d88711bf47a3dbb13bad9e13bb5e9515aea58918bafffe8"}, // N=32, r=1
    {0x80000021, "bf8e4945f615395bdea3e9c6fc0d03bd6bb48047b69642b2af85c2b61f3ad7b8"}, // Salsa20/8, N=2, r=2
};
} // namespace

BOOST_AUTO_TEST_CASE(profiles)
{
    const std::vector<unsigned char> input = Bytes(80);
    for (const ProfileVector& v : PROFILE_VECTORS) {
        std::array<unsigned char, 32> out{};
        BOOST_CHECK_EQUAL(neoscrypt(input.data(), out.data(), v.profile), 0);
        BOOST_CHECK_MESSAGE(HexStr(out) == v.expected_hex,
                            "profile " << v.profile << ": got " << HexStr(out) << ", expected " << v.expected_hex);
    }
}

BOOST_AUTO_TEST_CASE(profiles_reject_oversized_parameters)
{
    const std::vector<unsigned char> input = Bytes(80);
    // N=2^22, r=8 needs 4 GiB of scratch: the size wraps to a few KiB in
    // 32-bit size_t arithmetic. N=2^32 does not fit in 32 bits at all.
    for (const unsigned int profile : {0x80001560u, 0x80001F00u}) {
        std::array<unsigned char, 32> out;
        out.fill(0xAA);
        BOOST_CHECK_MESSAGE(neoscrypt(input.data(), out.data(), profile) != 0, "profile " << profile << " accepted");
        // A rejected call must not write anything that could pass for a hash.
        for (const unsigned char b : out)
            BOOST_CHECK_EQUAL(b, 0xAA);
    }
}

namespace {
struct Blake2sVector {
    size_t input_len;
    size_t key_len;
    unsigned char out_len;
    const char* expected_hex;
};

// Input and key are the bytes 0x00, 0x01, ... Expected digests come from
// Python's hashlib.blake2s(input, key=key, digest_size=out_len) (RFC 7693);
// the first one is also the first keyed BLAKE2s known-answer test published
// with the reference implementation.
const Blake2sVector BLAKE2S_VECTORS[] = {
    {0, 32, 32, "48a8997da407876b3d79c0d92325ad3b89cbb754d86ab71aee047ad345fd2c49"},
    {64, 32, 32, "8975b0577fd35566d750b362b0897a26c399136df07bababbde6203ff2954ed4"},
    {65, 32, 32, "21fe0ceb0052be7fb0f004187cacd7de67fa6eb0938d927677f2398c132317a8"},
    {255, 32, 32, "3fb735061abc519dfe979e54c1ee5bfad0a9d858b3315bad34bde999efd724dd"},
    {80, 16, 16, "d91e27bc72cc3b3a158fef2dcc998722"},
};
} // namespace

BOOST_AUTO_TEST_CASE(blake2s_keyed)
{
    for (const Blake2sVector& v : BLAKE2S_VECTORS) {
        const std::vector<unsigned char> input = Bytes(v.input_len);
        const std::vector<unsigned char> key = Bytes(v.key_len);
        std::vector<unsigned char> out(v.out_len);
        BOOST_CHECK_EQUAL(neoscrypt_blake2s(input.data(), input.size(), key.data(), key.size(), out.data(), v.out_len), 0);
        BOOST_CHECK_MESSAGE(HexStr(out) == v.expected_hex, "input " << v.input_len << ", key " << v.key_len << ": got "
                                                                    << HexStr(out) << ", expected " << v.expected_hex);
    }
}

BOOST_AUTO_TEST_CASE(blake2s_rejects_invalid_lengths)
{
    // BLAKE2s keys and digests are at most 32 bytes (RFC 7693), and a digest
    // has at least 1 byte.
    const std::vector<unsigned char> input = Bytes(64);
    const std::vector<unsigned char> key = Bytes(64);
    const struct {
        unsigned char key_len;
        unsigned char out_len;
    } cases[] = {{33, 32}, {64, 32}, {32, 33}, {32, 64}, {32, 0}};
    for (const auto& c : cases) {
        std::vector<unsigned char> out(64, 0xAA);
        BOOST_CHECK_MESSAGE(neoscrypt_blake2s(input.data(), input.size(), key.data(), c.key_len, out.data(), c.out_len) != 0,
                            "key " << int{c.key_len} << ", digest " << int{c.out_len} << " accepted");
        for (const unsigned char b : out)
            BOOST_CHECK_EQUAL(b, 0xAA);
    }
}

BOOST_AUTO_TEST_SUITE_END()
