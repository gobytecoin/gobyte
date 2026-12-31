#!/usr/bin/env python3
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test that this version and the previous release agree about null quorum commitments.

The previous release doesn't know the quorum type of the masternode reset. It ignores null commitments of
types that it doesn't know. This version has to do the same until the reset.
"""

import struct

from test_framework.blocktools import create_block, create_coinbase
from test_framework.messages import CFinalCommitment, CTransaction, FromHex, ToHex
from test_framework.test_framework import BitcoinTestFramework, PREVIOUS_RELEASE
from test_framework.util import assert_equal, connect_nodes_bi

DIP3_HEIGHT = 432
LLMQ_UNKNOWN = 99
LLMQ_12_67 = 64
# LLMQ_12_67 is as small as LLMQ_TEST on regtest
LLMQ_12_67_SIZE = 3


class PreviousReleaseCommitmentsTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 2

    def setup_network(self):
        self.skip_if_no_previous_releases()
        self.add_release_nodes([None, PREVIOUS_RELEASE])
        self.start_nodes()
        connect_nodes_bi(self.nodes, 0, 1)

    def create_block_with_commitment(self, node, llmq_type, size, quorum_height):
        template = node.getblocktemplate()
        coinbase = create_coinbase(template["height"], dip4_activated=True)
        coinbase.vout[0].nValue = template["coinbasevalue"]
        coinbase.vExtraPayload = bytes.fromhex(template["coinbase_payload"])
        coinbase.calc_sha256()

        commitment = CFinalCommitment()
        commitment.nVersion = 1
        commitment.llmqType = llmq_type
        commitment.quorumHash = int(node.getblockhash(quorum_height), 16)
        commitment.signers = [False] * size
        commitment.validMembers = [False] * size
        commitment.quorumPublicKey = b"\0" * 48
        commitment.quorumSig = b"\0" * 96
        commitment.membersSig = b"\0" * 96
        tx = CTransaction()
        tx.nVersion = 3
        tx.nType = 6
        tx.vExtraPayload = struct.pack("<HI", 1, template["height"]) + commitment.serialize()
        tx.calc_sha256()

        block = create_block(int(template["previousblockhash"], 16), coinbase, nTime=template["curtime"])
        block.nVersion = template["version"]
        block.vtx += [t for t in (FromHex(CTransaction(), t["data"]) for t in template["transactions"]) if t.nType == 6]
        block.vtx.append(tx)
        block.hashMerkleRoot = block.calc_merkle_root()
        block.solve()
        return block

    def run_test(self):
        new, old = self.nodes
        old.generate(DIP3_HEIGHT)
        self.sync_blocks()

        for llmq_type, size, quorum_height in [
            (LLMQ_UNKNOWN, 0, DIP3_HEIGHT),
            (LLMQ_UNKNOWN, 400, 100),
            (LLMQ_12_67, LLMQ_12_67_SIZE, DIP3_HEIGHT),
            (LLMQ_12_67, 0, DIP3_HEIGHT),
            (LLMQ_12_67, LLMQ_12_67_SIZE, 100),
        ]:
            self.log.info("Type %d, size %d, quorum block %d", llmq_type, size, quorum_height)
            for node in self.nodes:
                block = self.create_block_with_commitment(node, llmq_type, size, quorum_height)
                assert_equal(node.submitblock(ToHex(block)), None)
                assert_equal(node.getbestblockhash(), block.hash)
                self.sync_blocks()

        self.log.info("Both nodes go on with the same chain")
        for node in self.nodes:
            node.generate(5)
            self.sync_blocks()
            assert_equal([peer["banscore"] for peer in node.getpeerinfo()], [0] * len(node.getpeerinfo()))
            assert_equal(node.listbanned(), [])

        self.log.info("This version reads the blocks again after a reindex")
        tip = new.getbestblockhash()
        self.stop_node(0)
        self.start_node(0, ["-reindex", "-checklevel=4", "-checkblocks=0"])
        connect_nodes_bi(self.nodes, 0, 1)
        self.sync_blocks()
        assert_equal(new.getbestblockhash(), tip)
        assert new.verifychain(4, 0)


if __name__ == '__main__':
    PreviousReleaseCommitmentsTest().main()
