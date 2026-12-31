#!/usr/bin/env python3
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the limits for messages from other nodes.

- A spork or governance vote with an oversized signature disconnects the peer.
- The same for an oversized bloom filter, or one with too many hash functions.
- Addresses are processed at a limited rate (bitcoin#22387).
- Many blocks in one inv get only one answer (bitcoin#18962).
- A negative time in a version message doesn't overflow (CVE-2024-52912).
"""

import random
import struct
import time

from test_framework.messages import CAddress, CInv, msg_addr, msg_inv, ser_compact_size, ser_uint256
from test_framework.mininode import P2PInterface, network_thread_join, network_thread_start
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, force_finish_mnsync

MAX_SIZE = 0x02000000


class msg_raw():
    def __init__(self, command, payload):
        self.command = command
        self.payload = payload

    def serialize(self):
        return self.payload


class P2PNegativeTime(P2PInterface):
    def _log_message(self, direction, msg):
        pass  # Python can't print this time

    def send_message(self, message, pushbuf=False):
        if message.command == b"version":
            message.nTime = -2**63 + int(time.time())
        super().send_message(message, pushbuf)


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

    def test_bloom_filters(self):
        oversized = ser_compact_size(MAX_SIZE)
        too_many_hashes = ser_compact_size(1) + b"\x01" + struct.pack("<IIB", 0xffffffff, 0, 0)
        for command, payload in ((b"filterload", oversized), (b"filteradd", oversized), (b"filterload", too_many_hashes),
                                 (b"govsync", ser_uint256(1) + oversized), (b"govsync", ser_uint256(1) + too_many_hashes)):
            self.log.info("Bad bloom filter in {}".format(command.decode()))
            peer = self.connect_peer()
            peer.send_message(msg_raw(command, payload))
            peer.wait_for_disconnect(timeout=30)
            self.nodes[0].getblockcount()

    def test_block_invs(self):
        self.log.info("Many blocks in one inv")
        self.nodes[0].generate(1)  # leave the initial block download
        peer = self.connect_peer()
        peer.wait_for_getheaders()  # the node asks every new peer once
        peer.sync_with_ping()
        before = peer.message_count["getheaders"]
        hashes = list(range(1, 1001))
        peer.send_and_ping(msg_inv([CInv(2, h) for h in hashes]))
        assert_equal(peer.message_count["getheaders"], before + 1)
        assert_equal(peer.last_message["getheaders"].hashstop, hashes[-1])

    def send_addrs(self, peer, count, processed, rate_limited):
        msg = msg_addr()
        for i in range(count):
            addr = CAddress()
            addr.time = self.now
            addr.nServices = 1
            addr.ip = "{}.{}.{}.{}".format(random.randrange(128, 169), *(random.randrange(1, 255) for _ in range(3)))
            addr.port = 12455
            msg.addrs.append(addr)
        peer.send_and_ping(msg)
        info = self.nodes[0].getpeerinfo()[0]
        assert_equal(info['addr_processed'], processed)
        assert_equal(info['addr_rate_limited'], rate_limited)

    def test_addr_rate_limit(self):
        self.log.info("Rate limit of addresses")
        node = self.nodes[0]
        self.now = int(time.time())
        node.setmocktime(self.now)
        peer = self.connect_peer()

        # An inbound peer can announce itself at once, the rest is dropped
        self.send_addrs(peer, 600, 1, 599)
        self.send_addrs(peer, 10, 1, 609)

        # One more address every 10 seconds
        self.now += 100
        node.setmocktime(self.now)
        self.send_addrs(peer, 200, 11, 799)

        # Never more than 1000 at once
        self.now += 100000
        node.setmocktime(self.now)
        self.send_addrs(peer, 1000, 1011, 799)
        self.send_addrs(peer, 10, 1011, 809)

        self.log.info("Whitelisted peers are not limited")
        self.restart_node(0, ["-whitelist=127.0.0.1", "-mocktime={}".format(self.now)])
        peer = self.connect_peer()
        self.send_addrs(peer, 600, 600, 0)

    def test_negative_time(self):
        self.log.info("Negative time in version")
        self.nodes[0].setmocktime(self.now)
        self.nodes[0].disconnect_p2ps()
        network_thread_join()
        peer = self.nodes[0].add_p2p_connection(P2PNegativeTime())
        network_thread_start()
        peer.wait_for_verack()
        # The time counts as 0, so the offset is only as large as the time itself
        assert_equal(self.nodes[0].getpeerinfo()[0]['timeoffset'], -self.now)

    def run_test(self):
        self.test_oversized_signatures()
        self.test_bloom_filters()
        self.test_block_invs()
        self.test_addr_rate_limit()
        self.test_negative_time()


if __name__ == '__main__':
    MessageLimitsTest().main()
