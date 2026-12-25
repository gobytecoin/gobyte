#!/usr/bin/env python3
# Copyright (c) 2020-2022 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test how the node handles pong messages.

The node measures ping times with the system clock, so the test sends pings with the ping RPC instead of
moving the mock time."""

from test_framework.messages import msg_pong
from test_framework.mininode import P2PInterface, mininode_lock, network_thread_start
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import wait_until


class msg_pong_corrupt(msg_pong):
    def serialize(self):
        return b""


class NodeNoPong(P2PInterface):
    def on_ping(self, message):
        pass


class PingPongTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1

    def wait_for_ping(self):
        """Return the nonce of the next ping"""
        wait_until(lambda: 'ping' in self.peer.last_message, timeout=30, lock=mininode_lock)
        with mininode_lock:
            return self.peer.last_message.pop('ping').nonce

    def ping(self):
        self.nodes[0].ping()
        nonce = self.wait_for_ping()
        assert nonce != 0
        return nonce

    def check_ping_outstanding(self, outstanding):
        assert ('pingwait' in self.nodes[0].getpeerinfo()[0]) == outstanding

    def check_pong_problem(self, problem, message, outstanding):
        with self.nodes[0].assert_debug_log(['pong peer=0: {}'.format(problem)]):
            self.peer.send_and_ping(message)
        self.check_ping_outstanding(outstanding)

    def run_test(self):
        self.log.info("The node sends a ping after the connection is made")
        self.peer = self.nodes[0].add_p2p_connection(NodeNoPong())
        network_thread_start()
        self.peer.wait_for_verack()
        self.wait_for_ping()
        self.check_ping_outstanding(True)

        self.log.info("A pong without a nonce cancels the ping")
        self.check_pong_problem('Short payload', msg_pong_corrupt(), outstanding=False)

        self.log.info("A pong without a ping is ignored")
        self.check_pong_problem('Unsolicited pong without ping, 0 expected, 0 received, 8 bytes', msg_pong(), outstanding=False)
        assert 'pingtime' not in self.nodes[0].getpeerinfo()[0]

        self.log.info("A pong with a wrong nonce doesn't cancel the ping")
        nonce = self.ping()
        self.check_pong_problem('Nonce mismatch', msg_pong(nonce - 1 or 2), outstanding=True)

        self.log.info("A pong with nonce zero cancels the ping")
        self.check_pong_problem('Nonce zero', msg_pong(0), outstanding=False)
        assert 'pingtime' not in self.nodes[0].getpeerinfo()[0]

        self.log.info("The right pong sets the ping time")
        self.peer.send_and_ping(msg_pong(self.ping()))
        self.check_ping_outstanding(False)
        info = self.nodes[0].getpeerinfo()[0]
        assert info['pingtime'] > 0
        assert 0 < info['minping'] <= info['pingtime']


if __name__ == '__main__':
    PingPongTest().main()
