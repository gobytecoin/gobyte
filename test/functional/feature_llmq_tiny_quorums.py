#!/usr/bin/env python3
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""Test that masternodes don't hang when only one or two of them are left for a quorum."""

from test_framework.test_framework import GoByteTestFramework
from test_framework.util import assert_equal, sync_blocks


class LLMQTinyQuorumsTest(GoByteTestFramework):
    def set_test_params(self):
        self.set_gobyte_test_params(3, 2, fast_dip3_enforcement=True)

    def check_connections(self, mninfos):
        # Start a new DKG interval, so that the members are chosen from the current list
        nodes = [self.nodes[0]] + [mn.node for mn in mninfos]
        self.bump_mocktime(1, nodes=nodes)
        self.nodes[0].generate(24 - self.nodes[0].getblockcount() % 24)
        sync_blocks(nodes)
        for mn in mninfos:
            connections = mn.node.quorum("dkgstatus")["quorumConnections"]["llmq_test"]
            assert_equal([c["proTxHash"] for c in connections], [other.proTxHash for other in mninfos if other is not mn])

    def run_test(self):
        node = self.nodes[0]
        node.spork("SPORK_17_QUORUM_DKG_ENABLED", 0)
        # Without quorums there are no InstantSend locks, which transactions would wait for before they are mined
        node.spork("SPORK_2_INSTANTSEND_ENABLED", 4070908800)
        self.wait_for_sporks_same()

        self.log.info("Two masternodes connect to each other")
        self.check_connections(self.mninfo)

        self.log.info("A single masternode has nobody to connect to")
        removed = self.mninfo[1]
        self.stop_node(removed.node.index)
        node.lockunspent(True, [{"txid": removed.collateral_txid, "vout": removed.collateral_vout}])
        raw_tx = node.createrawtransaction([{"txid": removed.collateral_txid, "vout": removed.collateral_vout}], {node.getnewaddress(): 999.9999})
        node.sendrawtransaction(node.signrawtransactionwithwallet(raw_tx)["hex"])
        node.generate(1)
        assert_equal(node.protx("list", "valid"), [self.mninfo[0].proTxHash])
        self.check_connections(self.mninfo[:1])


if __name__ == '__main__':
    LLMQTinyQuorumsTest().main()
