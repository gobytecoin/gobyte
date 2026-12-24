#!/usr/bin/env python3
# Copyright (c) 2020-2023 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the -datacarrier and -datacarriersize options."""

from test_framework.messages import COIN, CTransaction, CTxIn, CTxOut, COutPoint, ToHex
from test_framework.script import CScript, OP_RETURN
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_raises_rpc_error, hex_str_to_bytes

MAX_OP_RETURN_RELAY = 83  # See src/script/standard.h


class DataCarrierTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 4
        # Regtest accepts non-standard transactions by default
        self.extra_args = [["-acceptnonstdtxn=0"] + args for args in [
            [],
            ["-datacarrier=0"],
            ["-datacarrier=1", "-datacarriersize={}".format(MAX_OP_RETURN_RELAY - 1)],
            ["-datacarrier=1", "-datacarriersize=2"],
        ]]

    def setup_network(self):
        # Each node must decide by its own rules, so don't connect them
        self.setup_nodes()

    def check(self, data, accepted_by):
        """Send a transaction with the given data to every node and check which nodes accept it"""
        wallet = self.nodes[0]
        utxo = self.utxos.pop()
        tx = CTransaction()
        tx.vin.append(CTxIn(COutPoint(int(utxo['txid'], 16), utxo['vout'])))
        script = hex_str_to_bytes(wallet.getaddressinfo(wallet.getnewaddress())['scriptPubKey'])
        tx.vout.append(CTxOut(int(utxo['amount'] * COIN) - 10000, script))
        tx.vout.append(CTxOut(0, CScript([OP_RETURN] + data)))
        signed = wallet.signrawtransactionwithwallet(ToHex(tx))['hex']
        for i, node in enumerate(self.nodes):
            if i in accepted_by:
                assert node.sendrawtransaction(signed) in node.getrawmempool()
            else:
                assert_raises_rpc_error(-26, "scriptpubkey", node.sendrawtransaction, signed)

    def run_test(self):
        self.utxos = self.nodes[0].listunspent()

        # The script also has the OP_RETURN and two more bytes for a push of more than 75 bytes
        self.log.info("Test data around the size limits")
        self.check([b'\x55' * (MAX_OP_RETURN_RELAY - 2)], accepted_by=[])
        self.check([b'\x55' * (MAX_OP_RETURN_RELAY - 3)], accepted_by=[0])
        self.check([b'\x55' * (MAX_OP_RETURN_RELAY - 4)], accepted_by=[0, 2])

        self.log.info("Test an OP_RETURN with little or no data")
        self.check([b'\x55'], accepted_by=[0, 2])
        self.check([b''], accepted_by=[0, 2, 3])
        self.check([], accepted_by=[0, 2, 3])


if __name__ == '__main__':
    DataCarrierTest().main()
