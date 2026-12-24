#!/usr/bin/env python3
# Copyright (c) 2020 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test that an invalid getdata doesn't stop the node from answering later ones."""

from collections import defaultdict

from test_framework.messages import CInv, msg_getdata
from test_framework.mininode import P2PInterface, mininode_lock, network_thread_start
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import wait_until


class P2PStoreBlock(P2PInterface):
    def __init__(self):
        super().__init__()
        self.blocks = defaultdict(int)

    def on_block(self, message):
        message.block.calc_sha256()
        self.blocks[message.block.sha256] += 1


class GetdataTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1

    def run_test(self):
        peer = self.nodes[0].add_p2p_connection(P2PStoreBlock())
        network_thread_start()
        peer.wait_for_verack()

        self.log.info("Send a getdata with an invalid type, the node must still answer a ping")
        invalid_getdata = msg_getdata()
        invalid_getdata.inv.append(CInv(t=0, h=0))
        peer.send_and_ping(invalid_getdata)

        self.log.info("Get the tip block")
        best_block = int(self.nodes[0].getbestblockhash(), 16)
        good_getdata = msg_getdata()
        good_getdata.inv.append(CInv(t=2, h=best_block))
        peer.send_and_ping(good_getdata)
        wait_until(lambda: peer.blocks[best_block] == 1, timeout=30, lock=mininode_lock)


if __name__ == '__main__':
    GetdataTest().main()
