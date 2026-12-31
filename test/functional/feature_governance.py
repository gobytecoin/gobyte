#!/usr/bin/env python3
# Copyright (c) 2018-2023 The Dash Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test proposals, votes, triggers and superblocks.

In this version the node doesn't create triggers. That is the job of Sentinel, so the test does it.
"""

from decimal import Decimal
import json
import os

from test_framework.messages import uint256_to_string
from test_framework.test_framework import GoByteTestFramework
from test_framework.util import assert_equal, assert_greater_than, assert_raises_rpc_error, connect_nodes, satoshi_round, wait_until

SUPERBLOCK_CYCLE = 10
OBJECT_PROPOSAL = 1
OBJECT_TRIGGER = 2


class GoByteGovernanceTest(GoByteTestFramework):
    def set_test_params(self):
        # The budget starts at block 230 and the superblocks at block 240
        # The superblocks of the fourth masternode start earlier, so it relays triggers that the others can't use
        extra_args = [["-budgetparams=100:230:240"] for _ in range(6)]
        extra_args[4] = ["-budgetparams=100:230:200"]
        self.set_gobyte_test_params(6, 5, extra_args, fast_dip3_enforcement=True)

    def prepare_proposal(self, name, amount, payment_address):
        proposal_time = self.mocktime
        proposal = {
            "type": OBJECT_PROPOSAL,
            "name": name,
            "start_epoch": proposal_time,
            "end_epoch": proposal_time + 24 * 60 * 60,
            "payment_amount": float(amount),
            "payment_address": payment_address,
            "url": "https://gobyte.network"
        }
        proposal_hex = json.dumps(proposal).encode().hex()
        collateral_hash = self.nodes[0].gobject("prepare", uint256_to_string(0), 1, proposal_time, proposal_hex)
        return ("0", 1, proposal_time, proposal_hex, collateral_hash)

    def submit_trigger(self, node, height, payments):
        """Submit a trigger for a superblock with the given (address, amount, proposal) payments"""
        trigger = {
            "type": OBJECT_TRIGGER,
            "event_block_height": height,
            "payment_addresses": "|".join(p[0] for p in payments),
            "payment_amounts": "|".join(str(p[1]) for p in payments),
            "proposal_hashes": "|".join(p[2] for p in payments),
        }
        return node.gobject("submit", "0", 1, self.mocktime, json.dumps(trigger).encode().hex())

    def generate(self, count):
        for _ in range(count):
            self.bump_mocktime(1)
            self.nodes[0].generate(1)
        self.sync_blocks()

    def wait_for_votes(self, object_hash, yes, no):
        """Wait until every node has the same number of funding votes"""
        def check():
            results = [node.gobject("get", object_hash)["FundingResult"] for node in self.nodes]
            return all(r["YesCount"] == yes and r["NoCount"] == no for r in results)
        wait_until(check, timeout=30)

    def wait_for_object(self, object_hash):
        wait_until(lambda: all(object_hash in node.gobject("list", "all") for node in self.nodes), timeout=30)

    def coinbase_payments(self, height):
        """Return the value of the coinbase outputs of a block for each address of a proposal"""
        node = self.nodes[0]
        coinbase = node.getblock(node.getblockhash(height), 2)["tx"][0]
        outputs = [(out["scriptPubKey"].get("addresses", [None])[0], out["value"]) for out in coinbase["vout"]]
        return [(address, value) for address, value in outputs if address in self.payout_addresses]

    def check_superblock_budget(self):
        node = self.nodes[0]
        # 10% of each reward goes to the superblock. The last reward before the budget starts has none.
        budget = satoshi_round(Decimal("13.75") / 10 * SUPERBLOCK_CYCLE)
        assert_equal(node.getsuperblockbudget(230), 0)
        for superblock in (240, 250, 260, 270):
            assert_equal(node.getsuperblockbudget(superblock), budget)
        assert_equal(node.getsuperblockbudget(245), 0)
        info = node.getgovernanceinfo()
        assert_equal(info["superblockcycle"], SUPERBLOCK_CYCLE)
        assert_equal(info["nextsuperblock"], 240)
        return budget

    def run_test(self):
        node = self.nodes[0]
        masternodes = [mn.node for mn in self.mninfo]

        self.activate_dip8()
        # Without quorums, transactions would not be mined until they are 10 minutes old
        node.spork("SPORK_2_INSTANTSEND_ENABLED", 4070908800)
        node.spork("SPORK_9_SUPERBLOCKS_ENABLED", 0)
        self.wait_for_sporks_same()

        self.log.info("Prepare and submit proposals")
        assert_equal(len(node.gobject("list-prepared")), 0)
        self.payout_addresses = [node.getnewaddress() for _ in range(3)]
        amounts = [satoshi_round("1.1"), satoshi_round("3.3"), satoshi_round("9.35")]
        prepared = [self.prepare_proposal("Proposal_{}".format(i), amounts[i], self.payout_addresses[i]) for i in range(3)]
        self.generate(6)
        assert_equal(len(node.gobject("list-prepared")), 3)
        assert_equal(len(node.gobject("list")), 0)
        proposals = [node.gobject("submit", *args) for args in prepared]
        for proposal in proposals:
            self.wait_for_object(proposal)
            self.wait_for_votes(proposal, 0, 0)
        assert_equal(len(node.gobject("list", "all", "proposals")), 3)

        self.log.info("Vote for the proposals")
        for i, proposal in enumerate(proposals):
            # vote-many can't change the votes that were just made
            for mn in self.mninfo[:i + 1]:
                node.gobject("vote-alias", proposal, "funding", "no", mn.proTxHash)
            node.gobject("vote-many", proposal, "funding", "yes")
            self.wait_for_votes(proposal, self.mn_count - i - 1, i + 1)
        assert_raises_rpc_error(-8, "Can't use vote-conf for proposals", masternodes[0].gobject, "vote-conf", proposals[0], "funding", "yes")

        self.log.info("Check the budget")
        budget = self.check_superblock_budget()
        assert_greater_than(sum(amounts) + 1, budget)
        payments = list(zip(self.payout_addresses, amounts, proposals))

        self.log.info("Only masternodes can submit triggers")
        # Triggers are only accepted for the next two cycles
        self.generate(232 - node.getblockcount())
        assert_raises_rpc_error(-8, "Only valid masternodes can submit this type of object", self.submit_trigger, node, 240, payments[:2])
        winner = self.submit_trigger(masternodes[0], 240, payments[:2])
        loser = self.submit_trigger(masternodes[1], 240, payments[2:])
        for trigger in (winner, loser):
            self.wait_for_object(trigger)
        for n in self.nodes:
            assert_equal(set(n.gobject("list", "valid", "triggers")), {winner, loser})

        self.log.info("Triggers that can't be used are neither kept nor relayed")
        # No superblock can be at height 241, and 270 is more than two cycles away
        rejected = [self.submit_trigger(masternodes[2], height, payments[:2]) for height in (241, 242, 243, 244, 245, 270)]
        # They don't count for the rate limit of the masternode either
        accepted = self.submit_trigger(masternodes[2], 250, payments[2:])
        self.wait_for_object(accepted)
        for n in self.nodes:
            if n != masternodes[2]:
                assert not set(rejected) & set(n.gobject("list", "all"))

        self.log.info("A peer isn't punished for a signed trigger that only its own node can use")
        foreign = self.submit_trigger(masternodes[3], 230, payments[:2])
        dropped = "MNGOVERNANCEOBJECT -- trigger is not live at height 232 - " + foreign
        def has_dropped(n):
            with open(os.path.join(n.datadir, "regtest", "debug.log"), encoding="utf-8") as log:
                return dropped in log.read()
        wait_until(lambda: has_dropped(node), timeout=30)
        assert foreign in masternodes[3].gobject("list", "all")
        assert foreign not in node.gobject("list", "all")
        assert_equal([peer["banscore"] for peer in node.getpeerinfo()], [0] * len(node.getpeerinfo()))

        self.log.info("Vote for the triggers, each masternode with its operator key")
        for mn in masternodes[:3]:
            assert_equal(mn.gobject("vote-conf", winner, "funding", "yes")["detail"]["gobyte.conf"]["result"], "success")
        for mn in masternodes[3:]:
            assert_equal(mn.gobject("vote-conf", loser, "funding", "yes")["detail"]["gobyte.conf"]["result"], "success")
        self.wait_for_votes(winner, 3, 0)
        self.wait_for_votes(loser, 2, 0)

        self.log.info("Check that a node keeps the triggers when it restarts")
        # The node doesn't know the block height yet when it loads them. If it dropped the winner, it would reject the
        # superblock.
        restarted = self.mninfo[4]
        self.stop_node(restarted.nodeIdx)
        self.start_masternode(restarted)
        connect_nodes(restarted.node, 0)
        masternodes[4] = restarted.node
        for trigger in (winner, loser, accepted):
            assert_equal(restarted.node.gobject("get", trigger)["fCachedDelete"], False)
        assert_equal(set(restarted.node.gobject("list", "valid", "triggers")), {winner, loser, accepted})
        self.wait_for_votes(winner, 3, 0)

        self.log.info("Check that the superblock pays for the trigger with the most votes")
        self.generate(239 - node.getblockcount())
        assert_equal(self.coinbase_payments(239), [])
        self.generate(1)
        assert_equal(self.coinbase_payments(240), [(p[0], p[1]) for p in payments[:2]])

        self.log.info("Check that a superblock without a trigger pays nothing")
        self.generate(10)
        assert_equal(node.getblockcount(), 250)
        assert_equal(self.coinbase_payments(250), [])

        self.log.info("Check that a superblock without enough votes for its trigger pays nothing")
        trigger = self.submit_trigger(masternodes[2], 260, payments[2:])
        self.wait_for_object(trigger)
        masternodes[2].gobject("vote-conf", trigger, "funding", "yes")
        for mn in masternodes[3:]:
            mn.gobject("vote-conf", trigger, "funding", "no")
        self.wait_for_votes(trigger, 1, 2)
        self.generate(10)
        assert_equal(self.coinbase_payments(260), [])

        self.log.info("Check that a superblock isn't paid while the spork is off")
        trigger = self.submit_trigger(masternodes[3], 270, payments[2:])
        self.wait_for_object(trigger)
        for mn in masternodes:
            mn.gobject("vote-conf", trigger, "funding", "yes")
        self.wait_for_votes(trigger, self.mn_count, 0)
        self.bump_mocktime(1)
        node.spork("SPORK_9_SUPERBLOCKS_ENABLED", 4070908800)
        self.wait_for_sporks_same()
        self.generate(10)
        assert_equal(self.coinbase_payments(270), [])


if __name__ == '__main__':
    GoByteGovernanceTest().main()
