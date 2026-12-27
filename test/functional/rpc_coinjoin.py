#!/usr/bin/env python3
# Copyright (c) 2019-2021 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

import time

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import JSONRPCException, assert_equal, force_finish_mnsync, wait_until

'''
rpc_coinjoin.py

Tests CoinJoin basic RPC
'''

class CoinJoinTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1
        # Mixing stops itself without automatic backups, or when fewer than 50 keys are left
        self.extra_args = [['-createwalletbackups=1', '-keypool=100']]

    def run_test(self):
        self.test_coinjoin_start_stop()
        self.test_coinjoin_setamount()
        self.test_coinjoin_setrounds()
        self.test_new_keypool_stops_mixing()
        self.test_load_and_unload_during_maintenance()

    def test_coinjoin_start_stop(self):
        # Start Mixing
        self.nodes[0].coinjoin("start")
        # Get CoinJoin info
        cj_info = self.nodes[0].getcoinjoininfo()
        # Ensure that it started properly
        assert_equal(cj_info['enabled'], True)
        assert_equal(cj_info['running'], True)

        # Stop mixing
        self.nodes[0].coinjoin("stop")
        # Get CoinJoin info
        cj_info = self.nodes[0].getcoinjoininfo()
        # Ensure that it stopped properly
        assert_equal(cj_info['enabled'], True)
        assert_equal(cj_info['running'], False)

    def test_coinjoin_setamount(self):
        # Try normal values
        self.nodes[0].setcoinjoinamount(50)
        cj_info = self.nodes[0].getcoinjoininfo()
        assert_equal(cj_info['max_amount'], 50)

        # Try large values
        self.nodes[0].setcoinjoinamount(1200000)
        cj_info = self.nodes[0].getcoinjoininfo()
        assert_equal(cj_info['max_amount'], 1200000)

    def test_coinjoin_setrounds(self):
        # Try normal values
        self.nodes[0].setcoinjoinrounds(5)
        cj_info = self.nodes[0].getcoinjoininfo()
        assert_equal(cj_info['max_rounds'], 5)

    def test_new_keypool_stops_mixing(self):
        self.log.info('A new keypool should stop mixing')
        self.nodes[0].createwallet('keypool')
        wallet = self.nodes[0].get_wallet_rpc('keypool')
        wallet.coinjoin('start')
        assert_equal(wallet.getcoinjoininfo()['running'], True)
        # Makes a new keypool, and stops mixing while it holds the lock of the wallet
        wallet.upgradetohd()
        assert_equal(wallet.getcoinjoininfo()['running'], False)
        wallet.unloadwallet()

    def test_load_and_unload_during_maintenance(self):
        # Once per second, the scheduler goes through the CoinJoin managers of all wallets. Adding and removing wallets at
        # the same time used to be a data race. This test rarely notices that, and only in a build with TSan. The unit test
        # coinjoin_maintenance_while_wallets_change always does.
        self.log.info('Load and unload wallets while the CoinJoin maintenance runs')
        node = self.nodes[0]
        force_finish_mnsync(node)  # the maintenance does nothing before that
        names = ['mixing1', 'mixing2']
        for name in names:
            node.createwallet(name)
            node.unloadwallet(name)

        stop_time = time.time() + 5
        while time.time() < stop_time:
            for name in names:
                wait_until(lambda: self.try_load(name), timeout=30)
                wallet = node.get_wallet_rpc(name)
                wallet.coinjoin('start')
                assert_equal(wallet.getcoinjoininfo()['running'], True)
                node.unloadwallet(name)
        assert_equal(node.listwallets(), [''])

    def try_load(self, name):
        # If the maintenance still uses the manager of an unloaded wallet, the wallet can't be loaded again until it is done
        try:
            self.nodes[0].loadwallet(name)
        except JSONRPCException as e:
            if 'Duplicate -wallet filename specified' not in e.error['message']:
                raise
            return False
        return True


if __name__ == '__main__':
    CoinJoinTest().main()
