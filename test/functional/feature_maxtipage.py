#!/usr/bin/env python3
# Copyright (c) 2022 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the -maxtipage parameter.

A node stays in initial block download as long as the time of its tip is more than -maxtipage seconds in the
past."""

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, connect_nodes, set_node_times

DEFAULT_MAX_TIP_AGE = 6 * 60 * 60


class MaxTipAgeTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 2

    def check_ibd(self, expected):
        self.sync_blocks()
        assert_equal(self.nodes[1].getblockchaininfo()['initialblockdownload'], expected)

    def test_maxtipage(self, maxtipage, args):
        miner, node = self.nodes
        # Leaving IBD is permanent until the next start. Start far enough ahead of the last block to be in IBD.
        self.mocktime += 10 * DEFAULT_MAX_TIP_AGE
        self.nodes[1].mocktime = self.mocktime
        self.restart_node(1, args)
        connect_nodes(miner, 1)
        set_node_times([node], self.mocktime)

        for delta in [5, 4, 3, 2, 1]:
            miner.setmocktime(self.mocktime - maxtipage - delta)
            miner.generate(1)
            self.check_ibd(True)

        miner.setmocktime(self.mocktime - maxtipage)
        miner.generate(1)
        self.check_ibd(False)

    def run_test(self):
        self.log.info("Test the default of 6 hours")
        self.test_maxtipage(DEFAULT_MAX_TIP_AGE, [])

        for hours in [5, 2, 1]:
            self.log.info("Test {} hours".format(hours))
            self.test_maxtipage(hours * 60 * 60, ['-maxtipage={}'.format(hours * 60 * 60)])


if __name__ == '__main__':
    MaxTipAgeTest().main()
