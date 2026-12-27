#!/usr/bin/env python3
# Copyright (c) 2026 The Dash Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the GoByte RPCs that use the wallet (wallet_dash_rpcs.py in Dash).

- gobject prepare (collateral paid by the wallet), list-prepared and submit
- gobject vote-many and vote-alias (signed with voting keys of the wallet)
- protx register_fund (collateral paid by the wallet)
- protx register (collateral owned by the wallet, which signs the payload)
- protx register_prepare + signmessage + register_submit (collateral of another wallet)
- protx update_service and protx update_registrar
"""

import json

from test_framework.messages import uint256_to_string
from test_framework.test_framework import GoByteTestFramework, MASTERNODE_COLLATERAL, MasternodeInfo
from test_framework.util import assert_equal, assert_raises_rpc_error, find_output, p2p_port, wait_until


class WalletGoByteRPCsTest(GoByteTestFramework):
    def set_test_params(self):
        self.set_gobyte_test_params(3, 2, fast_dip3_enforcement=True)

    def new_masternode(self):
        """Create the keys and addresses of a masternode that is never started"""
        node = self.nodes[0]
        bls = node.bls('generate')
        mn = MasternodeInfo(None, node.getnewaddress(), node.getnewaddress(), bls['public'], bls['secret'], node.getnewaddress(), None, None)
        mn.fundsAddr = node.getnewaddress()
        mn.rewardsAddr = node.getnewaddress()
        self.next_port += 1
        mn.service = '127.0.0.1:{}'.format(self.next_port)
        return mn

    def fund(self, *payments):
        node = self.nodes[0]
        txids = [node.sendtoaddress(address, amount) for address, amount in payments]
        self.bump_mocktime(1)
        node.generate(1)
        return txids

    def create_collateral(self, mn):
        mn.collateral_txid = self.fund((mn.collateral_address, MASTERNODE_COLLATERAL), (mn.fundsAddr, 0.001))[0]
        mn.collateral_vout = find_output(self.nodes[0], mn.collateral_txid, MASTERNODE_COLLATERAL)

    def confirm_tx(self, txid):
        node = self.nodes[0]
        assert txid in node.getrawmempool()
        self.bump_mocktime(1)
        assert txid in node.getblock(node.generate(1)[0])["tx"]

    def check_registered(self, mn):
        node = self.nodes[0]
        assert mn.proTxHash in node.protx("list", "registered")
        info = node.protx("info", mn.proTxHash)
        assert_equal(info["collateralHash"], mn.collateral_txid)
        assert_equal(info["collateralIndex"], mn.collateral_vout)
        assert_equal(info["state"]["service"], mn.service)
        assert_equal(info["state"]["ownerAddress"], mn.ownerAddr)
        assert_equal(info["state"]["votingAddress"], mn.votingAddr)
        assert_equal(info["state"]["payoutAddress"], mn.rewardsAddr)
        assert_equal(info["state"]["pubKeyOperator"], mn.pubKeyOperator)
        assert "{}-{}".format(mn.collateral_txid, mn.collateral_vout) in node.masternode("list")

    def run_test(self):
        self.next_port = p2p_port(len(self.nodes))
        # There are no quorums in this test, so transactions can never be InstantSend-locked
        # and would not be mined until they are 10 minutes old
        self.nodes[0].spork("SPORK_2_INSTANTSEND_ENABLED", 4070908800)
        self.wait_for_sporks_same()

        self.test_gobject_wallet_paths()
        funded_mn = self.test_protx_register_fund()
        self.test_protx_register_own_collateral()
        self.test_protx_register_external()
        self.test_protx_update_service(funded_mn)
        self.test_protx_update_registrar(funded_mn)

    def test_gobject_wallet_paths(self):
        node = self.nodes[0]
        self.log.info("Test gobject prepare (wallet collateral funding)")
        assert_equal(len(node.gobject("list-prepared")), 0)
        proposal_time = self.mocktime
        proposal = {
            "type": 1,
            "name": "wallet_test_proposal",
            "start_epoch": proposal_time,
            "end_epoch": proposal_time + 24 * 60 * 60,
            "payment_amount": 1,
            "payment_address": node.getnewaddress(),
            "url": "https://gobyte.network"
        }
        proposal_hex = json.dumps(proposal).encode().hex()
        collateral_hash = node.gobject("prepare", uint256_to_string(0), 1, proposal_time, proposal_hex)
        self.confirm_tx(collateral_hash)
        # Governance collateral needs GOVERNANCE_FEE_CONFIRMATIONS (6) confirmations
        self.bump_mocktime(5)
        node.generate(5)
        self.sync_blocks()

        self.log.info("Test gobject list-prepared and submit")
        assert_equal(len(node.gobject("list-prepared")), 1)
        assert_equal(len(node.gobject("list")), 0)
        proposal_hash = node.gobject("submit", "0", 1, proposal_time, proposal_hex, collateral_hash)
        assert_equal(len(node.gobject("list")), 1)
        mn_node = self.mninfo[0].node
        wait_until(lambda: len(mn_node.gobject("list")) == 1, timeout=30)

        self.log.info("Test gobject vote-alias and vote-many (wallet vote signing)")
        proTxHash = self.mninfo[0].proTxHash
        alias_result = node.gobject("vote-alias", proposal_hash, "funding", "no", proTxHash)
        assert_equal(alias_result["detail"][proTxHash]["result"], "success")
        # vote-many signs for every masternode whose voting key is in the wallet, but the
        # repeated vote for mninfo[0] is rejected by the GOVERNANCE_UPDATE_MIN rate limit,
        # so only the votes for the remaining masternodes are actually recorded
        many_result = node.gobject("vote-many", proposal_hash, "funding", "yes")
        assert_equal(many_result["detail"][proTxHash]["result"], "failed")
        for mn in self.mninfo[1:]:
            assert_equal(many_result["detail"][mn.proTxHash]["result"], "success")

        self.log.info("Make sure wallet-signed votes are accepted by other nodes")
        for n in (node, mn_node):
            wait_until(lambda: n.gobject("get", proposal_hash)["FundingResult"]["YesCount"] == self.mn_count - 1, timeout=30)
            wait_until(lambda: n.gobject("get", proposal_hash)["FundingResult"]["NoCount"] == 1, timeout=30)
            assert_equal(n.gobject("count")["votes"], self.mn_count)

    def test_protx_register_fund(self):
        node = self.nodes[0]
        self.log.info("Test protx register_fund (wallet-funded collateral)")
        mn = self.new_masternode()
        self.fund((mn.fundsAddr, MASTERNODE_COLLATERAL + 0.001))
        mn.proTxHash = node.protx("register_fund", mn.collateral_address, mn.service, mn.ownerAddr, mn.pubKeyOperator,
                                  mn.votingAddr, 0, mn.rewardsAddr, mn.fundsAddr)
        self.confirm_tx(mn.proTxHash)
        mn.collateral_txid = mn.proTxHash
        mn.collateral_vout = find_output(node, mn.collateral_txid, MASTERNODE_COLLATERAL)
        self.check_registered(mn)
        assert_equal(node.protx("info", mn.proTxHash)["collateralAddress"], mn.collateral_address)
        return mn

    def test_protx_register_own_collateral(self):
        node = self.nodes[0]
        self.log.info("Test protx register (collateral owned by the wallet, wallet-signed payload)")
        mn = self.new_masternode()
        self.create_collateral(mn)
        # Unlike register_prepare, this proves ownership of the collateral by signing the payload with the wallet itself
        raw_tx = node.protx("register", mn.collateral_txid, mn.collateral_vout, mn.service, mn.ownerAddr, mn.pubKeyOperator,
                            mn.votingAddr, 0, mn.rewardsAddr, mn.fundsAddr, False)
        mn.proTxHash = node.sendrawtransaction(raw_tx)
        self.confirm_tx(mn.proTxHash)
        self.check_registered(mn)

    def test_protx_register_external(self):
        node = self.nodes[0]
        self.log.info("Test protx register_prepare + signmessage + register_submit (external collateral)")
        node.createwallet("collateral")
        collateral_wallet = node.get_wallet_rpc("collateral")
        wallet = node.get_wallet_rpc("")
        mn = self.new_masternode_in(wallet, collateral_wallet)

        prepared = wallet.protx("register_prepare", mn.collateral_txid, mn.collateral_vout, mn.service, mn.ownerAddr,
                                mn.pubKeyOperator, mn.votingAddr, 0, mn.rewardsAddr, mn.fundsAddr)
        assert_equal(prepared["collateralAddress"], mn.collateral_address)
        signature = collateral_wallet.signmessage(prepared["collateralAddress"], prepared["signMessage"])

        assert_raises_rpc_error(-1, "bad-protx-sig", wallet.protx, "register_submit", prepared["tx"], "AA==")
        # The signature of any other key isn't enough
        wrong_signature = wallet.signmessage(mn.fundsAddr, prepared["signMessage"])
        assert_raises_rpc_error(-1, "bad-protx-sig", wallet.protx, "register_submit", prepared["tx"], wrong_signature)
        # register_submit can't sign the inputs while more than one wallet is loaded
        node.unloadwallet("collateral")
        mn.proTxHash = wallet.protx("register_submit", prepared["tx"], signature)
        self.confirm_tx(mn.proTxHash)
        self.check_registered(mn)

    def new_masternode_in(self, wallet, collateral_wallet):
        """Create a masternode whose collateral belongs to another wallet"""
        node = self.nodes[0]
        bls = node.bls('generate')
        mn = MasternodeInfo(None, wallet.getnewaddress(), wallet.getnewaddress(), bls['public'], bls['secret'],
                            collateral_wallet.getnewaddress(), None, None)
        mn.fundsAddr = wallet.getnewaddress()
        mn.rewardsAddr = wallet.getnewaddress()
        self.next_port += 1
        mn.service = '127.0.0.1:{}'.format(self.next_port)
        mn.collateral_txid = wallet.sendtoaddress(mn.collateral_address, MASTERNODE_COLLATERAL)
        wallet.sendtoaddress(mn.fundsAddr, 0.001)
        self.bump_mocktime(1)
        node.generatetoaddress(1, mn.rewardsAddr)
        mn.collateral_vout = find_output(node, mn.collateral_txid, MASTERNODE_COLLATERAL)
        return mn

    def test_protx_update_service(self, mn):
        node = self.nodes[0]
        self.log.info("Test protx update_service")
        self.fund((mn.fundsAddr, 0.001))
        self.next_port += 1
        mn.service = '127.0.0.1:{}'.format(self.next_port)
        self.confirm_tx(node.protx("update_service", mn.proTxHash, mn.service, mn.keyOperator, "", mn.fundsAddr))
        self.check_registered(mn)

    def test_protx_update_registrar(self, mn):
        node = self.nodes[0]
        self.log.info("Test protx update_registrar (owner key wallet signing)")
        self.fund((mn.fundsAddr, 0.001))
        mn.votingAddr = node.getnewaddress()
        # An empty argument keeps the old value
        self.confirm_tx(node.protx("update_registrar", mn.proTxHash, "", mn.votingAddr, "", mn.fundsAddr))
        self.check_registered(mn)


if __name__ == '__main__':
    WalletGoByteRPCsTest().main()
