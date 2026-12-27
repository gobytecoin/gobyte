#!/usr/bin/env python3
# Copyright (c) 2018-2019 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the wallet balance RPC methods."""

from decimal import Decimal
import struct

from test_framework.messages import COIN
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error, connect_nodes_bi

REWARD = 15


def create_transaction(node, address, amt, fee):
    """Create and sign a raw transaction from node to address for amt"""
    inputs = []
    ins_total = 0
    for utxo in node.listunspent(0):
        if not utxo['spendable']:
            continue
        inputs.append({"txid": utxo["txid"], "vout": utxo["vout"]})
        ins_total += utxo['amount']
        if ins_total >= amt + fee:
            break
    # make sure there was enough utxos
    assert ins_total >= amt + fee

    outputs = {address: amt}
    # prevent 0 change output
    if ins_total > amt + fee:
        outputs[node.getrawchangeaddress()] = ins_total - amt - fee
    raw_tx = node.signrawtransactionwithwallet(node.createrawtransaction(inputs, outputs, 0))
    assert_equal(raw_tx['complete'], True)
    return raw_tx['hex']


class WalletTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 2
        self.setup_clean_chain = True
        self.extra_args = [
            ['-limitdescendantcount=3'],  # Limit mempool descendants as a hack to have wallet txs rejected from the mempool
            [],
        ]

    def run_test(self):
        # The address of a P2SH script that nobody can spend
        watchonly = self.nodes[0].decodescript('6a')['p2sh']
        self.nodes[0].importaddress(watchonly)
        # Check that nodes don't own any UTXOs
        assert_equal(len(self.nodes[0].listunspent()), 0)
        assert_equal(len(self.nodes[1].listunspent()), 0)

        self.log.info("Mining blocks ...")
        # The first block has a much larger reward
        burn = self.nodes[0].decodescript('6a51')['p2sh']
        self.nodes[0].generatetoaddress(1, burn)
        self.nodes[0].generate(1)
        self.sync_all()
        self.nodes[1].generate(1)
        self.nodes[1].generatetoaddress(101, watchonly)
        self.sync_all()

        assert_equal(self.nodes[0].getbalance(), REWARD)
        assert_equal(self.nodes[1].getbalance(), REWARD)

        self.log.info("Test getbalance with different arguments")
        assert_equal(self.nodes[0].getbalance("*"), REWARD)
        assert_equal(self.nodes[0].getbalance("*", 1), REWARD)
        assert_equal(self.nodes[0].getbalance("*", 1, True), REWARD)
        assert_equal(self.nodes[0].getbalance(minconf=1), REWARD)
        assert_equal(self.nodes[0].getbalance("*", 1, False, True), 2 * REWARD)
        assert_equal(self.nodes[1].getbalance("*", 1, False, True), REWARD)

        # First argument of getbalance must be set to "*"
        assert_raises_rpc_error(-32, "dummy first argument must be excluded or set to \"*\"", self.nodes[1].getbalance, "")

        # Send 14 from 0 to 1 and 28 from 1 to 0.
        tx = create_transaction(self.nodes[0], self.nodes[1].getnewaddress(), 14, Decimal('0.01'))
        self.nodes[0].sendrawtransaction(tx)
        self.sync_all()
        tx = create_transaction(self.nodes[1], self.nodes[0].getnewaddress(), 28, Decimal('0.01'))
        self.nodes[1].sendrawtransaction(tx)
        self.sync_all()

        self.log.info("Test getbalance and getunconfirmedbalance with unconfirmed inputs")
        # getbalance without any arguments includes unconfirmed transactions, but not untrusted transactions
        assert_equal(self.nodes[0].getbalance(), Decimal('0.99'))  # change from node 0's send
        assert_equal(self.nodes[1].getbalance(), Decimal('0.99'))  # change from node 1's send
        # Same with minconf=0
        assert_equal(self.nodes[0].getbalance(minconf=0), Decimal('0.99'))
        assert_equal(self.nodes[1].getbalance(minconf=0), Decimal('0.99'))
        # getbalance with a minconf incorrectly excludes coins that have been spent more recently than the minconf blocks ago
        assert_equal(self.nodes[0].getbalance(minconf=1), Decimal('0'))
        assert_equal(self.nodes[1].getbalance(minconf=1), Decimal('0'))
        # getunconfirmedbalance
        assert_equal(self.nodes[0].getunconfirmedbalance(), Decimal('28'))  # output of node 1's spend
        assert_equal(self.nodes[0].getwalletinfo()["unconfirmed_balance"], Decimal('28'))
        assert_equal(self.nodes[1].getunconfirmedbalance(), Decimal('0'))  # Doesn't include output of node 0's send since it was spent
        assert_equal(self.nodes[1].getwalletinfo()["unconfirmed_balance"], Decimal('0'))

        self.nodes[1].generatetoaddress(1, watchonly)
        self.sync_all()

        # balances are correct after the transactions are confirmed
        assert_equal(self.nodes[0].getbalance(), Decimal('28.99'))  # node 1's send plus change from node 0's send
        assert_equal(self.nodes[1].getbalance(), Decimal('0.99'))  # change from node 1's send

        # Send total balance away from node 1
        tx = create_transaction(self.nodes[1], self.nodes[0].getnewaddress(), Decimal('0.98'), Decimal('0.01'))
        self.nodes[1].sendrawtransaction(tx)
        self.nodes[1].generatetoaddress(2, watchonly)
        self.sync_all()

        # getbalance with a minconf incorrectly excludes coins that have been spent more recently than the minconf blocks ago
        # getbalance with minconf=3 should still show the old balance
        assert_equal(self.nodes[1].getbalance(minconf=3), Decimal('0'))

        # getbalance with minconf=2 will show the new balance.
        assert_equal(self.nodes[1].getbalance(minconf=2), Decimal('0'))
        assert_equal(self.nodes[0].getbalance(), Decimal('29.97'))

        # Upstream loads the wallet of node 1 after this, to check that it finds the transaction in the mempool.
        # That needs bitcoin#15652.
        self.nodes[0].sendtoaddress(self.nodes[1].getnewaddress(), 0.1)
        self.sync_all()
        assert_equal(self.nodes[1].getunconfirmedbalance(), Decimal('0.1'))

        # Create 3 more wallet txs, where the last is not accepted to the
        # mempool because it is the third descendant of the tx above
        amount = 29
        for _ in range(3):
            # Set amount high enough such that all coins are spent by each tx
            txid = self.nodes[0].sendtoaddress(self.nodes[0].getnewaddress(), amount)

        self.log.info('Check that wallet txs not in the mempool are untrusted')
        assert txid not in self.nodes[0].getrawmempool()
        assert_equal(self.nodes[0].gettransaction(txid)['trusted'], False)
        assert_equal(self.nodes[0].getbalance(minconf=0), 0)

        self.log.info("Test replacement and reorg of non-mempool tx")
        tx_orig = self.nodes[0].gettransaction(txid)['hex']
        # Increase fee by 1 coin
        tx_replace = tx_orig.replace(
            struct.pack("<q", amount * COIN).hex(),
            struct.pack("<q", (amount - 1) * COIN).hex(),
        )
        tx_replace = self.nodes[0].signrawtransactionwithwallet(tx_replace)['hex']
        # Total balance is given by the sum of outputs of the tx
        total_amount = sum([o['value'] for o in self.nodes[0].decoderawtransaction(tx_replace)['vout']])
        self.sync_all()
        self.nodes[1].sendrawtransaction(tx_replace, True)

        # Now confirm tx_replace
        block_reorg = self.nodes[1].generatetoaddress(1, watchonly)[0]
        self.sync_all()
        assert_equal(self.nodes[0].getbalance(minconf=0), total_amount)

        self.log.info('Put txs back into mempool of node 1 (not node 0)')
        self.nodes[0].invalidateblock(block_reorg)
        self.nodes[1].invalidateblock(block_reorg)
        self.nodes[0].syncwithvalidationinterfacequeue()
        assert_equal(self.nodes[0].getbalance(minconf=0), 0)  # wallet txs not in the mempool are untrusted
        self.nodes[0].generatetoaddress(1, watchonly)
        assert_equal(self.nodes[0].getbalance(minconf=0), 0)  # wallet txs not in the mempool are untrusted

        # Now confirm tx_orig. Node 1 needs the new block before it stops: if its tip is still the block before
        # block_reorg when it starts again, it reconsiders block_reorg and doesn't switch to the new block.
        self.sync_blocks()
        self.restart_node(1, ['-persistmempool=0'])
        connect_nodes_bi(self.nodes, 0, 1)
        self.sync_blocks()
        self.nodes[1].sendrawtransaction(tx_orig, True)
        self.nodes[1].generatetoaddress(1, watchonly)
        self.sync_all()
        assert_equal(self.nodes[0].getbalance(minconf=0), total_amount + 1)  # The reorg recovered our fee of 1 coin


if __name__ == '__main__':
    WalletTest().main()
