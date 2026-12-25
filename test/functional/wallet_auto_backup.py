#!/usr/bin/env python3
# Copyright (c) 2026 The Dash Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the automatic wallet backups."""

import datetime
import os

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal


class WalletAutoBackupTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1
        self.setup_clean_chain = True
        self.extra_args = [['-createwalletbackups=3']]

    def backup_name(self, wallet, minutes_ago=0):
        date = datetime.datetime.utcfromtimestamp(self.mocktime - 60 * minutes_ago)
        return "{}.{}".format(wallet, date.strftime("%Y-%m-%d-%H-%M"))

    def add_file(self, name, age):
        """Create a file in the backup folder. The node uses the file times to find the oldest backups."""
        path = os.path.join(self.backups_dir, name)
        open(path, 'w', encoding='utf8').close()
        now = datetime.datetime.now().timestamp()
        os.utime(path, (now - age, now - age))

    def run_test(self):
        node = self.nodes[0]
        self.backups_dir = os.path.join(node.datadir, self.chain, 'backups')

        self.log.info("Creating a wallet doesn't prune the backups of other wallets")
        node.createwallet("alice")
        node.unloadwallet("alice")
        for name in os.listdir(self.backups_dir):
            if name.startswith("alice."):
                os.remove(os.path.join(self.backups_dir, name))

        old = [self.backup_name("alice", 60 * i) for i in range(1, 5)]
        for i, name in enumerate(old):
            self.add_file(name, 3600 * (i + 1))
        others = [self.backup_name("bob", 60 * 24 * 30), "notes.txt"]
        for name in others:
            self.add_file(name, 3600 * 24 * 30)
        before = set(os.listdir(self.backups_dir))

        self.log.info("Loading a wallet writes a backup and keeps only the newest three of that wallet")
        node.loadwallet("alice")
        new = self.backup_name("alice")
        assert_equal(set(os.listdir(self.backups_dir)), before - set(old[2:]) | {new})
        # The new backup is a real copy of the wallet
        assert os.path.getsize(os.path.join(self.backups_dir, new)) > 0

        self.log.info("Loading it again in the same minute keeps the first backup")
        node.unloadwallet("alice")
        assert "file already exists" in node.loadwallet("alice")["warning"]
        assert_equal(set(os.listdir(self.backups_dir)), before - set(old[2:]) | {new})


if __name__ == '__main__':
    WalletAutoBackupTest().main()
