#!/usr/bin/env python3
# Copyright (c) 2015-2021 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

import time

from test_framework.test_framework import GoByteTestFramework
from test_framework.util import *

'''
feature_llmq_simplepose.py

Checks simple PoSe system based on LLMQ commitments

'''

class LLMQSimplePoSeTest(GoByteTestFramework):
    def set_test_params(self):
        self.set_gobyte_test_params(6, 5, fast_dip3_enforcement=True)
        self.set_gobyte_llmq_test_params(5, 3)

    def run_test(self):

        self.nodes[0].spork("SPORK_17_QUORUM_DKG_ENABLED", 0)
        self.wait_for_sporks_same()

        # check if mining quorums with all nodes being online succeeds without punishment/banning
        self.test_no_banning()

        # Now lets isolate MNs one by one and verify that punishment/banning happens
        self.test_banning(self.isolate_mn, 1)

        self.repair_masternodes(False)

        self.nodes[0].spork("SPORK_21_QUORUM_ALL_CONNECTED", 0)
        self.nodes[0].spork("SPORK_23_QUORUM_POSE", 0)
        self.wait_for_sporks_same()

        self.reset_probe_timeouts()

        # Make sure no banning happens with spork21 enabled
        self.test_no_banning()

        # Lets restart masternodes with closed ports and verify that they get banned even though they are connected to other MNs (via outbound connections)
        self.test_banning(self.close_mn_port, 3)

        self.repair_masternodes(True)
        self.reset_probe_timeouts()

        self.test_banning(self.force_old_mn_proto, 3)

        # With PoSe off there should be no punishing for non-reachable and outdated nodes
        self.nodes[0].spork("SPORK_23_QUORUM_POSE", 4070908800)
        self.wait_for_sporks_same()

        self.repair_masternodes(True)
        self.force_old_mn_proto(self.mninfo[0])
        self.test_no_banning(3, self.mninfo[1:])

        self.repair_masternodes(True)
        self.close_mn_port(self.mninfo[0])
        self.test_no_banning(3, self.mninfo[1:])

    def isolate_mn(self, mn):
        mn.node.setnetworkactive(False)
        wait_until(lambda: mn.node.getconnectioncount() == 0)
        return True, True

    def close_mn_port(self, mn):
        self.stop_node(mn.node.index)
        self.start_masternode(mn, ["-listen=0", "-nobind"])
        connect_nodes(mn.node, 0)
        # Make sure the to-be-banned node is still connected well via outbound connections
        for mn2 in self.mninfo:
            if mn2 is not mn:
                connect_nodes(mn.node, mn2.node.index)
        self.reset_probe_timeouts()
        return False, False

    def force_old_mn_proto(self, mn):
        self.stop_node(mn.node.index)
        self.start_masternode(mn, ["-pushversion=70216"])
        connect_nodes(mn.node, 0)
        self.reset_probe_timeouts()
        return False, True

    def test_no_banning(self, expected_connections=None, mninfos_valid=None):
        for i in range(3):
            self.mine_quorum(expected_connections=expected_connections, mninfos_valid=mninfos_valid)
        for mn in self.mninfo:
            assert(not self.check_punished(mn) and not self.check_banned(mn))

    def test_banning(self, invalidate_proc, expected_connections):
        mninfos_online = self.mninfo.copy()
        mninfos_valid = self.mninfo.copy()
        expected_contributors = len(mninfos_online)
        for i in range(2):
            mn = mninfos_valid.pop()
            went_offline, instant_ban = invalidate_proc(mn)
            if went_offline:
                mninfos_online.remove(mn)
                expected_contributors -= 1

            def mine_quorum(expected_complaints):
                self.mine_quorum(expected_connections=expected_connections, expected_members=expected_contributors, expected_contributions=expected_contributors, expected_complaints=expected_complaints, expected_commitments=expected_contributors, mninfos_online=mninfos_online, mninfos_valid=mninfos_valid)

            # NOTE: Max PoSe penalty is 100 here (see CDeterministicMNList::CalcMaxPoSePenalty()) and every failed DKG
            # adds 66, so it takes two of them. One is enough if llmq_test_v17 quorums are mined as well.
            if instant_ban:
                for j in range(2):
                    self.reset_probe_timeouts()
                    mine_quorum(expected_contributors - 1)
                    if self.check_banned(mn):
                        break
            else:
                # The last successful connection is more than 60 minutes ago, but there were only a few attempts since
                # then. That's not enough to punish the MN. Move in two steps, node0 restarts its sync after 60 minutes.
                for j in range(2):
                    self.bump_mocktime(31 * 60)
                    time.sleep(2)
                mine_quorum(lambda: self.wait_for_probes(mn, mninfos_valid))
                assert(not self.check_punished(mn) and not self.check_banned(mn))

                # It's ok to miss probes/quorum connections up to 5 times. There is at least one attempt per round, so
                # every member complains from the 6th round on and the 7th round bans the MN for sure.
                for j in range(7):
                    self.reset_probe_timeouts()
                    complaints = []
                    def expected_complaints():
                        self.wait_for_probes(mn, mninfos_valid)
                        complaints.append(self.count_failed_too_often(mn, mninfos_valid))
                        return complaints[0]
                    mine_quorum(expected_complaints)
                    if complaints[0] == 0:
                        assert(not self.check_punished(mn) and not self.check_banned(mn))
                    if self.check_banned(mn):
                        break

            assert(self.check_banned(mn))

            if not went_offline:
                # we do not include PoSe banned mns in quorums, so the next one should have 1 contributor less
                expected_contributors -= 1

    def wait_for_probes(self, mn, mninfos_valid):
        # reset_probe_timeouts() moved mocktime 10 minutes ahead of any previous attempt, so a younger one is from this
        # round. A probe that comes after the next phase has started doesn't count for this DKG anymore.
        wait_until(lambda: all(mn2.node.protx('info', mn.proTxHash)['metaInfo']['lastOutboundAttemptElapsed'] <= 10 * 60 for mn2 in mninfos_valid), timeout=30)
        return 0

    def count_failed_too_often(self, mn, mninfos_valid):
        # see MASTERNODE_MAX_FAILED_OUTBOUND_ATTEMPTS
        return sum(mn2.node.protx('info', mn.proTxHash)['metaInfo']['outboundAttemptCount'] > 5 for mn2 in mninfos_valid)

    def repair_masternodes(self, restart):
        # Repair all nodes
        for mn in self.mninfo:
            if self.check_banned(mn) or self.check_punished(mn):
                addr = self.nodes[0].getnewaddress()
                self.nodes[0].sendtoaddress(addr, 0.1)
                self.nodes[0].protx('update_service', mn.proTxHash, '127.0.0.1:%d' % p2p_port(mn.node.index), mn.keyOperator, "", addr)
                # Make sure this tx "safe" to mine even when InstantSend and ChainLocks are no longer functional
                self.bump_mocktime(60 * 10 + 1)
                self.nodes[0].generate(1)
                assert(not self.check_banned(mn))

                if restart:
                    self.stop_node(mn.node.index)
                    self.start_masternode(mn)
                else:
                    mn.node.setnetworkactive(True)
            connect_nodes(mn.node, 0)
        self.sync_all()

        # Isolate and re-connect all MNs (otherwise there might be open connections with no MNAUTH for MNs which were banned before)
        for mn in self.mninfo:
            mn.node.setnetworkactive(False)
            wait_until(lambda: mn.node.getconnectioncount() == 0)
            # node0 has to notice the drop as well, or it rejects the fresh MNAUTH as a duplicate of the stale peer
            wait_until(lambda: all(p.get("verified_proregtx_hash") != mn.proTxHash for p in self.nodes[0].getpeerinfo()))
            mn.node.setnetworkactive(True)
            force_finish_mnsync(mn.node)
            connect_nodes(mn.node, 0)

    def reset_probe_timeouts(self):
        # Make sure all masternodes will reconnect/re-probe
        self.bump_mocktime(10 * 60 + 1)
        # Sleep a couple of seconds to let mn sync tick to happen
        time.sleep(2)

    def check_punished(self, mn):
        info = self.nodes[0].protx('info', mn.proTxHash)
        if info['state']['PoSePenalty'] > 0:
            return True
        return False

    def check_banned(self, mn):
        info = self.nodes[0].protx('info', mn.proTxHash)
        if info['state']['PoSeBanHeight'] != -1:
            return True
        return False

if __name__ == '__main__':
    LLMQSimplePoSeTest().main()
