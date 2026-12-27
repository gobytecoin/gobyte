#!/usr/bin/env python3
# Copyright (c) 2023 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test wallet-reindex interaction."""

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, wait_until

BLOCK_TIME = 60 * 10


class WalletReindexTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1
        self.setup_clean_chain = True

    def run_test(self):
        node = self.nodes[0]
        self.bump_mocktime(1)
        node.generate(110)

        self.log.info("Fund the address that the second wallet will watch")
        wallet_addr = node.getnewaddress()
        tx_id = node.sendtoaddress(wallet_addr, 2)
        # Generate 50 blocks, one every 10 min to surpass the 2 hours rescan window the wallet has
        for _ in range(50):
            node.generate(1)
            self.bump_mocktime(BLOCK_TIME)

        self.log.info("Watch the address without a rescan, the wallet doesn't know the transaction")
        node.createwallet('watch_only')
        watch_only = node.get_wallet_rpc('watch_only')
        watch_only.importaddress(wallet_addr, "", False)
        assert_equal(watch_only.listtransactions("*", 10, 0, True), [])

        self.log.info("Rescan the wallet to detect the missing transaction")
        watch_only.rescanblockchain()
        self.check_wallet(node, tx_id)

        self.log.info("Reindex and check that the transaction is still confirmed")
        for option in ('-reindex', '-reindex-chainstate'):
            self.restart_node(0, ['-wallet=', '-wallet=watch_only', option])
            wait_until(lambda: node.getblockcount() == 160, timeout=60)
            node.syncwithvalidationinterfacequeue()
            self.check_wallet(node, tx_id)

    def check_wallet(self, node, tx_id):
        watch_only = node.get_wallet_rpc('watch_only')
        assert_equal(watch_only.gettransaction(tx_id, True)['confirmations'], 50)
        assert_equal(watch_only.getbalance("*", 1, False, True), 2)
        assert_equal(watch_only.getbalance(), 0)
        assert_equal(node.get_wallet_rpc('').gettransaction(tx_id)['confirmations'], 50)


if __name__ == '__main__':
    WalletReindexTest().main()
