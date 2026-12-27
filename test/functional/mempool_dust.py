#!/usr/bin/env python3
# Copyright (c) 2022 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test dust limit mempool policy (`-dustrelayfee` parameter)."""

from decimal import Decimal

from test_framework.messages import COIN, COutPoint, CTransaction, CTxIn, CTxOut, ToHex
from test_framework.script import (
    CScript,
    OP_3,
    OP_CHECKMULTISIG,
    OP_CHECKSIG,
    OP_DUP,
    OP_EQUAL,
    OP_EQUALVERIFY,
    OP_HASH160,
    OP_RETURN,
)
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_raises_rpc_error, hex_str_to_bytes

DUST_RELAY_TX_FEE = 3000  # default setting [duffs/kB]
TX_FEE = 100000


class DustRelayFeeTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1
        # Regtest accepts non-standard transactions by default. The bare multisig output has too many sigops
        # for the size of the transaction with the default -bytespersigop.
        self.node_args = ['-acceptnonstdtxn=0', '-permitbaremultisig', '-bytespersigop=1']
        self.extra_args = [self.node_args]

    def test_dust_output(self, dust_relay_fee, output_script, type_desc):
        node = self.nodes[0]
        # determine dust threshold (see `GetDustThreshold`)
        if output_script[0] == OP_RETURN:
            dust_threshold = 0
        else:
            tx_size = len(CTxOut(nValue=0, scriptPubKey=output_script).serialize()) + 148
            dust_threshold = tx_size * dust_relay_fee // 1000
            # `CFeeRate::GetFee` rounds a fee of less than 1 duff up
            if dust_threshold == 0 and dust_relay_fee > 0:
                dust_threshold = 1
        self.log.info("-> Test {} output (size {}, limit {})".format(type_desc, len(output_script), dust_threshold))

        utxo = node.listunspent()[0]

        def create_tx(value):
            tx = CTransaction()
            tx.vin.append(CTxIn(COutPoint(int(utxo['txid'], 16), utxo['vout'])))
            tx.vout.append(CTxOut(int(utxo['amount'] * COIN) - TX_FEE - value, hex_str_to_bytes(utxo['scriptPubKey'])))
            tx.vout.append(CTxOut(value, output_script))
            return node.signrawtransactionwithwallet(ToHex(tx))['hex']

        # amount just below the dust threshold should fail
        if dust_threshold > 0:
            assert_raises_rpc_error(-26, "dust", node.sendrawtransaction, create_tx(dust_threshold - 1))
        # amount right on the dust threshold should pass
        assert node.sendrawtransaction(create_tx(dust_threshold)) in node.getrawmempool()

    def run_test(self):
        # prepare output scripts of each standard type
        uncompressed_pubkey = b'\x04' + b'\x55' * 64
        output_scripts = (
            (CScript([OP_DUP, OP_HASH160, b'\x55' * 20, OP_EQUALVERIFY, OP_CHECKSIG]), "P2PKH"),
            (CScript([OP_HASH160, b'\x55' * 20, OP_EQUAL]), "P2SH"),
            # largest possible output script considered standard
            (CScript([OP_3] + [uncompressed_pubkey] * 3 + [OP_3, OP_CHECKMULTISIG]), "bare multisig (3-of-3)"),
            (CScript([OP_RETURN, b'superimportanthash']), "null data (OP_RETURN)"),
        )

        # test default (no parameter), disabled (=0) and a bunch of arbitrary dust fee rates [duffs/kB]
        for dust_fee in (DUST_RELAY_TX_FEE, 0, 1, 66, 500, 1337, 12345, 21212, 333333):
            if dust_fee == DUST_RELAY_TX_FEE:
                self.log.info("Test default dust limit setting ({} duffs/kB)...".format(dust_fee))
            else:
                dust_parameter = "-dustrelayfee={:.8f}".format(dust_fee / Decimal(COIN))
                self.log.info("Test dust limit setting {} ({} duffs/kB)...".format(dust_parameter, dust_fee))
                self.restart_node(0, self.node_args + [dust_parameter])

            for output_script, description in output_scripts:
                self.test_dust_output(dust_fee, output_script, description)
            self.nodes[0].generate(1)


if __name__ == '__main__':
    DustRelayFeeTest().main()
