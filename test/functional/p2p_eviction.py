#!/usr/bin/env python3
# Copyright (c) 2019 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test node eviction logic.

When the number of peers has reached the limit of maximum connections,
the next connecting inbound peer will trigger the eviction mechanism.
We cannot currently test the parts of the eviction logic that are based on
address/netgroup since in the current framework, all peers are connecting from
the same local address. See bitcoin#14210 for more info.
Therefore, this test is limited to the remaining protection criteria.
"""

import socket

from test_framework.blocktools import create_block, create_coinbase
from test_framework.messages import COIN, COutPoint, CTransaction, CTxIn, CTxOut, FromHex, ToHex, msg_tx
from test_framework.mininode import P2PDataStore, P2PInterface, mininode_lock, network_thread_start
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, hex_str_to_bytes, p2p_port, wait_until

MAX_CONNECTIONS = 30


class SlowP2PDataStore(P2PDataStore):
    # A peer that never answers a ping counts as slower than any peer that does
    def on_ping(self, message):
        pass


class SlowP2PInterface(P2PInterface):
    def on_ping(self, message):
        pass


class P2PEvict(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1
        # The choice of maxconnections=30 results in a maximum of 21 inbound connections
        # (30 - 8 outbound - 1 feeler). 20 inbound peers are protected from eviction:
        # 4 by netgroup, 4 that sent us blocks, 4 that sent us transactions and 8 via lowest ping time
        self.extra_args = [['-maxconnections={}'.format(MAX_CONNECTIONS)]]

    def run_test(self):
        node = self.nodes[0]

        # The network thread doesn't support new peers while it runs, so connect all of them first
        block_peers = [node.add_p2p_connection(SlowP2PDataStore()) for _ in range(4)]
        slow_peers = [node.add_p2p_connection(SlowP2PInterface()) for _ in range(5)]
        tx_peers = [node.add_p2p_connection(SlowP2PInterface()) for _ in range(4)]
        fast_peers = [node.add_p2p_connection(P2PInterface()) for _ in range(8)]
        network_thread_start()
        for peer in node.p2ps:
            peer.wait_for_verack()
        assert_equal(len(node.getpeerinfo()), 21)

        self.log.info("Protect 4 peers from eviction by sending us a block")
        for peer in block_peers:
            best_block = node.getblock(node.getbestblockhash())
            block = create_block(int(best_block['hash'], 16), create_coinbase(best_block['height'] + 1), best_block['time'] + 1)
            block.solve()
            peer.send_blocks_and_test([block], node, success=True)

        self.log.info("Protect 4 peers from eviction by sending us a tx")
        utxos = node.listunspent()
        for peer in tx_peers:
            utxo = utxos.pop()
            tx = CTransaction()
            tx.vin.append(CTxIn(COutPoint(int(utxo['txid'], 16), utxo['vout'])))
            tx.vout.append(CTxOut(int(utxo['amount'] * COIN) - 100000, hex_str_to_bytes(utxo['scriptPubKey'])))
            tx = FromHex(CTransaction(), node.signrawtransactionwithwallet(ToHex(tx))['hex'])
            tx.rehash()
            peer.send_message(msg_tx(tx))
            wait_until(lambda: tx.hash in node.getrawmempool(), timeout=30)

        self.log.info("Protect 8 peers from eviction by having faster pings")
        for peer in fast_peers:
            wait_until(lambda: "ping" in peer.last_message, timeout=30, lock=mininode_lock)
            peer.sync_with_ping()
        # Make sure by asking the node which peers have a ping time
        wait_until(lambda: len([p for p in node.getpeerinfo() if 'minping' in p]) == len(fast_peers), timeout=30)

        self.log.info("Create peer that triggers the eviction mechanism")
        with socket.create_connection(("127.0.0.1", p2p_port(0))):
            # One of the non-protected peers must be evicted. We can't be sure which one because
            # 4 peers are protected via netgroup, which is identical for all peers,
            # and the eviction mechanism doesn't preserve the order of identical elements.
            wait_until(lambda: not all(peer.is_connected for peer in node.p2ps), timeout=30)
            wait_until(lambda: len(node.getpeerinfo()) == 21, timeout=30)

        self.log.info("Test that one peer was evicted")
        evicted_peers = [peer for peer in node.p2ps if not peer.is_connected]
        assert_equal(len(evicted_peers), 1)

        self.log.info("Test that no peer expected to be protected was evicted")
        assert evicted_peers[0] in slow_peers


if __name__ == '__main__':
    P2PEvict().main()
