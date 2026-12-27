#!/usr/bin/env python3
# Copyright (c) 2015-2022 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test transaction signing using the signrawtransactionwithwallet RPC.

rpc_signrawtransaction.py has the test of the script verification errors. The test of OP_1NEGATE needs
bitcoin#17204, and the test with a locked wallet needs bitcoin#14310.
"""

from decimal import Decimal

from test_framework.script import CScript, OP_CHECKLOCKTIMEVERIFY, OP_CHECKSEQUENCEVERIFY, OP_DROP, OP_TRUE
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error, find_vout_for_address


class SignRawTransactionWithWalletTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1

    def test_fully_signed_tx(self):
        self.log.info("Test signing a fully signed transaction does nothing")
        self.nodes[0].generate(101)
        rawtx = self.nodes[0].createrawtransaction([], {self.nodes[0].getnewaddress(): 10})
        fundedtx = self.nodes[0].fundrawtransaction(rawtx)
        signedtx = self.nodes[0].signrawtransactionwithwallet(fundedtx["hex"])
        assert_equal(signedtx["complete"], True)
        signedtx2 = self.nodes[0].signrawtransactionwithwallet(signedtx["hex"])
        assert_equal(signedtx2["complete"], True)
        assert_equal(signedtx["hex"], signedtx2["hex"])

    def check_signing_with_script(self, script, sequence, locktime, bad_sequence, bad_locktime):
        """Sign a transaction with an input that only needs the right sequence and lock time, and one with a signature"""
        node = self.nodes[0]
        address = node.decodescript(script.hex())['p2sh']

        # Fund that address and make the spend
        txid = node.sendtoaddress(address, 1)
        vout = find_vout_for_address(node, txid, address)
        node.generate(1)
        utxo = node.listunspent()[0]
        amt = 1 + utxo["amount"] - Decimal("0.0001")
        node.importaddress(script.hex(), "", False, True)

        def sign(sequence, locktime):
            inputs = [{"txid": txid, "vout": vout, "sequence": sequence}, {"txid": utxo["txid"], "vout": utxo["vout"]}]
            return node.signrawtransactionwithwallet(node.createrawtransaction(inputs, {node.getnewaddress(): amt}, locktime))

        signed = sign(bad_sequence, bad_locktime)
        assert_equal(signed["complete"], False)
        assert_equal([error["txid"] for error in signed["errors"]], [txid])

        signed = sign(sequence, locktime)
        assert_equal(signed["complete"], True)
        assert node.sendrawtransaction(signed["hex"]) in node.getrawmempool()

    def test_signing_with_csv(self):
        self.log.info("Test signing a transaction containing a fully signed CSV input")
        script = CScript([1, OP_CHECKSEQUENCEVERIFY, OP_DROP, OP_TRUE])
        height = self.nodes[0].getblockcount()
        self.check_signing_with_script(script, 1, height, bad_sequence=0, bad_locktime=height)

    def test_signing_with_cltv(self):
        self.log.info("Test signing a transaction containing a fully signed CLTV input")
        script = CScript([100, OP_CHECKLOCKTIMEVERIFY, OP_DROP, OP_TRUE])
        self.check_signing_with_script(script, 0, 100, bad_sequence=0, bad_locktime=99)

    def test_signing_with_missing_prevtx_info(self):
        self.log.info("Test signing with missing prevtx info")
        node = self.nodes[0]
        txid = "1d1d4e24ed99057e84c3f80fd8fbec79ed9e1acee37da269356ecea000000000"
        pubkey = node.getaddressinfo(node.getnewaddress(""))["scriptPubKey"]
        inputs = [{'txid': txid, 'vout': 3, 'sequence': 1000}]
        rawtx = node.createrawtransaction(inputs, {node.getnewaddress(): 1})

        prevtx = dict(txid=txid, scriptPubKey=pubkey, vout=3, amount=1)
        assert_equal(node.signrawtransactionwithwallet(rawtx, [prevtx])["complete"], True)
        # The amount isn't part of the signature
        del prevtx["amount"]
        assert_equal(node.signrawtransactionwithwallet(rawtx, [prevtx])["complete"], True)

        for key in ("vout", "txid", "scriptPubKey"):
            incomplete = {k: v for k, v in prevtx.items() if k != key}
            assert_raises_rpc_error(-3, "Missing {}".format(key), node.signrawtransactionwithwallet, rawtx, [incomplete])

    def run_test(self):
        self.test_fully_signed_tx()
        self.test_signing_with_csv()
        self.test_signing_with_cltv()
        self.test_signing_with_missing_prevtx_info()


if __name__ == '__main__':
    SignRawTransactionWithWalletTest().main()
