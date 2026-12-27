#!/usr/bin/env python3
# Copyright (c) 2021 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test ThreadDNSAddressSeed logic for querying DNS seeds.

Regtest has no DNS seeds, so this never sends a DNS query.
"""

import os
import time

from test_framework.messages import CAddress, NODE_NETWORK, msg_addr
from test_framework.mininode import P2PInterface, network_thread_join, network_thread_start
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import get_chain_folder

QUERY = "Loading addresses from DNS seeds"
DISABLED = "DNS seeding disabled"


class P2PDNSSeeds(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1

    def run_test(self):
        self.init_arg_tests()
        self.known_addresses_test()

    def log_since_start(self):
        """Return what the node has written to its log since the last start"""
        node = self.nodes[0]
        path = os.path.join(node.datadir, get_chain_folder(node.datadir, self.chain), 'debug.log')
        with open(path, encoding='utf-8') as f:
            return f.read()[self.log_start:]

    def restart(self, args):
        self.stop_node(0)
        self.log_start = 0
        self.log_start = len(self.log_since_start())
        self.start_node(0, args)

    def init_arg_tests(self):
        fakeaddr = "fakenodeaddr.fakedomain.invalid."

        self.log.info("Check that setting -connect disables -dnsseed by default")
        with self.nodes[0].assert_debug_log([DISABLED]):
            self.restart(["-connect={}".format(fakeaddr)])

        self.log.info("Check that running -connect and -dnsseed means DNS logic runs")
        with self.nodes[0].assert_debug_log([QUERY]):
            self.restart(["-connect={}".format(fakeaddr), "-dnsseed=1"])

        self.log.info("Check that -dnsseed=0 means that it doesn't")
        with self.nodes[0].assert_debug_log([DISABLED]):
            self.restart(["-dnsseed=0"])
        assert QUERY not in self.log_since_start()

        self.log.info("Check that a node without addresses doesn't wait")
        with self.nodes[0].assert_debug_log([QUERY], timeout=5):
            self.restart([])

    def known_addresses_test(self):
        node = self.nodes[0]

        # The node saves the address when it stops
        peer = node.add_p2p_connection(P2PInterface())
        network_thread_start()
        peer.wait_for_verack()
        addr = CAddress()
        addr.time = self.mocktime
        addr.nServices = NODE_NETWORK
        addr.ip = "192.0.0.8"
        addr.port = 12455
        msg = msg_addr()
        msg.addrs = [addr]
        with node.assert_debug_log(['Added 1 addresses from 127.0.0.1']):
            peer.send_and_ping(msg)
        node.disconnect_p2ps()
        network_thread_join()

        self.log.info("Check that a node with addresses waits 11 seconds before it queries DNS seeds")
        with node.assert_debug_log([QUERY], timeout=30):
            self.restart([])
            time.sleep(5)
            assert QUERY not in self.log_since_start()

        self.log.info("Check that it doesn't wait if -forcednsseed is set")
        with node.assert_debug_log([QUERY], timeout=5):
            self.restart(["-forcednsseed"])


if __name__ == '__main__':
    P2PDNSSeeds().main()
