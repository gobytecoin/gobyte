#!/usr/bin/env python3
# Copyright (c) 2018-2020 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the lock time and the maximum fee of the transactions that the wallet creates."""

from decimal import Decimal

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal

DEFAULT_MAX_TX_FEE = Decimal('0.1')


class CreateTxWalletTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1

    def run_test(self):
        self.test_anti_fee_sniping()
        self.test_max_tx_fee()

    def test_anti_fee_sniping(self):
        # Newer versions switch it off if the last block is old (bitcoin#15039)
        self.log.info('Check that anti-fee-sniping is enabled')
        node = self.nodes[0]
        for _ in range(10):
            txid = node.sendtoaddress(node.getnewaddress(), 1)
            tx = node.decoderawtransaction(node.gettransaction(txid)['hex'])
            # One in ten transactions gets a lock time up to 100 blocks in the past
            assert 100 < tx['locktime'] <= 200
        node.generate(1)
        assert_equal(node.getrawmempool(), [])

    def test_max_tx_fee(self):
        # Newer versions fail if the fee is higher than -maxtxfee (bitcoin#16257), this one lowers it
        node = self.nodes[0]
        # More than 10kB of outputs, so that we hit -maxtxfee with a high feerate
        outputs = {node.getnewaddress(): 0.000025 for _ in range(400)}
        raw_tx = node.createrawtransaction(inputs=[], outputs=outputs)

        self.log.info('Check maxtxfee in combination with -paytxfee=0.01')
        self.restart_node(0, ['-paytxfee=0.01'])
        self.check_fees(raw_tx, outputs, DEFAULT_MAX_TX_FEE)

        self.log.info('Check a lower maxtxfee')
        self.restart_node(0, ['-paytxfee=0.01', '-maxtxfee=0.05'])
        self.check_fees(raw_tx, outputs, Decimal('0.05'))

        self.log.info('Check maxtxfee in combination with settxfee')
        self.restart_node(0)
        node.settxfee(0.01)
        self.check_fees(raw_tx, outputs, DEFAULT_MAX_TX_FEE)
        node.settxfee(0)

    def check_fees(self, raw_tx, outputs, expected_fee):
        node = self.nodes[0]
        assert_equal(node.fundrawtransaction(hexstring=raw_tx)['fee'], expected_fee)
        txid = node.sendmany(dummy="", amounts=outputs)
        assert_equal(node.gettransaction(txid)['fee'], -expected_fee)


if __name__ == '__main__':
    CreateTxWalletTest().main()
