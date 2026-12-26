#!/usr/bin/env python3
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test that this version and the previous release agree about blocks.

A node of this version and one of the previous release mine in turns, on both sides of the
regtest heights where rules change. They have to stay connected and always have the same tip.

Download the previous release first:

test/get_previous_releases.py -b

0.16.2.2 and older can't be used, they have another regtest genesis block.
"""

import os

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, connect_nodes_bi

# Replace the release candidate when 0.16.2.3 is released
PREVIOUS_RELEASE = "v0.16.2.3-rc2"
PREVIOUS_VERSION = 160203

# DIP3 has a fixed height. DIP8 has the same one here, the previous release activates it by signalling.
DIP3_DIP8_HEIGHT = 432
# After DIP3 enforcement (500), BIP66 (1251), BIP65 (1351), and the reward reallocation
# and the first superblock height (both 1500)
LAST_HEIGHT = 1510


class PreviousReleaseBlocksTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 2

    def setup_network(self):
        self.skip_if_no_previous_releases()
        bin_dir = os.path.join(self.options.previous_releases_path, PREVIOUS_RELEASE, "bin")
        self.add_nodes(
            self.num_nodes,
            versions=[None, PREVIOUS_VERSION],
            binary=[self.options.bitcoind, os.path.join(bin_dir, "gobyted")],
            binary_cli=[self.options.bitcoincli, os.path.join(bin_dir, "gobyte-cli")],
        )
        self.start_nodes()
        connect_nodes_bi(self.nodes, 0, 1)

    def mine_in_turns(self, last_height):
        for height in range(self.nodes[0].getblockcount() + 1, last_height + 1):
            self.nodes[height % 2].generate(1)
            self.sync_blocks(wait=0.02)

    def check_tip(self, cbtx_version, status):
        for node in self.nodes:
            coinbase = node.getblock(node.getbestblockhash(), 2)["tx"][0]
            assert_equal(coinbase.get("cbTx", {}).get("version"), cbtx_version)
            softforks = node.getblockchaininfo()["bip9_softforks"]
            assert_equal([softforks[name]["status"] for name in ["dip0003", "dip0008"]], [status, status])

    def run_test(self):
        assert_equal(self.nodes[1].getnetworkinfo()["version"], PREVIOUS_VERSION)
        peers = [[peer["id"] for peer in node.getpeerinfo()] for node in self.nodes]

        self.log.info("Mine in turns up to the last block before DIP3 and DIP8")
        self.mine_in_turns(DIP3_DIP8_HEIGHT - 2)
        self.check_tip(cbtx_version=None, status="locked_in")
        self.mine_in_turns(DIP3_DIP8_HEIGHT - 1)
        # The status is the one of the next block
        self.check_tip(cbtx_version=None, status="active")

        self.log.info("Activate DIP3 and DIP8")
        self.mine_in_turns(DIP3_DIP8_HEIGHT)
        self.check_tip(cbtx_version=2, status="active")

        self.log.info("Mine in turns until the later rules are active too")
        self.mine_in_turns(LAST_HEIGHT)
        self.check_tip(cbtx_version=2, status="active")
        for node in self.nodes:
            assert_equal(node.getblockchaininfo()["bip9_softforks"]["realloc"]["status"], "active")

        self.log.info("The nodes never disconnected or punished each other")
        for node, peer_ids in zip(self.nodes, peers):
            assert_equal([(peer["id"], peer["banscore"]) for peer in node.getpeerinfo()], [(peer_id, 0) for peer_id in peer_ids])
            assert_equal(node.listbanned(), [])


if __name__ == '__main__':
    PreviousReleaseBlocksTest().main()
