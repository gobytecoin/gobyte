#!/usr/bin/env python3
# Copyright (c) 2015-2019 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test multisig RPCs."""

from decimal import Decimal
import itertools

from test_framework.blocktools import get_block_subsidy
from test_framework.messages import COIN
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error

SECP256K1_P = 2**256 - 2**32 - 977


def decompress(pubkey):
    """Return the uncompressed form of a compressed public key, both as hex"""
    x = int(pubkey[2:], 16)
    y = pow(x**3 + 7, (SECP256K1_P + 1) // 4, SECP256K1_P)
    if y % 2 != int(pubkey[:2], 16) % 2:
        y = SECP256K1_P - y
    return "04{:064x}{:064x}".format(x, y)


class RpcCreateMultiSigTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 3

    def get_keys(self):
        node0, node1, node2 = self.nodes
        add = [node1.getnewaddress() for _ in range(self.nkeys)]
        self.pub = [node1.getaddressinfo(a)["pubkey"] for a in add]
        self.priv = [node1.dumpprivkey(a) for a in add]
        self.final = node2.getnewaddress()

    def run_test(self):
        node0, node1, node2 = self.nodes

        self.check_addmultisigaddress_errors()

        self.log.info('Generating blocks ...')
        node0.generate(149)
        self.sync_all()

        self.moved = 0
        for self.nkeys in [3, 5]:
            for self.nsigs in [2, 3]:
                self.get_keys()
                self.do_multisig()

        self.checkbalances()

        # Test mixed compressed and uncompressed pubkeys
        self.log.info('createmultisig and addmultisigaddress agree on mixed compressed and uncompressed keys')
        pk0 = node0.getaddressinfo(node0.getnewaddress())['pubkey']
        pk1 = node1.getaddressinfo(node1.getnewaddress())['pubkey']
        pk2 = decompress(node2.getaddressinfo(node2.getnewaddress())['pubkey'])

        # Check all permutations of keys because order matters
        addresses = set()
        for keys in itertools.permutations([pk0, pk1, pk2]):
            address = node0.createmultisig(2, keys)['address']
            assert_equal(address, node0.addmultisigaddress(2, keys, '')['address'])
            addresses.add(address)
        assert_equal(len(addresses), 6)

    def check_addmultisigaddress_errors(self):
        self.log.info('Check that addmultisigaddress fails when the private keys are missing')
        addresses = [self.nodes[1].getnewaddress() for _ in range(2)]
        assert_raises_rpc_error(-5, 'no full public key for address', lambda: self.nodes[0].addmultisigaddress(nrequired=1, keys=addresses))
        for a in addresses:
            # Importing all addresses should not change the result
            self.nodes[0].importaddress(a)
        assert_raises_rpc_error(-5, 'no full public key for address', lambda: self.nodes[0].addmultisigaddress(nrequired=1, keys=addresses))

    def checkbalances(self):
        node0, node1, node2 = self.nodes
        node0.generate(1)
        self.sync_all()

        height = node0.getblockchaininfo()["blocks"]
        assert_equal(height, 158)
        # The fees are in blocks that are still immature
        total = Decimal(sum(get_block_subsidy(h) for h in range(1, height - 100 + 1))) / COIN - self.fees
        assert_equal(node1.getbalance(), 0)
        assert_equal(node2.getbalance(), self.moved)
        assert_equal(node0.getbalance() + node2.getbalance(), total)

    fees = 0

    def do_multisig(self):
        node0, node1, node2 = self.nodes

        msig = node2.createmultisig(self.nsigs, self.pub)
        madd = msig["address"]
        mredeem = msig["redeemScript"]

        # compare against addmultisigaddress
        msigw = node1.addmultisigaddress(self.nsigs, self.pub, None)
        assert_equal(msigw["address"], madd)
        assert_equal(msigw["redeemScript"], mredeem)

        txid = node0.sendtoaddress(madd, 40)
        self.fees -= node0.gettransaction(txid)["fee"]

        tx = node0.getrawtransaction(txid, True)
        vout = [v["n"] for v in tx["vout"] if madd in v["scriptPubKey"].get("addresses", [])]
        assert_equal(len(vout), 1)
        vout = vout[0]
        scriptPubKey = tx["vout"][vout]["scriptPubKey"]["hex"]
        value = tx["vout"][vout]["value"]
        prevtxs = [{"txid": txid, "vout": vout, "scriptPubKey": scriptPubKey, "redeemScript": mredeem, "amount": value}]

        node0.generate(1)

        fee = Decimal("0.00010000")
        outval = value - fee
        rawtx = node2.createrawtransaction([{"txid": txid, "vout": vout}], {self.final: outval})

        # one signature less than required
        rawtx2 = node2.signrawtransactionwithkey(rawtx, self.priv[0:self.nsigs - 1], prevtxs)
        assert_equal(rawtx2["complete"], False)
        rawtx3 = node2.signrawtransactionwithkey(rawtx2["hex"], [self.priv[-1]], prevtxs)
        assert_equal(rawtx3["complete"], True)

        self.moved += outval
        self.fees += fee
        tx = node0.sendrawtransaction(rawtx3["hex"], True)
        blk = node0.generate(1)[0]
        assert tx in node0.getblock(blk)["tx"]

        txinfo = node0.getrawtransaction(tx, True, blk)
        self.log.info("n/m=%d/%d size=%d" % (self.nsigs, self.nkeys, txinfo["size"]))


if __name__ == '__main__':
    RpcCreateMultiSigTest().main()
