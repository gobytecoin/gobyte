#!/usr/bin/env python3
# Copyright (c) 2023 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test that a node still receives data from a peer that doesn't read what the node sends.

If a node didn't read while its own data waits to be sent, two nodes that both have a lot to send would wait for each
other forever.
"""

from test_framework.messages import CBlockLocator, msg_getheaders
from test_framework.mininode import P2PInterface, network_thread_start
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import wait_until

LARGE_MESSAGE_SIZE = 1000000


class msg_unknown():
    command = b"unknown"

    def serialize(self):
        return b"\x00" * LARGE_MESSAGE_SIZE


class NotReadingPeer(P2PInterface):
    reading = True

    def readable(self):
        return self.reading


class NetDeadlockTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1

    def run_test(self):
        node = self.nodes[0]
        peer = node.add_p2p_connection(NotReadingPeer())
        network_thread_start()
        peer.wait_for_verack()
        peer.sync_with_ping()

        try:
            self.check_receiving(node, peer)
        finally:
            # A peer that doesn't read never notices that the node closes the connection, and its thread never ends
            peer.peer_disconnect()
            peer.wait_for_disconnect()

    def check_receiving(self, node, peer):
        self.log.info("Ask for more data than fits into the socket buffers, and don't read it")
        peer.reading = False
        request = msg_getheaders()
        request.locator = CBlockLocator()
        request.locator.vHave = [int(node.getblockhash(0), 16)]
        for _ in range(3000):
            peer.send_message(request)

        # The node can receive all requests before it answers them, so it's only idle when it doesn't send anymore either
        previous = None

        def is_idle():
            nonlocal previous
            info = node.getpeerinfo()[0]
            before, previous = previous, (info["bytesrecv"], info["bytessent"])
            return before == previous
        wait_until(is_idle, timeout=120, sleep=2)

        self.log.info("Check that the node still receives data")
        received = previous[0]
        peer.send_message(msg_unknown())
        wait_until(lambda: node.getpeerinfo()[0]["bytesrecv"] >= received + LARGE_MESSAGE_SIZE, timeout=60)


if __name__ == '__main__':
    NetDeadlockTest().main()
