#!/usr/bin/env python3
# Copyright (c) 2018 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test RPC help output."""

import configparser

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error


class HelpRpcTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1
        # Deprecated commands have no help without this
        self.extra_args = [['-deprecatedrpc=accounts']]

    def run_test(self):
        config = configparser.ConfigParser()
        with open(self.options.configfile, encoding='utf-8') as f:
            config.read_file(f)
        self.components = config["components"]
        self.test_categories()
        self.test_all_commands()
        assert 'getnewaddress ( "label" )' in self.nodes[0].help('getnewaddress')

    def test_categories(self):
        node = self.nodes[0]

        # wrong argument count, the second argument is for subcommands
        assert_raises_rpc_error(-1, 'help', node.help, 'foo', 'bar', 'foobar')

        # invalid argument
        assert_raises_rpc_error(-1, 'JSON value is not a string as expected', node.help, 0)

        # help of unknown command
        assert_equal(node.help('foo'), 'help: unknown command: foo')

        # command titles
        titles = [line[3:-3] for line in node.help().splitlines() if line.startswith('==')]

        components = ['Addressindex', 'Blockchain', 'Control', 'Evo', 'Generating', 'Gobyte', 'Mining', 'Network', 'Rawtransactions', 'Util', 'Wallet']
        if self.components.getboolean("ENABLE_ZMQ"):
            components.append('Zmq')

        assert_equal(titles, components)

    def test_all_commands(self):
        self.log.info("Make sure the node can generate the help of every command without crashing")
        node = self.nodes[0]
        calls = [line.split(' ', 1)[0] for line in node.help().splitlines() if line and not line.startswith('==')]
        for call in calls:
            assert not node.help(call).startswith('help: unknown command'), call


if __name__ == '__main__':
    HelpRpcTest().main()
