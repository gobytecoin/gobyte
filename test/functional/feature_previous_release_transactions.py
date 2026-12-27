#!/usr/bin/env python3
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test that this version and the previous release relay and mine each other's transactions.

This covers payments and all masternode transactions, in both directions. Both nodes have to know the
same masternodes afterwards.
"""

from test_framework.test_framework import BitcoinTestFramework, PREVIOUS_RELEASE
from test_framework.util import assert_equal, connect_nodes_bi, wait_until


class PreviousReleaseTransactionsTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 2
        # Regtest's LLMQ_TEST_V17 starts with DIP0020. No other network has it, and the previous release doesn't know it
        self.extra_args = [["-vbparams=dip0020:999999999999:999999999999"], []]

    def setup_network(self):
        self.skip_if_no_previous_releases()
        self.add_release_nodes([None, PREVIOUS_RELEASE], extra_args=self.extra_args)
        self.start_nodes()
        connect_nodes_bi(self.nodes, 0, 1)

    def relay_and_mine(self, txid, sender, receiver):
        """The receiver gets the transaction from the sender and mines it"""
        # Transactions are announced with a delay
        self.bump_mocktime(60)
        wait_until(lambda: txid in receiver.getrawmempool(), timeout=30)
        assert_equal(receiver.getrawtransaction(txid), sender.getrawtransaction(txid))
        # A transaction without an InstantSend lock is mined after 10 minutes at the latest
        self.bump_mocktime(601)
        block_hash = receiver.generate(1)[0]
        self.sync_blocks()
        for node in self.nodes:
            assert txid in node.getblock(block_hash)["tx"]
        assert_equal(self.nodes[0].protx("diff", 1, self.nodes[0].getblockcount()),
                     self.nodes[1].protx("diff", 1, self.nodes[1].getblockcount()))

    def masternode_state(self, pro_tx_hash):
        states = [node.protx("info", pro_tx_hash)["state"] for node in self.nodes]
        # Fields that only one version shows don't matter here
        common = set(states[0]) & set(states[1])
        assert_equal({key: states[0][key] for key in common}, {key: states[1][key] for key in common})
        assert {"service", "pubKeyOperator", "votingAddress", "payoutAddress", "PoSeBanHeight", "revocationReason"} <= common
        return states[0]

    def test_direction(self, sender, receiver, port):
        self.log.info("Payment")
        txid = sender.sendtoaddress(receiver.getnewaddress(), 2)
        self.relay_and_mine(txid, sender, receiver)
        assert_equal(receiver.gettransaction(txid)["amount"], 2)

        self.log.info("Payment to many outputs, sent back")
        txid = sender.sendmany("", {receiver.getnewaddress(): 1 for _ in range(20)})
        self.relay_and_mine(txid, sender, receiver)

        self.log.info("ProRegTx")
        funds = sender.getnewaddress()
        self.relay_and_mine(sender.sendtoaddress(funds, 1010), sender, receiver)
        keys = sender.bls("generate")
        payout = sender.getnewaddress()
        pro_tx_hash = sender.protx("register_fund", sender.getnewaddress(), "127.0.0.1:%d" % port, sender.getnewaddress(),
                                   keys["public"], sender.getnewaddress(), 0, payout, funds)
        self.relay_and_mine(pro_tx_hash, sender, receiver)
        assert_equal(self.masternode_state(pro_tx_hash)["payoutAddress"], payout)

        self.log.info("ProUpServTx")
        service = "127.0.0.2:%d" % port
        self.relay_and_mine(sender.protx("update_service", pro_tx_hash, service, keys["secret"], "", funds), sender, receiver)
        assert_equal(self.masternode_state(pro_tx_hash)["service"], service)

        self.log.info("ProUpRevTx")
        self.relay_and_mine(sender.protx("revoke", pro_tx_hash, keys["secret"], 1, funds), sender, receiver)
        assert_equal(self.masternode_state(pro_tx_hash)["revocationReason"], 1)
        for node in self.nodes:
            assert pro_tx_hash not in node.protx("list", "valid")

        self.log.info("ProUpRegTx, then the masternode comes back")
        keys = sender.bls("generate")
        self.relay_and_mine(sender.protx("update_registrar", pro_tx_hash, keys["public"], "", "", funds), sender, receiver)
        assert_equal(self.masternode_state(pro_tx_hash)["pubKeyOperator"], keys["public"])
        self.relay_and_mine(sender.protx("update_service", pro_tx_hash, service, keys["secret"], "", funds), sender, receiver)
        for node in self.nodes:
            assert pro_tx_hash in node.protx("list", "valid")
        return pro_tx_hash

    def run_test(self):
        new, old = self.nodes
        for node in self.nodes:
            node.generate(110)
            self.sync_blocks()
        new.generate(500 - new.getblockcount())
        self.sync_blocks()
        peers = [[peer["id"] for peer in node.getpeerinfo()] for node in self.nodes]

        self.log.info("From this version to the previous release")
        masternodes = [self.test_direction(new, old, 20001)]
        self.log.info("From the previous release to this version")
        masternodes.append(self.test_direction(old, new, 20002))

        self.log.info("Both pay the same masternodes")
        for i in range(4):
            block_hash = self.nodes[i % 2].generate(1)[0]
            self.sync_blocks()
            payments = [node.getblock(block_hash, 2)["tx"][0]["vout"] for node in self.nodes]
            assert_equal(payments[0], payments[1])
        for node in self.nodes:
            assert_equal(sorted(node.protx("list", "valid")), sorted(masternodes))

        self.log.info("The nodes never disconnected or punished each other")
        for node, peer_ids in zip(self.nodes, peers):
            assert_equal([(peer["id"], peer["banscore"]) for peer in node.getpeerinfo()], [(peer_id, 0) for peer_id in peer_ids])
            assert_equal(node.listbanned(), [])


if __name__ == '__main__':
    PreviousReleaseTransactionsTest().main()
