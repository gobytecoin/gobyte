#!/usr/bin/env python3
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test that a node notices when a peer sends its last data and closes the connection at the same time.

With epoll, the node is only told once that something happened on a socket. If it read the last data and then waited for
the next event, it would never notice that the peer has closed the connection.

Each way to wait for socket events has its own code in the node, so the test runs with all of them.
"""

import socket
import struct

from test_framework.messages import hash256, msg_version
from test_framework.mininode import MAGIC_BYTES
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import p2p_port, supported_socket_events, wait_until

NUM_PEERS = 20


def build(message):
    data = message.serialize()
    header = struct.pack("<4s12sI", MAGIC_BYTES["regtest"], message.command, len(data))
    return header + hash256(data)[:4] + data


class DisconnectEofTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1

    def run_test(self):
        for mode in supported_socket_events():
            self.log.info("Test with -socketevents={}".format(mode))
            self.restart_node(0, ["-socketevents={}".format(mode)])
            self.check_mode(self.nodes[0])

    def check_mode(self, node):
        version = build(msg_version())

        self.log.info("Send a message and close the sending side of the connection at once")
        peers = []
        for _ in range(NUM_PEERS):
            sock = socket.create_connection(("127.0.0.1", p2p_port(0)), timeout=10)
            # Hold the message back, so that it arrives together with the end of the connection
            if hasattr(socket, "TCP_CORK"):
                sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_CORK, 1)
            sock.sendall(version)
            sock.shutdown(socket.SHUT_WR)
            peers.append(sock)

        self.log.info("Check that the node disconnects all peers")
        wait_until(lambda: node.getnettotals()["totalbytesrecv"] >= NUM_PEERS * len(version), timeout=30)
        wait_until(lambda: len(node.getpeerinfo()) == 0, timeout=30)
        for sock in peers:
            sock.close()


if __name__ == '__main__':
    DisconnectEofTest().main()
