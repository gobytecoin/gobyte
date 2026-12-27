#!/usr/bin/env python3
# Copyright (c) 2020 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test addr relay."""

from test_framework.messages import CAddress, NODE_NETWORK, msg_addr
from test_framework.mininode import P2PInterface, mininode_lock, network_thread_start
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, wait_until

NUM_ADDRS = 10


class AddrReceiver(P2PInterface):
    def __init__(self):
        super().__init__()
        self.received = []

    def on_addr(self, message):
        self.received += [(addr.nServices, addr.ip, addr.port) for addr in message.addrs]


class AddrTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1
        # Other peers may only announce one address at once, see p2p_message_limits.py
        self.extra_args = [["-whitelist=127.0.0.1"]]

    def run_test(self):
        node = self.nodes[0]
        addrs = []
        for i in range(NUM_ADDRS):
            addr = CAddress()
            addr.time = self.mocktime + i
            addr.nServices = NODE_NETWORK
            addr.ip = "123.123.123.{}".format(i)
            addr.port = 12455 + i
            addrs.append(addr)

        self.log.info('Create connection that sends addr messages')
        addr_source = node.add_p2p_connection(P2PInterface())
        addr_receiver = node.add_p2p_connection(AddrReceiver())
        network_thread_start()
        addr_source.wait_for_verack()
        addr_receiver.wait_for_verack()

        self.log.info('Send too-large addr message')
        msg = msg_addr()
        msg.addrs = addrs * 101
        with node.assert_debug_log(['message addr size() = 1010']):
            addr_source.send_and_ping(msg)

        self.log.info('Check that addr message content is relayed and added to addrman')
        msg.addrs = addrs
        with node.assert_debug_log(['Added {} addresses from 127.0.0.1: 0 tried'.format(NUM_ADDRS)]):
            addr_source.send_and_ping(msg)
        # Each peer gets its addresses at random times, 30 seconds apart on average. This time can't be mocked.
        wait_until(lambda: len(addr_receiver.received) >= NUM_ADDRS, timeout=600, lock=mininode_lock)
        assert_equal(sorted(addr_receiver.received), sorted((a.nServices, a.ip, a.port) for a in addrs))


if __name__ == '__main__':
    AddrTest().main()
