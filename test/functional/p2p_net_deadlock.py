#!/usr/bin/env python3
# Copyright (c) 2023 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test that a node still receives data from a peer that doesn't read what the node sends.

If a node didn't read while its own data waits to be sent, two nodes that both have a lot to send would wait for each
other forever.

Also test that a node drops such a peer if it resets the connection while the node has stopped reading too. With epoll,
the node is only told once about the reset. If it then read a part of the waiting data, but not the error behind it, the
peer would stay until the timeout of 20 minutes.

Each way to wait for socket events has its own code in the node, so the test runs with all of them.
"""

import socket
import struct

from test_framework.messages import CBlockLocator, msg_getheaders
from test_framework.mininode import P2PInterface, network_thread_join, network_thread_start
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import supported_socket_events, wait_until

LARGE_MESSAGE_SIZE = 1000000
# More than -maxreceivebuffer (5 MB) and the socket buffers of both sides
NUM_LARGE_MESSAGES = 20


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
        for mode in supported_socket_events():
            self.log.info("Test with -socketevents={}".format(mode))
            self.restart_node(0, ["-socketevents={}".format(mode)])
            self.check_mode(self.nodes[0])

    def check_mode(self, node):
        peer = node.add_p2p_connection(NotReadingPeer())
        network_thread_start()
        peer.wait_for_verack()
        peer.sync_with_ping()

        try:
            self.check_receiving(node, peer)
            self.check_reset(node, peer)
        finally:
            # A peer that doesn't read never notices that the node closes the connection, and its thread never ends
            peer.peer_disconnect()
            peer.wait_for_disconnect()
            network_thread_join()

    def wait_until_idle(self, node):
        """Wait until the node neither receives nor sends anything, and return the number of bytes it received."""
        previous = None

        def is_idle():
            nonlocal previous
            info = node.getpeerinfo()[0]
            before, previous = previous, (info["bytesrecv"], info["bytessent"])
            return before == previous
        wait_until(is_idle, timeout=120, sleep=2)
        return previous[0]

    def check_receiving(self, node, peer):
        self.log.info("Ask for more data than fits into the socket buffers, and don't read it")
        peer.reading = False
        request = msg_getheaders()
        request.locator = CBlockLocator()
        request.locator.vHave = [int(node.getblockhash(0), 16)]
        for _ in range(3000):
            peer.send_message(request)

        # The node can receive all requests before it answers them, so it's only idle when it doesn't send anymore either
        received = self.wait_until_idle(node)

        self.log.info("Check that the node still receives data")
        peer.send_message(msg_unknown())
        wait_until(lambda: node.getpeerinfo()[0]["bytesrecv"] >= received + LARGE_MESSAGE_SIZE, timeout=60)

    def check_reset(self, node, peer):
        self.log.info("Send more than the node accepts, until it stops reading")
        received = node.getpeerinfo()[0]["bytesrecv"]
        for _ in range(NUM_LARGE_MESSAGES):
            peer.send_message(msg_unknown())
        assert self.wait_until_idle(node) < received + NUM_LARGE_MESSAGES * LARGE_MESSAGE_SIZE

        self.log.info("Reset the connection and check that the node drops the peer")
        peer.socket.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        peer.peer_disconnect()
        peer.wait_for_disconnect()
        wait_until(lambda: len(node.getpeerinfo()) == 0, timeout=30)


if __name__ == '__main__':
    NetDeadlockTest().main()
