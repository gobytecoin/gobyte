#!/usr/bin/env python3
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test that this version opens the data directories and wallets of previous releases.

- 0.16.2.3: the whole data directory, with and without -reindex, then back to 0.16.2.3
- 0.16.2.2: only the wallet file, because its regtest has another genesis block and can't mine
Each with a plain, an encrypted and an HD wallet.
"""

import os
import shutil
import sys

from test_framework.test_framework import BitcoinTestFramework, PREVIOUS_RELEASE, RELEASE_VERSIONS
from test_framework.util import assert_equal, get_datadir_path, wait_until

PASSPHRASE = "test"
KINDS = ["plain", "encrypted", "hd"]


class PreviousReleaseWalletTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        # For each kind of wallet: a node of 0.16.2.3, one of 0.16.2.2 and one of this version
        self.num_nodes = 9
        self.extra_args = [["-usehd=%d" % (KINDS[i // 3] == "hd")] for i in range(9)]

    def setup_network(self):
        self.skip_if_no_previous_releases()
        self.add_release_nodes([PREVIOUS_RELEASE, "v0.16.2.2", None] * 3, extra_args=self.extra_args, stderr=sys.stdout)

    def regtest_dir(self, node):
        return os.path.join(get_datadir_path(self.options.tmpdir, node.index), self.chain)

    def fill(self, node, kind):
        """Create addresses and coins"""
        assert_equal("hdchainid" in node.getwalletinfo(), kind == "hd")
        addresses = [node.getnewaddress("label %d" % i) for i in range(5)]
        txid = None
        if node.version == RELEASE_VERSIONS[PREVIOUS_RELEASE]:
            node.generatetoaddress(110, addresses[0])
            txid = node.sendtoaddress(addresses[1], 3)
            node.generate(1)
        if kind == "encrypted":
            # 0.16 stops after this
            node.encryptwallet(PASSPHRASE)
            node.wait_until_stopped()
            self.start_node(node.index)
        return addresses, txid

    def state(self, node):
        return {"tip": node.getbestblockhash(), "balance": node.getbalance(), "immature": node.getwalletinfo()["immature_balance"],
                "transactions": node.getwalletinfo()["txcount"],
                "unspent": sorted((coin["txid"], coin["vout"]) for coin in node.listunspent(0))}

    def check_keys(self, node, kind, addresses):
        if kind == "encrypted":
            assert_equal(node.getwalletinfo()["unlocked_until"], 0)
            node.walletpassphrase(PASSPHRASE, 600)
        for address in addresses:
            # 0.16 doesn't have getaddressinfo
            info = node.getaddressinfo(address) if node.version is None else node.validateaddress(address)
            assert info["ismine"]
            signature = node.signmessage(address, "test")
            assert node.verifymessage(address, signature, "test")
        assert_equal("hdchainid" in node.getwalletinfo(), kind == "hd")

    def test_datadir(self, kind, old, new):
        self.log.info("Data directory of 0.16.2.3, %s wallet" % kind)
        self.start_node(old.index)
        addresses, txid = self.fill(old, kind)
        expected = self.state(old)
        self.stop_node(old.index)

        for args in ([], ["-reindex"]):
            shutil.rmtree(self.regtest_dir(new), ignore_errors=True)
            shutil.copytree(self.regtest_dir(old), self.regtest_dir(new))
            self.start_node(new.index, extra_args=self.extra_args[new.index] + args)
            wait_until(lambda: new.getblockcount() == 111, timeout=60)
            assert_equal(self.state(new), expected)
            self.check_keys(new, kind, addresses)
            assert_equal(new.gettransaction(txid)["confirmations"], 1)
            # The wallet still works
            new_address = new.getnewaddress()
            sent = new.sendtoaddress(new_address, 1)
            new.generate(1)
            assert_equal(new.gettransaction(sent)["confirmations"], 1)
            assert_equal(new.verifychain(4, 0), True)
            after = self.state(new)
            self.stop_node(new.index)

        self.log.info("Back to 0.16.2.3")
        shutil.rmtree(self.regtest_dir(old))
        shutil.copytree(self.regtest_dir(new), self.regtest_dir(old))
        self.start_node(old.index)
        assert_equal(self.state(old), after)
        self.check_keys(old, kind, addresses + [new_address])
        self.stop_node(old.index)

    def test_wallet_file(self, kind, old, new):
        self.log.info("Wallet file of 0.16.2.2, %s wallet" % kind)
        self.start_node(old.index)
        addresses, _ = self.fill(old, kind)
        backup = os.path.join(self.options.tmpdir, kind + ".dat")
        old.backupwallet(backup)
        self.stop_node(old.index)

        shutil.rmtree(self.regtest_dir(new), ignore_errors=True)
        os.makedirs(os.path.join(self.regtest_dir(new), "wallets"))
        shutil.copyfile(backup, os.path.join(self.regtest_dir(new), "wallets", "wallet.dat"))
        self.start_node(new.index)
        self.check_keys(new, kind, addresses)
        # It can receive and spend coins with the old keys
        new.generatetoaddress(101, addresses[0])
        assert new.getbalance() > 0
        txid = new.sendtoaddress(addresses[1], 3)
        new.generate(1)
        assert_equal(new.gettransaction(txid)["confirmations"], 1)
        self.stop_node(new.index)

    def run_test(self):
        for i, kind in enumerate(KINDS):
            release, older_release, new = self.nodes[i * 3:i * 3 + 3]
            self.test_datadir(kind, release, new)
            self.test_wallet_file(kind, older_release, new)


if __name__ == '__main__':
    PreviousReleaseWalletTest().main()
