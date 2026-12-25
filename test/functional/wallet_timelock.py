#!/usr/bin/env python3
# Copyright (c) 2022 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test that the clock can't change whether the wallet sees a confirmed transaction with a lock time as final."""

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal


class WalletLocktimeTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1

    def run_test(self):
        node = self.nodes[0]
        mtp_tip = node.getblockheader(node.getbestblockhash())["mediantime"]

        self.log.info("Send to a new address with a lock time")
        label = "timelock⌛🔓"
        address = node.getnewaddress(label)
        raw_tx = node.createrawtransaction([], {address: 5}, mtp_tip - 1)
        funded = node.fundrawtransaction(raw_tx)["hex"]
        assert_equal(node.decoderawtransaction(funded)["locktime"], mtp_tip - 1)
        # The lock time only counts if an input isn't final
        assert any(vin["sequence"] != 0xffffffff for vin in node.decoderawtransaction(funded)["vin"])
        node.sendrawtransaction(node.signrawtransactionwithwallet(funded)["hex"])
        node.generate(1)

        def wallet_state():
            return [
                node.getreceivedbyaddress(address),
                node.getreceivedbylabel(label),
                [entry for entry in node.listreceivedbyaddress() if entry["address"] == address],
                node.listreceivedbylabel(),
                node.getbalance(),
                node.listunspent(1),
            ]

        self.log.info("Set the clock to a time at which the transaction would not be final")
        before = wallet_state()
        assert_equal(before[0], 5)
        node.setmocktime(mtp_tip - 1)
        assert_equal(wallet_state(), before)


if __name__ == "__main__":
    WalletLocktimeTest().main()
