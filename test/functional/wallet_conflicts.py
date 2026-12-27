#!/usr/bin/env python3
# Copyright (c) 2023 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test that wallet correctly tracks transactions that have been conflicted by blocks, particularly during reorgs."""

from decimal import Decimal

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, connect_nodes, disconnect_nodes, find_output


class TxConflicts(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 3

    def create_tx(self, inputs, amount):
        node = self.nodes[0]
        tx = node.signrawtransactionwithwallet(node.createrawtransaction(inputs, {node.getnewaddress(): amount}))
        assert_equal(tx["complete"], True)
        return tx["hex"]

    def confirmations(self, txid):
        return self.nodes[0].gettransaction(txid)["confirmations"]

    def sync_wallet(self):
        self.nodes[0].syncwithvalidationinterfacequeue()

    def run_test(self):
        node = self.nodes[0]
        self.log.info("Send tx from which to conflict outputs later")
        txid_conflict_from_1 = node.sendtoaddress(node.getnewaddress(), 10)
        txid_conflict_from_2 = node.sendtoaddress(node.getnewaddress(), 10)
        node.generate(1)
        self.sync_blocks()

        self.log.info("Disconnect nodes to broadcast conflicts on their respective chains")
        for a, b in ((0, 1), (1, 0), (1, 2), (2, 1)):
            disconnect_nodes(self.nodes[a], b)

        self.log.info("Create transactions that conflict with each other")
        input_A = {"txid": txid_conflict_from_1, "vout": find_output(node, txid_conflict_from_1, 10)}
        input_B = {"txid": txid_conflict_from_2, "vout": find_output(node, txid_conflict_from_2, 10)}

        # First create a transaction that consumes both A and B outputs.
        #
        # | tx1 |  ----->  |                |         |               |
        #                  |  AB_parent_tx  |  ---->  |   Child_Tx    |
        # | tx2 |  ----->  |                |         |               |
        #
        tx_AB_parent = self.create_tx([input_A, input_B], Decimal("19.999"))

        # Secondly, create two transactions: One consuming output_A, and another one consuming output_B
        #
        # | tx1 |  ----->  |     Tx_A_1     |
        #                   ----------------
        # | tx2 |  ----->  |     Tx_B_1     |
        #
        tx_A_1 = self.create_tx([input_A], Decimal("9.999"))
        tx_B_1 = self.create_tx([input_B], Decimal("9.999"))

        self.log.info("Broadcast conflicted transaction")
        txid_AB_parent = node.sendrawtransaction(tx_AB_parent)
        node.generate(1)

        # Now that 'AB_parent_tx' was broadcast, build 'Child_Tx'
        tx_C_child = self.create_tx([{"txid": txid_AB_parent, "vout": 0}], Decimal("19.998"))
        txid_C_child = node.sendrawtransaction(tx_C_child)
        node.generate(1)
        assert_equal(self.confirmations(txid_AB_parent), 2)
        assert_equal(self.confirmations(txid_C_child), 1)

        self.log.info("Broadcast conflicting tx to node 1 and generate a longer chain")
        conflicting_txid_A = self.nodes[1].sendrawtransaction(tx_A_1)
        self.nodes[1].generate(4)
        conflicting_txid_B = self.nodes[1].sendrawtransaction(tx_B_1)
        self.nodes[1].generate(4)

        self.log.info("Connect nodes 0 and 1, trigger reorg and ensure that the tx is effectively conflicted")
        connect_nodes(self.nodes[0], 1)
        self.sync_blocks([self.nodes[0], self.nodes[1]])
        self.sync_wallet()

        self.log.info("Verify, after the reorg, that Tx_A was accepted, and tx_AB and its Child_Tx are conflicting now")
        # Conflicted tx should have confirmations set to the confirmations of the most conflicting tx
        assert_equal(self.confirmations(conflicting_txid_A), 8)
        assert_equal(self.confirmations(conflicting_txid_B), 4)
        assert_equal(self.confirmations(txid_AB_parent), -8)
        # Child should inherit conflicted state from parent
        assert_equal(self.confirmations(txid_C_child), -8)

        self.log.info("Now generate a longer chain that does not contain any tx")
        # Node2 chain without conflicts
        self.nodes[2].generate(15)

        # Connect node0 and node2 and wait reorg
        connect_nodes(self.nodes[0], 2)
        self.sync_blocks()
        self.sync_wallet()

        self.log.info("Test that formerly conflicted transaction are inactive after reorg")
        # Former conflicted txs should be unconfirmed as they haven't been rebroadcast yet
        assert_equal(self.confirmations(txid_AB_parent), 0)
        assert_equal(self.confirmations(txid_C_child), 0)

        # Rebroadcast former conflicted tx and check it confirms smoothly
        assert_equal(self.nodes[2].getrawmempool(), [])
        self.nodes[2].sendrawtransaction(tx_AB_parent)
        self.nodes[2].generate(1)
        self.sync_blocks()
        self.sync_wallet()
        assert_equal(self.confirmations(txid_AB_parent), 1)
        assert_equal(node.gettransaction(txid_AB_parent)["blockhash"], node.getblockhash(217))


if __name__ == '__main__':
    TxConflicts().main()
