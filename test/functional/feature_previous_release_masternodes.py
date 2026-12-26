#!/usr/bin/env python3
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test quorums of masternodes with this version and the previous release, and the masternode reset.

Before the reset, masternodes of both versions create quorums together, and InstantSend and ChainLocks work on
all nodes. The previous release doesn't know the reset. It rejects the block that bans the inactive masternodes,
and follows the chain again after an upgrade.
"""

from test_framework.authproxy import JSONRPCException
from test_framework.test_framework import GoByteTestFramework, PREVIOUS_RELEASE
from test_framework.util import assert_equal, connect_nodes, p2p_port, sync_blocks, wait_until

RESET_HEIGHT = 760
RESET_WINDOW = 40


class PreviousReleaseMasternodesTest(GoByteTestFramework):
    def set_test_params(self):
        # Node 0 controls the test, node 1 is a normal node of the previous release, 2 to 5 are masternodes
        extra_args = [["-mnresetparams=%d:%d" % (RESET_HEIGHT, RESET_WINDOW),
                       # Regtest's LLMQ_TEST_V17 starts with DIP0020. No other network has it, and 0.16 doesn't know it
                       "-vbparams=dip0020:999999999999:999999999999"] for _ in range(6)]
        self.set_gobyte_test_params(6, 4, extra_args=extra_args)
        self.set_gobyte_llmq_test_params(4, 3)
        # The previous release activates DIP8 at this height, and it can't be changed there
        self.set_gobyte_dip8_activation(432)
        self.previous_release_nodes = {1, 4, 5}
        for i in self.previous_release_nodes:
            self.extra_args[i] = ["-llmqtestparams=4:3"]

    def setup_network(self):
        self.skip_if_no_previous_releases()
        super().setup_network()

    def add_nodes(self, num_nodes, extra_args=None, **kwargs):
        if "versions" in kwargs:  # called by add_release_nodes
            super().add_nodes(num_nodes, extra_args=extra_args, **kwargs)
            return
        first = len(self.nodes)
        self.add_release_nodes([PREVIOUS_RELEASE if first + i in self.previous_release_nodes else None for i in range(num_nodes)],
                               extra_args=extra_args)

    def wait_for_instantlocks(self, txids, nodes):
        """Nodes announce and request transactions with a delay, so the time has to go on"""
        def check_instantlocks():
            self.bump_mocktime(2, nodes=nodes)
            try:
                return all(node.getrawtransaction(txid, True)["instantlock"] for node in nodes for txid in txids)
            except JSONRPCException:
                return False
        wait_until(check_instantlocks, timeout=60, sleep=0.5)

    def check_locks(self, nodes):
        block_hash = self.nodes[0].generate(1)[0]
        for node in nodes:
            self.wait_for_chainlocked_block(node, block_hash, timeout=30)
        for sender in (nodes[0], nodes[1]):
            txid = sender.sendtoaddress(sender.getnewaddress(), 0.5)
            self.wait_for_instantlocks([txid], nodes)

    def run_test(self):
        node, old = self.nodes[:2]
        node.sendtoaddress(old.getnewaddress(), 10)
        node.spork("SPORK_17_QUORUM_DKG_ENABLED", 0)
        self.wait_for_sporks_same()

        self.log.info("Masternodes of both versions create quorums, ChainLocks and InstantSend locks")
        for _ in range(3):
            quorum = self.mine_quorum()
            for n in self.nodes:
                members = n.quorum("info", 100, quorum)["members"]
                assert_equal([member["valid"] for member in members], [True] * 4)
        self.check_locks(self.nodes)

        self.log.info("The same when all members of a quorum have to be connected")
        # Only one member recovers a signature then. Masternodes of the previous release ask for it over normal connections,
        # so they need some, like on a real network.
        for mn in self.mninfo:
            connect_nodes(old, mn.nodeIdx)
        node.spork("SPORK_21_QUORUM_ALL_CONNECTED", 1)
        self.wait_for_sporks_same()
        self.mine_quorum()
        self.check_locks(self.nodes)
        self.log.info("The previous release ignores a spork that it doesn't know")
        node.spork("SPORK_23_QUORUM_POSE", 0)
        wait_until(lambda: all(n.spork("show")["SPORK_23_QUORUM_POSE"] == 0 for n in self.nodes if n.version is None), timeout=30)
        self.check_locks(self.nodes)
        node.spork("SPORK_23_QUORUM_POSE", 4070908800)
        for n in self.nodes:
            assert_equal(n.listbanned(), [])
            assert_equal(len(n.protx("list", "valid")), 4)

        self.log.info("Three masternodes send an update in the window of the reset")
        assert node.getblockcount() < RESET_HEIGHT - RESET_WINDOW
        while node.getblockcount() < RESET_HEIGHT - RESET_WINDOW:
            self.bump_mocktime(1)
            node.generate(1)
        self.sync_blocks()
        for mn in self.mninfo[:3]:
            funds = node.getnewaddress()
            node.sendtoaddress(funds, 0.1)
            node.protx("update_service", mn.proTxHash, "127.0.0.1:%d" % p2p_port(mn.nodeIdx), mn.keyOperator, "", funds)
        self.bump_mocktime(601)
        while node.getblockcount() < RESET_HEIGHT - 1:
            self.bump_mocktime(1)
            node.generate(1)
        self.sync_blocks()
        before = node.getbestblockhash()

        self.log.info("The previous release rejects the block of the reset")
        reset_hash = node.generate(1)[0]
        new_nodes = [self.nodes[0], self.nodes[2], self.nodes[3]]
        old_nodes = [self.nodes[1], self.nodes[4], self.nodes[5]]
        sync_blocks(new_nodes)
        for n in new_nodes:
            assert_equal(set(n.protx("list", "valid")), {mn.proTxHash for mn in self.mninfo[:3]})
        for n in old_nodes:
            wait_until(lambda: any(tip["hash"] == reset_hash and tip["status"] == "invalid" for tip in n.getchaintips()), timeout=30)
            assert_equal(n.getbestblockhash(), before)
            assert_equal(len(n.protx("list", "valid")), 4)

        self.log.info("A node that is upgraded after the reset checks the rejected block again and follows")
        mn = self.mninfo[2]
        self.stop_node(mn.nodeIdx)
        self.nodes[mn.nodeIdx].args[0] = self.options.bitcoind
        self.nodes[mn.nodeIdx].version = None
        self.extra_args[mn.nodeIdx] = self.extra_args[3]
        self.start_masternode(mn)
        connect_nodes(mn.node, 0)
        node.generate(1)
        wait_until(lambda: mn.node.getbestblockhash() == node.getbestblockhash(), timeout=30)
        assert_equal(set(mn.node.protx("list", "valid")), {m.proTxHash for m in self.mninfo[:3]})


if __name__ == '__main__':
    PreviousReleaseMasternodesTest().main()
