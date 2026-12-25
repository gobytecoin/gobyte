#!/usr/bin/env python3
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""Test that InstantSend locks with invalid signatures are rejected."""

from decimal import Decimal
import time

from test_framework.messages import COutPoint, msg_islock
from test_framework.mininode import P2PInterface, network_thread_join, network_thread_start
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal


class InvalidISLockTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1
        self.setup_clean_chain = True
        # The spork address of regtest belongs to another key
        self.extra_args = [["-sporkkey=cYMtSnGZZKXEstrG9jqUw8TuKLPvK8ppMqfhw87ZPQzHGoMwnjuk", "-sporkaddr=nGJ8GucyGXWzCFiapA1pdc8xvrWppoVFMN"]]

    def run_test(self):
        node = self.nodes[0]
        node.generate(110)
        node.spork("SPORK_2_INSTANTSEND_ENABLED", 0)
        node.spork("SPORK_3_INSTANTSEND_BLOCK_FILTERING", 0)

        # All zeros can be decoded, but is not a valid signature. The other one can't be decoded.
        for sig in (b'\x00' * 96, b'\xff' * 96):
            utxo = node.listunspent()[0]
            peer = node.add_p2p_connection(P2PInterface())
            network_thread_start()
            peer.wait_for_verack()

            # Two locks in one batch: the second one isn't verified after the first one was invalid
            for vout in (utxo['vout'], utxo['vout'] + 1):
                peer.send_message(msg_islock([COutPoint(int(utxo['txid'], 16), vout)], 0x1234, sig))
            peer.sync_with_ping()
            # The locks are processed in another thread
            time.sleep(1)

            # Nobody locked the coin, so its owner can spend it
            raw = node.createrawtransaction([{'txid': utxo['txid'], 'vout': utxo['vout']}], {node.getnewaddress(): utxo['amount'] - Decimal('0.001')})
            txid = node.sendrawtransaction(node.signrawtransaction(raw)['hex'])
            assert_equal(node.getrawmempool(), [txid])
            assert_equal(node.getrawtransaction(txid, True)['instantlock'], False)
            block_hash = node.generate(1)[0]
            assert txid in node.getblock(block_hash)['tx']

            node.disconnect_p2ps()
            network_thread_join()


if __name__ == '__main__':
    InvalidISLockTest().main()
