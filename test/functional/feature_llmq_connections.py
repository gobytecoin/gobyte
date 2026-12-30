#!/usr/bin/env python3
# Copyright (c) 2015-2021 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

import os

from test_framework.test_framework import GoByteTestFramework
from test_framework.util import *

'''
feature_llmq_connections.py

Checks intra quorum connections

'''

class LLMQConnections(GoByteTestFramework):
    def set_test_params(self):
        self.set_gobyte_test_params(15, 14, fast_dip3_enforcement=True)
        self.set_gobyte_llmq_test_params(5, 3)

    def run_test(self):
        self.nodes[0].spork("SPORK_17_QUORUM_DKG_ENABLED", 0)
        self.wait_for_sporks_same()

        q = self.mine_quorum()

        self.log.info("checking for old intra quorum connections")
        total_count = 0
        for mn in self.get_quorum_masternodes(q):
            count = self.get_mn_connection_count(mn.node)
            total_count += count
            assert_greater_than_or_equal(count, 2)
        assert(total_count < 40)

        self.check_reconnects(2)

        self.log.info("Activating SPORK_23_QUORUM_POSE")
        self.nodes[0].spork("SPORK_23_QUORUM_POSE", 0)
        self.wait_for_sporks_same()

        self.log.info("mining one block and waiting for all members to connect to each other")
        self.nodes[0].generate(1)
        for mn in self.get_quorum_masternodes(q):
            self.wait_for_mnauth(mn.node, 4)

        self.log.info("mine a new quorum and verify that all members connect to each other")
        q = self.mine_quorum()

        self.log.info("checking that all MNs got probed")
        for mn in self.get_quorum_masternodes(q):
            wait_until(lambda: self.get_mn_probe_count(mn.node, q, False) == 4)

        self.log.info("checking that probes age")
        self.bump_mocktime(60)
        for mn in self.get_quorum_masternodes(q):
            wait_until(lambda: self.get_mn_probe_count(mn.node, q, False) == 0)

        self.log.info("mine a new quorum and re-check probes")
        q = self.mine_quorum()
        for mn in self.get_quorum_masternodes(q):
            wait_until(lambda: self.get_mn_probe_count(mn.node, q, True) == 4)

        self.log.info("Activating SPORK_21_QUORUM_ALL_CONNECTED")
        self.nodes[0].spork("SPORK_21_QUORUM_ALL_CONNECTED", 0)
        self.wait_for_sporks_same()

        self.check_reconnects(4)

        self.log.info("check that old masternode connections are dropped")
        q = self.mine_quorum()
        members = self.get_quorum_masternodes(q)
        # llmq_test keeps the connections of the last 3 quorums, see keepOldConnections
        for _ in range(2):
            self.mine_quorum()
        assert not self.removed_connections(members, q)
        self.mine_quorum()
        # With all members connected, 10 connections are divided among 5 members, so at least 4 of them have an outbound one
        wait_until(lambda: self.removed_connections(members, q) >= 4, timeout=30)

        self.check_watch_existing_connections()

    def removed_connections(self, members, q):
        count = 0
        for mn in members:
            with open(os.path.join(mn.node.datadir, self.chain, 'debug.log'), encoding='utf-8') as log:
                count += f'removing masternodes quorum connections for quorum {q}' in log.read()
        return count

    def check_watch_existing_connections(self):
        self.log.info("check that a watching node subscribes on connections that it already has")
        # With -connect the node doesn't open any masternode connections itself
        self.restart_node(0, extra_args=self.extra_args[0] + ["-watchquorums", "-connect=0"])
        force_finish_mnsync(self.nodes[0])
        for mn in self.mninfo:
            connect_nodes(mn.node, 0)
        self.wait_for_mnauth(self.nodes[0], len(self.mninfo))
        assert_equal(self.get_qwatch_bytes(), [])

        self.nodes[0].generate(1)
        wait_until(lambda: len(self.get_qwatch_bytes()) > 0)
        self.nodes[0].generate(1)
        self.sync_all()
        # Only once per connection, and the message is only a header
        assert_equal(set(self.get_qwatch_bytes()), {24})

    def get_qwatch_bytes(self):
        received = [p["bytesrecv_per_msg"].get("qwatch", 0) for mn in self.mninfo for p in mn.node.getpeerinfo()]
        return [r for r in received if r > 0]

    def check_reconnects(self, expected_connection_count):
        self.log.info("disable and re-enable networking on all masternodes")
        for mn in self.mninfo:
            mn.node.setnetworkactive(False)
        for mn in self.mninfo:
            wait_until(lambda: len(mn.node.getpeerinfo()) == 0)
        for mn in self.mninfo:
            mn.node.setnetworkactive(True)
        self.bump_mocktime(60)

        self.log.info("verify that all masternodes re-connected")
        for q in self.nodes[0].quorum('list')['llmq_test']:
            for mn in self.get_quorum_masternodes(q):
                self.wait_for_mnauth(mn.node, expected_connection_count)

        # Also re-connect non-masternode connections
        for i in range(1, len(self.nodes)):
            connect_nodes(self.nodes[i], 0)
            self.nodes[i].ping()
        # wait for ping/pong so that we can be sure that spork propagation works
        time.sleep(1) # needed to make sure we don't check before the ping is actually sent (fPingQueued might be true but SendMessages still not called)
        for i in range(1, len(self.nodes)):
            wait_until(lambda: all('pingwait' not in peer for peer in self.nodes[i].getpeerinfo()))

    def get_mn_connection_count(self, node):
        peers = node.getpeerinfo()
        count = 0
        for p in peers:
            if 'verified_proregtx_hash' in p and p['verified_proregtx_hash'] != '':
                count += 1
        return count

    def get_mn_probe_count(self, node, q, check_peers):
        count = 0
        mnList = node.protx('list', 'registered', 1)
        peerList = node.getpeerinfo()
        mnMap = {}
        peerMap = {}
        for mn in mnList:
            mnMap[mn['proTxHash']] = mn
        for p in peerList:
            if 'verified_proregtx_hash' in p and p['verified_proregtx_hash'] != '':
                peerMap[p['verified_proregtx_hash']] = p
        for mn in self.get_quorum_masternodes(q):
            pi = mnMap[mn.proTxHash]
            if pi['metaInfo']['lastOutboundSuccessElapsed'] < 60:
                count += 1
            elif check_peers and mn.proTxHash in peerMap:
                count += 1
        return count


if __name__ == '__main__':
    LLMQConnections().main()
