#!/usr/bin/env python3
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the limits for messages from other nodes.

- A spork or governance vote with an oversized signature disconnects the peer.
"""

import struct

from test_framework.messages import ser_compact_size, ser_uint256
from test_framework.mininode import P2PInterface, network_thread_join, network_thread_start
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import force_finish_mnsync

MAX_SIZE = 0x02000000


class msg_raw():
    def __init__(self, command, payload):
        self.command = command
        self.payload = payload

    def serialize(self):
        return self.payload


class MessageLimitsTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1

    def connect_peer(self):
        self.nodes[0].disconnect_p2ps()
        network_thread_join()
        peer = self.nodes[0].add_p2p_connection(P2PInterface())
        network_thread_start()
        peer.wait_for_verack()
        return peer

    def test_oversized_signatures(self):
        # Governance messages are ignored before the sync is finished
        force_finish_mnsync(self.nodes[0])
        spork = struct.pack("<iqq", 10001, 0, 1700000000)
        vote = ser_uint256(1) + struct.pack("<I", 0) + ser_uint256(1) + struct.pack("<iiq", 1, 1, 1700000000)
        for command, header in ((b"spork", spork), (b"govobjvote", vote)):
            self.log.info("Oversized signature in {}".format(command.decode()))
            peer = self.connect_peer()
            peer.send_message(msg_raw(command, header + ser_compact_size(MAX_SIZE)))
            peer.wait_for_disconnect(timeout=30)
            self.nodes[0].getblockcount()

    def run_test(self):
        self.test_oversized_signatures()


if __name__ == '__main__':
    MessageLimitsTest().main()
