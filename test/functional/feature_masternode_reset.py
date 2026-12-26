#!/usr/bin/env python3
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""Test the masternode reset.

Most masternodes are offline and nobody bans them. At the height of the reset, every masternode that was neither
registered nor updated in the window before gets banned, and smaller quorums take over ChainLocks and InstantSend.
"""

from test_framework.test_framework import GoByteTestFramework
from test_framework.util import assert_equal, connect_nodes, p2p_port, sync_blocks, wait_until

RESET_HEIGHT = 400
RESET_WINDOW = 30


class MasternodeResetTest(GoByteTestFramework):
    def set_test_params(self):
        # 7 masternodes, 3 of them stay online. A quorum of 7 needs 5 members.
        extra_args = [["-mnresetparams=%d:%d" % (RESET_HEIGHT, RESET_WINDOW)]] * 8
        self.set_gobyte_test_params(8, 7, extra_args=extra_args, fast_dip3_enforcement=True)
        self.set_gobyte_llmq_test_params(7, 5)

    def update_service(self, mn):
        # The same address as before, only to show that the masternode is active
        addr = self.nodes[0].getnewaddress()
        self.nodes[0].sendtoaddress(addr, 0.1)
        port = p2p_port(mn.nodeIdx)
        self.nodes[0].protx('update_service', mn.proTxHash, '127.0.0.1:%d' % port, mn.keyOperator, "", addr)

    def mine(self, count, nodes):
        # Make transactions old enough to be mined without InstantSend locks
        self.bump_mocktime(60 * 10 + 1, nodes=nodes)
        self.nodes[0].generate(count)
        sync_blocks(nodes)

    def mine_until(self, height, nodes):
        while self.nodes[0].getblockcount() < height:
            self.mine(min(10, height - self.nodes[0].getblockcount()), nodes)
        assert_equal(self.nodes[0].getblockcount(), height)

    def enabled_masternodes(self, node):
        return set(node.protx('list', 'valid'))

    def run_test(self):
        node = self.nodes[0]
        online = self.mninfo[:3]
        offline = self.mninfo[3:]
        all_hashes = {mn.proTxHash for mn in self.mninfo}
        online_hashes = {mn.proTxHash for mn in online}

        self.activate_dip8()
        node.spork("SPORK_17_QUORUM_DKG_ENABLED", 0)
        self.wait_for_sporks_same()

        self.log.info("Quorums and ChainLocks work while all masternodes are online")
        for _ in range(2):
            self.mine_quorum()
        self.wait_for_chainlocked_block_all_nodes(node.generate(1)[0])
        assert 'llmq_12_67' not in node.quorum('list')

        self.log.info("Most masternodes go offline. No quorum forms anymore, so nobody bans them.")
        for mn in offline:
            self.stop_node(mn.nodeIdx)
        nodes = [node] + [mn.node for mn in online]
        assert node.getblockcount() < RESET_HEIGHT - RESET_WINDOW - 24
        quorums = node.quorum('list')['llmq_test']
        self.mine_until(RESET_HEIGHT - RESET_WINDOW, nodes)
        assert_equal(node.quorum('list')['llmq_test'], quorums)
        assert_equal(self.enabled_masternodes(node), all_hashes)
        self.wait_for_chainlocked_block(node, node.getbestblockhash(), expected=False, timeout=5)

        self.log.info("The active masternodes send an update in the window")
        for mn in online:
            self.update_service(mn)
        self.mine(1, nodes)
        self.mine_until(RESET_HEIGHT - 1, nodes)
        assert_equal(self.enabled_masternodes(node), all_hashes)

        self.log.info("The reset bans the masternodes that didn't")
        self.mine(1, nodes)
        for n in nodes:
            assert_equal(self.enabled_masternodes(n), online_hashes)
        for mn in offline:
            assert_equal(node.protx('info', mn.proTxHash)['state']['PoSeBanHeight'], RESET_HEIGHT)

        self.log.info("Disconnecting the block of the reset undoes it")
        reset_block = node.getbestblockhash()
        node.invalidateblock(reset_block)
        assert_equal(self.enabled_masternodes(node), all_hashes)
        node.reconsiderblock(reset_block)
        assert_equal(node.getbestblockhash(), reset_block)
        assert_equal(self.enabled_masternodes(node), online_hashes)

        self.log.info("The remaining masternodes form the new quorums")
        self.llmq_name = 'llmq_12_67'
        self.llmq_type = 64
        self.llmq_size = 3
        self.llmq_threshold = 2
        for _ in range(2):
            self.mine_quorum(mninfos_online=online, mninfos_valid=online)
        assert_equal(self.enabled_masternodes(node), online_hashes)
        # The old quorums need more members than are left, so no new one was mined
        assert_equal(node.quorum('list')['llmq_test'], quorums)

        self.log.info("ChainLocks and InstantSend work again")
        block_hash = node.generate(1)[0]
        for n in nodes:
            self.wait_for_chainlocked_block(n, block_hash)
        txid = node.sendtoaddress(node.getnewaddress(), 1)
        self.bump_mocktime(30, nodes=nodes)  # transactions are announced with a delay
        for n in nodes:
            self.wait_for_instantlock(txid, n)
        self.bump_mocktime(1, nodes=nodes)
        block_hash = node.generate(1)[0]
        assert txid in node.getblock(block_hash)['tx']
        self.wait_for_chainlocked_block(node, block_hash)

        self.log.info("A banned masternode comes back with an update")
        mn = offline[0]
        self.start_masternode(mn)
        connect_nodes(mn.node, 0)
        self.update_service(mn)
        self.mine(1, nodes + [mn.node])
        assert_equal(self.enabled_masternodes(node), online_hashes | {mn.proTxHash})

        self.log.info("A node that validates the chain again gets the same masternode list")
        self.stop_node(0)
        self.start_node(0, extra_args=self.extra_args[0] + ["-reindex"])
        wait_until(lambda: self.nodes[0].getblockcount() == mn.node.getblockcount(), timeout=60)
        assert_equal(self.nodes[0].getbestblockhash(), mn.node.getbestblockhash())
        assert_equal(self.enabled_masternodes(self.nodes[0]), online_hashes | {mn.proTxHash})


if __name__ == '__main__':
    MasternodeResetTest().main()
