#!/usr/bin/env python3
# Copyright (c) 2015-2022 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the signrawtransactionwithkey RPC."""

from decimal import Decimal

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error


class SignRawTransactionWithKeyTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 2

    def run_test(self):
        # Node 1 doesn't have the keys in its wallet
        wallet, node = self.nodes
        utxos = wallet.listunspent()[:2]
        keys = [wallet.dumpprivkey(utxo['address']) for utxo in utxos]
        inputs = [{'txid': utxo['txid'], 'vout': utxo['vout']} for utxo in utxos]
        amount = sum(utxo['amount'] for utxo in utxos) - Decimal('0.001')
        raw_tx = node.createrawtransaction(inputs, {node.getnewaddress(): amount})

        self.log.info("Sign with all the keys")
        signed = node.signrawtransactionwithkey(raw_tx, keys)
        assert_equal(signed['complete'], True)
        assert 'errors' not in signed
        assert node.sendrawtransaction(signed['hex']) in node.getrawmempool()

        self.log.info("Sign outputs that aren't in the chain with the given previous outputs")
        prev_txs = [{'txid': '9b907ef1e3c26fc71fe4a4b3580bc75264112f95050014157059c736f0202e71', 'vout': 0,
                     'scriptPubKey': utxos[0]['scriptPubKey']}]
        raw_tx = node.createrawtransaction(prev_txs, {node.getnewaddress(): 1})
        signed = node.signrawtransactionwithkey(raw_tx, [keys[0]], prev_txs)
        assert_equal(signed['complete'], True)
        assert 'errors' not in signed

        self.log.info("Without the previous output or the right key the signature is incomplete")
        for args in [[keys[0]]], [[node.dumpprivkey(node.getnewaddress())], prev_txs]:
            signed = node.signrawtransactionwithkey(raw_tx, *args)
            assert_equal(signed['complete'], False)
            assert_equal(signed['errors'][0]['txid'], prev_txs[0]['txid'])

        self.log.info("Reject invalid parameters")
        assert_raises_rpc_error(-8, "Invalid sighash param", node.signrawtransactionwithkey, raw_tx, keys, prev_txs, "all")
        assert_raises_rpc_error(-5, "Invalid private key", node.signrawtransactionwithkey, raw_tx, ["123"])
        assert_raises_rpc_error(-22, "TX decode failed", node.signrawtransactionwithkey, raw_tx + "00", keys)


if __name__ == '__main__':
    SignRawTransactionWithKeyTest().main()
