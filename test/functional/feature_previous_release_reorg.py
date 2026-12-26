#!/usr/bin/env python3
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test that this version and the previous release agree after a network split.

Both nodes mine while they are disconnected, across the activation of DIP3 and DIP8 and after it.
When they are connected again, the longer chain has to win on both, whoever mined it.
"""

from test_framework.test_framework import BitcoinTestFramework, PREVIOUS_RELEASE
from test_framework.util import assert_equal, connect_nodes_bi, disconnect_nodes

# DIP3 and DIP8 on regtest
ACTIVATION_HEIGHT = 432


class PreviousReleaseReorgTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 2
        # Regtest's LLMQ_TEST_V17 starts with DIP0020. No other network has it, and the previous release doesn't know it
        self.extra_args = [["-vbparams=dip0020:999999999999:999999999999"], []]

    def setup_network(self):
        self.skip_if_no_previous_releases()
        self.add_release_nodes([None, PREVIOUS_RELEASE], extra_args=self.extra_args)
        self.start_nodes()
        connect_nodes_bi(self.nodes, 0, 1)

    def split_and_join(self, loser, winner):
        """Both nodes mine alone, the winner mines the longer chain"""
        disconnect_nodes(self.nodes[0], 1)
        disconnect_nodes(self.nodes[1], 0)
        start = loser.getblockcount()
        txid = loser.sendtoaddress(loser.getnewaddress(), 1)
        lost = loser.generate(7)
        assert txid in loser.getblock(lost[0])["tx"]
        won = winner.generate(12)
        assert_equal(loser.getbestblockhash(), lost[-1])

        connect_nodes_bi(self.nodes, 0, 1)
        self.sync_blocks()
        for node in self.nodes:
            assert_equal(node.getbestblockhash(), won[-1])
            assert_equal(node.getblockcount(), start + 12)
            assert_equal(node.listbanned(), [])
            assert_equal([peer["banscore"] for peer in node.getpeerinfo()], [0] * len(node.getpeerinfo()))
        assert_equal(loser.getblock(lost[0])["confirmations"], -1)

        # The transaction of the lost chain isn't lost. It isn't announced again, so the same node mines it.
        assert txid in loser.getrawmempool()
        self.bump_mocktime(601)
        block_hash = loser.generate(1)[0]
        self.sync_blocks()
        assert txid in winner.getblock(block_hash)["tx"]

    def run_test(self):
        new, old = self.nodes
        new.generate(5)
        self.sync_blocks()
        old.generate(5)
        self.sync_blocks()
        new.generate(ACTIVATION_HEIGHT - 5 - 10)
        self.sync_blocks()
        assert_equal(new.getblockcount(), ACTIVATION_HEIGHT - 5)

        self.log.info("Split across DIP3 and DIP8, the previous release wins")
        self.split_and_join(loser=new, winner=old)
        assert_equal(new.getblock(new.getbestblockhash(), 2)["tx"][0]["type"], 5)

        self.log.info("Split after DIP3 and DIP8, this version wins")
        self.split_and_join(loser=old, winner=new)

        self.log.info("Both go back over the activation and follow the chain again")
        # A block before the first split, so that there is no other branch to go to
        height = ACTIVATION_HEIGHT - 7
        block_hash = new.getblockhash(height)
        tip = new.getbestblockhash()
        for node in self.nodes:
            node.invalidateblock(block_hash)
            assert_equal(node.getblockcount(), height - 1)
            node.reconsiderblock(block_hash)
            assert_equal(node.getbestblockhash(), tip)


if __name__ == '__main__':
    PreviousReleaseReorgTest().main()
