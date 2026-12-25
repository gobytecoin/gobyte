#!/usr/bin/env python3
# Copyright (c) 2021-2022 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test that the node survives being stopped at any point of its startup, and notices missing or damaged files."""

import glob
import os
import shutil
import time

from test_framework.test_framework import BitcoinTestFramework, SkipTest
from test_framework.util import assert_equal


class InitStressTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1

    def terminate_after(self, line):
        """Start the node and send SIGTERM as soon as it logs the line"""
        node = self.nodes[0]
        debug_log = os.path.join(node.datadir, self.chain, 'debug.log')
        start = os.path.getsize(debug_log)
        node.start(['-txindex=1'])
        deadline = time.time() + 60
        while True:
            with open(debug_log, 'rb') as log:
                log.seek(start)
                if line in log.read():
                    break
            assert time.time() < deadline, "The node didn't log {}".format(line)
            assert node.process.poll() is None, "The node stopped before it logged {}".format(line)
            time.sleep(0.01)
        node.process.terminate()
        node.process.wait(timeout=120)
        self.reset_node()

    def reset_node(self):
        """Forget the stopped process"""
        node = self.nodes[0]
        node.running = False
        node.process = None
        node.rpc_connected = False
        node.rpc = None

    def check_clean_start(self):
        self.start_node(0, ['-txindex=1'])
        assert_equal(self.nodes[0].getblockcount(), 200)
        self.stop_node(0)

    def run_test(self):
        if os.name == 'nt':
            raise SkipTest("Windows can't send SIGTERM")
        node = self.nodes[0]
        self.stop_node(0)
        # The cached chain has no transaction index
        self.start_node(0, ['-txindex=1', '-reindex'])
        node.waitforblockheight(200)
        self.stop_node(0)

        for line in [
            b'scheduler thread start',
            b'Using wallet directory',
            b'init message: Loading block index',
            b'init message: Verifying blocks',
            b'Loaded best chain',
            b'init message: Loading wallet',
            b'init message: Loading masternode cache',
            b'net thread start',
            b'msghand thread start',
            b'init message: Done loading',
        ]:
            self.log.info("Stop the node after {}".format(line))
            self.terminate_after(line)
        self.check_clean_start()

        chain_dir = os.path.join(node.datadir, self.chain)
        backup_dir = os.path.join(self.options.tmpdir, 'backup')
        os.mkdir(backup_dir)
        for name in ['blocks', 'chainstate']:
            shutil.copytree(os.path.join(chain_dir, name), os.path.join(backup_dir, name))

        def remove(path):
            os.remove(path)

        def damage(path):
            with open(path, 'r+b') as file:
                # Skip the genesis block, it isn't checked
                file.seek(1000)
                file.write(b'1' * 200)

        for pattern, change, error in [
            ('blocks/index/*.ldb', remove, 'Error opening block database'),
            ('chainstate/*.ldb', remove, 'Error opening block database'),
            ('blocks/blk*.dat', remove, 'Error loading block database'),
            ('blocks/blk*.dat', damage, 'Corrupted block database detected'),
        ]:
            self.log.info("{} {}".format(change.__name__, pattern))
            paths = glob.glob(os.path.join(chain_dir, pattern))
            assert paths
            for path in paths:
                change(path)
            node.assert_start_raises_init_error(['-txindex=1', '-checkblocks=200', '-checklevel=4'], error, partial_match=True)
            for name in ['blocks', 'chainstate']:
                shutil.rmtree(os.path.join(chain_dir, name))
                shutil.copytree(os.path.join(backup_dir, name), os.path.join(chain_dir, name))
            self.check_clean_start()

        # The framework stops the node at the end
        self.start_node(0, ['-txindex=1'])


if __name__ == '__main__':
    InitStressTest().main()
