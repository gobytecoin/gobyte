#!/usr/bin/env python3
# Copyright (c) 2026 The Dash Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test how getmerkleblocks handles valid, oversized and truncated bloom filters."""

from test_framework.messages import ser_compact_size
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error, bytes_to_hex_str

MAX_BLOOM_FILTER_SIZE = 36000  # See src/bloom.h
FILTER_TRAILER_SIZE = 9  # nHashFuncs (4 bytes), nTweak (4 bytes) and nFlags (1 byte)


def raw_filter(declared_size, data_bytes, trailer_bytes):
    return bytes_to_hex_str(ser_compact_size(declared_size) + b"\x00" * (data_bytes + trailer_bytes))


class GetMerkleBlocksTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1

    def run_test(self):
        node = self.nodes[0]
        genesis_hash = node.getblockhash(0)
        oversized = MAX_BLOOM_FILTER_SIZE + 1

        self.log.info("Reject a filter that is too large")
        assert_raises_rpc_error(-8, "Filter is not within size constraints", node.getmerkleblocks,
                                raw_filter(oversized, oversized, FILTER_TRAILER_SIZE), genesis_hash, 1)

        self.log.info("Reject filters with missing bytes")
        for data_bytes, trailer_bytes in [(0, 0), (oversized, 0), (oversized, FILTER_TRAILER_SIZE - 1)]:
            assert_raises_rpc_error(-1, "end of data", node.getmerkleblocks,
                                    raw_filter(oversized, data_bytes, trailer_bytes), genesis_hash, 1)

        self.log.info("Accept the largest filter, it matches nothing")
        largest = raw_filter(MAX_BLOOM_FILTER_SIZE, MAX_BLOOM_FILTER_SIZE - 1, FILTER_TRAILER_SIZE + 1)
        assert_equal(node.getmerkleblocks(largest, genesis_hash, 1), [])

        self.log.info("Reject a bad block or count")
        assert_raises_rpc_error(-5, "Block not found", node.getmerkleblocks, largest, "00" * 32, 1)
        assert_raises_rpc_error(-8, "Count is out of range", node.getmerkleblocks, largest, genesis_hash, 0)


if __name__ == '__main__':
    GetMerkleBlocksTest().main()
