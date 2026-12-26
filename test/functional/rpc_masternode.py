#!/usr/bin/env python3
# Copyright (c) 2020-2021 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
import os

from test_framework.test_framework import GoByteTestFramework
from test_framework.util import assert_equal, get_chain_folder, p2p_port, wait_until

'''
rpc_masternode.py

Test "masternode" rpc subcommands
'''

class RPCMasternodeTest(GoByteTestFramework):
    def set_test_params(self):
        self.set_gobyte_test_params(4, 3, fast_dip3_enforcement=True)

    def run_test(self):
        self.log.info("test that results from `winners` and `payments` RPCs match")
        blockhash = ""
        payments = []
        # we expect some masternodes to have 0 operator reward and some to have non-0 operator reward
        checked_0_operator_reward = False
        checked_non_0_operator_reward = False
        while not checked_0_operator_reward or not checked_non_0_operator_reward:
            self.nodes[0].generate(1)
            bi = self.nodes[0].getblockchaininfo()
            height = bi["blocks"]
            blockhash = bi["bestblockhash"]
            winners_payee = self.nodes[0].masternode("winners")[str(height)]
            payments = self.nodes[0].masternode("payments", blockhash)
            assert_equal(len(payments), 1)
            payments_block = payments[0]
            payments_block_payees = payments_block["masternodes"][0]["payees"]
            payments_payee = ""
            for i in range(0, len(payments_block_payees)):
                payments_payee += payments_block_payees[i]["address"]
                if i < len(payments_block_payees) - 1:
                    payments_payee += ", "
            assert_equal(payments_block["height"], height)
            assert_equal(payments_block["blockhash"], blockhash)
            assert_equal(winners_payee, payments_payee)
            if len(payments_block_payees) == 1:
                checked_0_operator_reward = True
            if len(payments_block_payees) > 1:
                checked_non_0_operator_reward = True

        self.log.info("test various `payments` RPC options")
        payments1 = self.nodes[0].masternode("payments", blockhash, -1)
        assert_equal(payments, payments1)
        payments2_1 = self.nodes[0].masternode("payments", blockhash, 2)
        # using chaintip as a start block should return 1 block only
        assert_equal(len(payments2_1), 1)
        assert_equal(payments[0], payments2_1[0])
        payments2_2 = self.nodes[0].masternode("payments", blockhash, -2)
        # using chaintip as a start block should return 2 blocks now, with the tip being the last one
        assert_equal(len(payments2_2), 2)
        assert_equal(payments[0], payments2_2[-1])

        self.log.info("test that `masternode payments` results at chaintip match `getblocktemplate` results for that block")
        gbt_masternode = self.nodes[0].getblocktemplate()["masternode"]
        self.nodes[0].generate(1)
        payments_masternode = self.nodes[0].masternode("payments")[0]["masternodes"][0]
        for i in range(0, len(gbt_masternode)):
            assert_equal(gbt_masternode[i]["payee"], payments_masternode["payees"][i]["address"])
            assert_equal(gbt_masternode[i]["script"], payments_masternode["payees"][i]["script"])
            assert_equal(gbt_masternode[i]["amount"], payments_masternode["payees"][i]["amount"])

        self.log.info("test that `masternode connect` opens a masternode connection rather than a probe")
        mn_a, mn_b = self.mninfo[0], self.mninfo[1]
        node_a, node_b = mn_a.node, mn_b.node
        wait_until(lambda: all(n.masternode("status")["state"] == "READY" for n in (node_a, node_b)))

        def mn_peers(node):
            return [p for p in node.getpeerinfo() if p["masternode"]]

        def mn_link():
            """Direction of the only masternode connection between A and B, once both ends have verified it"""
            peers_a, peers_b = mn_peers(node_a), mn_peers(node_b)
            if len(peers_a) != 1 or len(peers_b) != 1:
                return None
            peer_a, peer_b = peers_a[0], peers_b[0]
            if peer_a.get("verified_proregtx_hash") != mn_b.proTxHash or peer_b.get("verified_proregtx_hash") != mn_a.proTxHash:
                return None
            if peer_a["inbound"] == peer_b["inbound"]:
                return None
            return "B->A" if peer_a["inbound"] else "A->B"

        assert_equal(mn_peers(node_a), [])
        assert_equal(mn_peers(node_b), [])
        assert_equal(node_a.masternode("connect", "127.0.0.1:%d" % p2p_port(node_b.index)), "successfully connected")
        # A probe sends no MNAUTH and is dropped as soon as the peer's arrives, so neither side would verify it
        wait_until(lambda: mn_link() == "A->B")

        self.log.info("test that a second masternode connection between the same pair converges to one")
        # Which side logs the duplicate depends on the deterministic outbound order of the two masternodes;
        # only one of them is sure to see both connections verified
        dup_logs = []
        for node, peer_protx in ((node_a, mn_b.proTxHash), (node_b, mn_a.proTxHash)):
            debug_log = os.path.join(node.datadir, get_chain_folder(node.datadir, node.chain), 'debug.log')
            dup_logs.append((debug_log, os.path.getsize(debug_log), ("Masternode %s has already verified as peer" % peer_protx).encode()))

        def resolved_duplicate():
            for debug_log, size, msg in dup_logs:
                with open(debug_log, "rb") as dl:
                    dl.seek(size)
                    if msg in dl.read():
                        return True
            return False

        assert_equal(node_b.masternode("connect", "127.0.0.1:%d" % p2p_port(node_a.index)), "successfully connected")
        wait_until(resolved_duplicate)
        wait_until(lambda: mn_link() is not None)


if __name__ == '__main__':
    RPCMasternodeTest().main()
