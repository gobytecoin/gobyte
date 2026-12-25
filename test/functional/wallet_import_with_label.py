#!/usr/bin/env python3
# Copyright (c) 2018-2021 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the labels of addresses that are imported with importaddress and then with importprivkey."""

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal


class ImportWithLabel(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 2
        self.setup_clean_chain = True

    def check_address(self, address, label, watch_only):
        info = self.nodes[1].getaddressinfo(address)
        assert_equal(info['iswatchonly'], watch_only)
        assert_equal(info['ismine'], not watch_only)
        assert_equal([entry['name'] for entry in info['labels']], [label])

    def test_import(self, address_label, key_label, expected_label):
        address = self.nodes[0].getnewaddress()
        self.nodes[1].importaddress(address, *address_label)
        self.check_address(address, address_label[0] if address_label else "", watch_only=True)
        self.nodes[1].importprivkey(self.nodes[0].dumpprivkey(address), *key_label)
        self.check_address(address, expected_label, watch_only=False)

    def run_test(self):
        self.log.info("Importing the key without a label keeps the label of the address")
        self.test_import(["Address label"], [], "Address label")
        self.log.info("Importing the key with a label sets the label")
        self.test_import([], ["Key label"], "Key label")
        self.log.info("Importing the key with another label replaces the label")
        self.test_import(["Other address label"], ["Other key label"], "Other key label")


if __name__ == '__main__':
    ImportWithLabel().main()
