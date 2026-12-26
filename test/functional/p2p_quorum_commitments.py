#!/usr/bin/env python3
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

from test_framework.mininode import mininode_lock, network_thread_start, P2PInterface
from test_framework.test_framework import GoByteTestFramework
from test_framework.util import assert_equal, hex_str_to_bytes

'''
p2p_quorum_commitments.py

Checks that final commitments of old quorums, or that are mined already, are neither accepted nor relayed again
'''

MSG_QUORUM_FINAL_COMMITMENT = 21


class msg_qfcommit:
    command = b"qfcommit"

    def __init__(self, commitment):
        self.commitment = commitment

    def serialize(self):
        return self.commitment


class InvRecorder(P2PInterface):
    def __init__(self):
        super().__init__()
        self.commitment_invs = 0

    def on_inv(self, message):
        self.commitment_invs += len([i for i in message.inv if i.type == MSG_QUORUM_FINAL_COMMITMENT])


class QuorumCommitmentsTest(GoByteTestFramework):
    def set_test_params(self):
        self.set_gobyte_test_params(4, 3, fast_dip3_enforcement=True)

    def get_mined_commitment(self, quorum_hash):
        mined_block = self.nodes[0].quorum("info", self.llmq_type, quorum_hash)["minedBlock"]
        for tx in self.nodes[0].getblock(mined_block, 2)["tx"]:
            if tx["type"] == 6 and tx["qcTx"]["commitment"]["quorumHash"] == quorum_hash:
                # skip the version (2 bytes) and the height (4 bytes) of the transaction payload
                return hex_str_to_bytes(tx["extraPayload"])[6:]
        raise AssertionError("commitment of quorum %s not found" % quorum_hash)

    def check_ignored(self, commitment, reason):
        node = self.nodes[0]
        with node.assert_debug_log([reason]):
            self.sender.send_message(msg_qfcommit(commitment))
            self.sender.sync_with_ping()
        # Inventories are sent with a delay that follows the mocked time
        self.bump_mocktime(30)
        self.observer.sync_with_ping()
        self.observer.sync_with_ping()
        with mininode_lock:
            assert_equal(self.observer.commitment_invs, 0)
        assert_equal([p["banscore"] for p in node.getpeerinfo() if p["banscore"] != 0], [])

    def run_test(self):
        node = self.nodes[0]
        node.spork("SPORK_17_QUORUM_DKG_ENABLED", 0)
        self.wait_for_sporks_same()
        commitment = self.get_mined_commitment(self.mine_quorum())

        self.sender = node.add_p2p_connection(P2PInterface())
        self.observer = node.add_p2p_connection(InvRecorder())
        network_thread_start()
        self.sender.wait_for_verack()
        self.observer.wait_for_verack()

        self.log.info("A commitment that is already mined is ignored")
        self.check_ignored(commitment, "is already mined")

        self.log.info("A commitment of an old quorum is ignored")
        node.spork("SPORK_17_QUORUM_DKG_ENABLED", 4070908800)
        self.wait_for_sporks_same()
        self.bump_mocktime(1)
        node.generate(24)
        self.sync_blocks()
        self.check_ignored(commitment, "is too old")


if __name__ == '__main__':
    QuorumCommitmentsTest().main()
