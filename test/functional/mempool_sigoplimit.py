#!/usr/bin/env python3
# Copyright (c) 2023 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test sigop limit mempool policy (`-bytespersigop` parameter).

This version rejects a transaction with too many sigops for its size. Newer versions accept it, but count
it with a larger size.
"""

from test_framework.messages import COIN, COutPoint, CTransaction, CTxIn, CTxOut, FromHex, ToHex
from test_framework.script import (
    CScript,
    OP_CHECKMULTISIG,
    OP_CHECKSIG,
    OP_ENDIF,
    OP_EQUAL,
    OP_FALSE,
    OP_HASH160,
    OP_IF,
    OP_RETURN,
    OP_TRUE,
    hash160,
)
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, assert_greater_than_or_equal, assert_raises_rpc_error

DEFAULT_BYTES_PER_SIGOP = 20  # default setting
MAX_STANDARD_TX_SIZE = 100000
FEE = 200000


class BytesPerSigOpTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1
        # Allow large datacarrier output to pad transactions. Regtest accepts non-standard transactions by
        # default, which bypasses the limit of 15 sigops for each P2SH input.
        self.node_args = ['-datacarriersize=100000']
        self.extra_args = [self.node_args]

    def create_p2sh_utxo(self, redeem_script):
        """Pay to the redeem script and return the outpoint"""
        node = self.nodes[0]
        utxo = node.listunspent()[0]
        value = int(utxo['amount'] * COIN) - FEE
        tx = CTransaction()
        tx.vin.append(CTxIn(COutPoint(int(utxo['txid'], 16), utxo['vout'])))
        tx.vout.append(CTxOut(COIN // 100, CScript([OP_HASH160, hash160(redeem_script), OP_EQUAL])))
        tx.vout.append(CTxOut(value - COIN // 100, bytes.fromhex(utxo['scriptPubKey'])))
        # The change output has one sigop, so this transaction needs a minimum size too
        tx.vout.append(CTxOut(0, CScript([OP_RETURN, b'X' * 1100])))
        tx = FromHex(CTransaction(), node.signrawtransactionwithwallet(ToHex(tx))['hex'])
        return COutPoint(int(node.sendrawtransaction(ToHex(tx)), 16), 0)

    def create_spending_tx(self, outpoint, redeem_script, size):
        """Spend the P2SH output with only the redeem script, and pad the transaction to the given size"""
        tx = CTransaction()
        tx.vin.append(CTxIn(outpoint, CScript([bytes(redeem_script)])))

        def pad(count):
            tx.vout = [CTxOut(COIN // 100 - FEE, CScript([OP_RETURN, b'X' * count]))]
            return len(tx.serialize())

        # Start with 256 bytes, and correct once more in case the length of the push needs more bytes
        count = 256
        assert_greater_than_or_equal(size, pad(count))
        while pad(count) != size:
            count += size - len(tx.serialize())
        return ToHex(tx)

    def test_sigops_limit(self, bytes_per_sigop, num_sigops):
        node = self.nodes[0]
        min_size = num_sigops * bytes_per_sigop
        self.log.info("- {} sigops (minimum size of {} bytes)".format(num_sigops, min_size))

        # the sigops count even though they are in a branch that's not executed
        num_multisigops = num_sigops // 20
        num_singlesigops = num_sigops % 20
        redeem_script = CScript(
            [OP_FALSE, OP_IF] +
            [OP_CHECKMULTISIG] * num_multisigops +
            [OP_CHECKSIG] * num_singlesigops +
            [OP_ENDIF, OP_TRUE]
        )
        outpoint = self.create_p2sh_utxo(redeem_script)

        tx = self.create_spending_tx(outpoint, redeem_script, min_size - 1)
        assert_raises_rpc_error(-26, "bad-txns-too-many-sigops", node.sendrawtransaction, tx)
        tx = self.create_spending_tx(outpoint, redeem_script, min_size)
        txid = node.sendrawtransaction(tx)
        assert_equal(node.getmempoolentry(txid)['size'], min_size)

    def run_test(self):
        for bytes_per_sigop in (DEFAULT_BYTES_PER_SIGOP, 43, 81, 165, 327, 649, 1072):
            if bytes_per_sigop == DEFAULT_BYTES_PER_SIGOP:
                self.log.info("Test default sigops limit setting ({} bytes per sigop)...".format(bytes_per_sigop))
            else:
                bytespersigop_parameter = "-bytespersigop={}".format(bytes_per_sigop)
                self.log.info("Test sigops limit setting {}...".format(bytespersigop_parameter))
                self.restart_node(0, self.node_args + [bytespersigop_parameter])

            for num_sigops in (69, 101, 142, 183, 222):
                # larger combinations exceed the size limit of transactions
                if num_sigops * bytes_per_sigop >= MAX_STANDARD_TX_SIZE:
                    continue
                self.test_sigops_limit(bytes_per_sigop, num_sigops)

            self.nodes[0].generate(1)


if __name__ == '__main__':
    BytesPerSigOpTest().main()
