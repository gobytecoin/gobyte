// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2015 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <primitives/block.h>

#include <hash.h>
#include <streams.h>
#include <tinyformat.h>
#include <utilstrencodings.h>
#include <crypto/common.h>

#include <string.h>

uint256 CBlockHeader::GetHash() const
{
    std::vector<unsigned char> vch(HEADER_SIZE);
    CVectorWriter ss(SER_NETWORK, PROTOCOL_VERSION, vch, 0);
    ss << *this;
    // Miners change the nonce, so the kept hash may belong to an earlier version of the header
    if (!powHash.IsNull() && memcmp(powHeader, vch.data(), HEADER_SIZE) == 0) return powHash;

    const uint256 cache = HashNeoscrypt((const char *)vch.data(), (const char *)vch.data() + vch.size());
    powHash = cache;
    memcpy(powHeader, vch.data(), HEADER_SIZE);
    return cache;
}

std::string CBlock::ToString() const
{
    std::stringstream s;
    s << strprintf("CBlock(hash=%s, ver=0x%08x, hashPrevBlock=%s, hashMerkleRoot=%s, nTime=%u, nBits=%08x, nNonce=%u, vtx=%u)\n",
        GetHash().ToString(),
        nVersion,
        hashPrevBlock.ToString(),
        hashMerkleRoot.ToString(),
        nTime, nBits, nNonce,
        vtx.size());
    for (const auto& tx : vtx) {
        s << "  " << tx->ToString() << "\n";
    }
    return s.str();
}
