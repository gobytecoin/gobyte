#!/usr/bin/env python3
# Copyright (c) 2019 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test that we reject low difficulty headers to prevent our block tree from filling up with useless bloat."""

import os

from test_framework.messages import CBlockHeader, FromHex, msg_headers
from test_framework.mininode import P2PInterface, network_thread_join, network_thread_start
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import get_datadir_path

CHECKPOINT = {
    'height': 500,
    'hash': '00000000009d382b57dda9a0e169d1f3f6f384eff5aecbf24329457bb1b30962',
    'branchlen': 500,
    'status': 'headers-only',
}


class RejectLowDifficultyHeadersTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        # Use mainnet because it has an early checkpoint, the new testnet has none.
        # -connect=0 keeps the nodes away from the real network.
        self.chain = 'mainnet'
        self.num_nodes = 2
        # The framework's default for -sporkaddr is only valid on test networks
        self.node_args = ["-connect=0", "-dnsseed=0", "-listen=1", "-sporkaddr=GS7REhk1msjCJsmcUdSdpgYBiiyjA1eM6Z"]
        self.extra_args = [self.node_args] * 2

    def add_options(self, parser):
        parser.add_option(
            '--datafile',
            dest='datafile',
            default='data/blockheader_mainnet.hex',
            help='Test data file (default: %default)',
        )

    def setup_chain(self):
        super().setup_chain()
        # The headers are newer than the mocktime of the framework
        self.disable_mocktime()
        for i in range(self.num_nodes):
            datadir = get_datadir_path(self.options.tmpdir, i)
            # The section for mainnet is called "main", and there is no option that selects it
            conf_path = os.path.join(datadir, "gobyte.conf")
            with open(conf_path, encoding='utf8') as f:
                conf = f.read()
            with open(conf_path, 'w', encoding='utf8') as f:
                f.write(conf.replace("mainnet=1]\n", "").replace("[mainnet]", "[main]"))
            # Mainnet has no folder of its own, but the framework looks for one
            os.symlink(".", os.path.join(datadir, self.chain))

    def setup_network(self):
        # Node 1 must not learn the headers of node 0
        self.setup_nodes()

    def connect_peer(self, node):
        network_thread_join()
        peer = node.add_p2p_connection(P2PInterface())
        network_thread_start()
        peer.wait_for_verack()
        return peer

    def run_test(self):
        self.log.info("Read headers data")
        headers_file_path = os.path.join(os.path.dirname(os.path.realpath(__file__)), self.options.datafile)
        with open(headers_file_path, encoding='utf-8') as headers_data:
            h_lines = [line.strip() for line in headers_data.readlines()]

        # The headers data is taken from mainnet for early blocks from genesis until the first checkpoint. There are
        # two headers with valid POW at height 1 and 2, forking off from genesis. They are indicated by the FORK_PREFIX.
        FORK_PREFIX = 'fork:'
        headers = [FromHex(CBlockHeader(), line) for line in h_lines if not line.startswith(FORK_PREFIX)]
        headers_fork = [FromHex(CBlockHeader(), line[len(FORK_PREFIX):]) for line in h_lines if line.startswith(FORK_PREFIX)]
        headers_fork[-1].calc_sha256()
        fork_tip = {
            'height': 2,
            'hash': headers_fork[-1].hash,
            'branchlen': 2,
            'status': 'headers-only',
        }

        self.log.info("Feed all non-fork headers, including and up to the first checkpoint")
        peer_checkpoint = self.connect_peer(self.nodes[0])
        peer_checkpoint.send_and_ping(msg_headers(headers))
        assert CHECKPOINT in self.chaintips(0)

        self.log.info("Feed all fork headers (fails due to checkpoint)")
        with self.nodes[0].assert_debug_log(['bad-fork-prior-to-checkpoint']):
            peer_checkpoint.send_message(msg_headers(headers_fork))
            peer_checkpoint.wait_for_disconnect()
        assert fork_tip not in self.chaintips(0)

        self.log.info("Feed all fork headers (succeeds without checkpoint)")
        # On node 0 it succeeds because checkpoints are disabled
        self.stop_node(0)
        self.start_node(0, self.node_args + ['-checkpoints=0'])
        self.nodes[0].clearbanned()
        assert CHECKPOINT in self.chaintips(0)
        peer_no_checkpoint = self.connect_peer(self.nodes[0])
        peer_no_checkpoint.send_and_ping(msg_headers(headers_fork))
        assert fork_tip in self.chaintips(0)
        self.nodes[0].disconnect_p2ps()

        # On node 1 it succeeds because no checkpoint has been reached yet by a chain tip
        peer_before_checkpoint = self.connect_peer(self.nodes[1])
        peer_before_checkpoint.send_and_ping(msg_headers(headers_fork))
        assert fork_tip in self.chaintips(1)

    def chaintips(self, i):
        """Return the chain tips with only the fields that this test compares"""
        return [{key: tip[key] for key in CHECKPOINT} for tip in self.nodes[i].getchaintips()]


if __name__ == '__main__':
    RejectLowDifficultyHeadersTest().main()
