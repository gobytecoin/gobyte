#!/usr/bin/env python3
# Copyright (c) 2022 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test initial headers download

Test that we only try to initially sync headers from one peer (until our chain
is close to caught up), and that each block announcement results in only one
additional peer receiving a getheaders message.
"""

import random

from test_framework.messages import CInv, msg_headers, msg_inv
from test_framework.mininode import P2PInterface, mininode_lock, network_thread_start
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal


class HeadersSyncTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1

    def setup_chain(self):
        super().setup_chain()
        # The test needs a tip that is much older than the current time. The
        # framework sets the time to that of the genesis block, so undo that.
        self.disable_mocktime()

    def announce_random_block(self, peers):
        new_block_announcement = msg_inv(inv=[CInv(2, random.randrange(1 << 256))])
        for p in peers:
            p.send_and_ping(new_block_announcement)

    def take_getheaders(self, peers):
        """Return the peers that received a getheaders since the last call, and answer it"""
        for p in peers:
            # The node can send a getheaders right after the first pong
            p.sync_with_ping()
            p.sync_with_ping()
        with mininode_lock:
            receivers = [p for p in peers if p.last_message.pop("getheaders", None)]
        for p in receivers:
            p.send_and_ping(msg_headers())  # the node knows all headers of this peer
        return receivers

    def run_test(self):
        self.log.info("Connect three peers to node0")
        # The network thread has to start after all connections were made, so
        # the node picks one of the three
        all_peers = [self.nodes[0].add_p2p_connection(P2PInterface()) for _ in range(3)]
        network_thread_start()
        for p in all_peers:
            p.wait_for_verack()

        self.log.info("Check that exactly 1 of them receives a getheaders")
        receivers = self.take_getheaders(all_peers)
        assert_equal(len(receivers), 1)
        sync_peer = receivers[0]
        others = [p for p in all_peers if p != sync_peer]

        self.log.info("Have all peers announce a new block")
        self.announce_random_block(all_peers)

        self.log.info("Check that the first peer and exactly 1 of the others receive a getheaders in response")
        receivers = self.take_getheaders(all_peers)
        assert_equal(len(receivers), 2)
        assert sync_peer in receivers
        others = [p for p in others if p not in receivers]
        assert_equal(len(others), 1)

        self.log.info("Announce another new block, from all peers")
        self.announce_random_block(all_peers)

        self.log.info("Check that the first peer and the remaining peer receive a getheaders")
        receivers = self.take_getheaders(all_peers)
        assert_equal(len(receivers), 2)
        assert sync_peer in receivers
        assert others[0] in receivers

        self.log.info("Announce a third block, from all peers")
        self.announce_random_block(all_peers)

        self.log.info("Check that only the first peer receives a getheaders")
        assert_equal(self.take_getheaders(all_peers), [sync_peer])


if __name__ == '__main__':
    HeadersSyncTest().main()
