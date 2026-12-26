#!/usr/bin/env python3
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test that TCP urgent data doesn't bypass the limit of the receive buffer (CVE-2026-117350).

A peer that doesn't read its answers is paused: the node stops to process its messages, and stops to receive once the
receive buffer is full. With select(), urgent data made the node receive more anyway.
"""

import socket
import time

from test_framework.messages import msg_getheaders, msg_ping, msg_verack, msg_version
from test_framework.mininode import P2PInterface
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import p2p_port, wait_until


class UrgentDataTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1
        self.extra_args = [["-socketevents=select", "-maxreceivebuffer=1", "-maxsendbuffer=1"]]

    def bytes_received(self):
        peers = self.nodes[0].getpeerinfo()
        assert len(peers) == 1, "the peer is not connected anymore"
        return peers[0]["bytesrecv"]

    def run_test(self):
        node = self.nodes[0]
        node.generate(1)  # leave the initial block download, so that getheaders is answered

        builder = P2PInterface()
        builder.network = "regtest"
        build = builder.build_message

        sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
        sock.settimeout(10)
        sock.connect(("127.0.0.1", p2p_port(0)))
        sock.sendall(build(msg_version()) + build(msg_verack()))
        wait_until(lambda: len(node.getpeerinfo()) == 1 and node.getpeerinfo()[0]["version"] != 0, timeout=30)

        self.log.info("Ask for headers and don't read the answers, until the node stops to receive")
        getheaders = msg_getheaders()
        getheaders.locator.vHave = [int(node.getblockhash(0), 16)]
        request = build(getheaders) * 10
        received = self.bytes_received()
        unchanged = 0
        for _ in range(1000):
            sock.sendall(request)
            time.sleep(0.05)
            now = self.bytes_received()
            unchanged = unchanged + 1 if now == received else 0
            received = now
            if unchanged == 40:
                break
        assert unchanged == 40, "the node still receives"

        self.log.info("Urgent data doesn't make the node receive more")
        for _ in range(10):
            sock.send(build(msg_ping()) + b"\x00", socket.MSG_OOB)
            time.sleep(0.2)
        assert self.bytes_received() == received, "urgent data was received from a paused peer"

        self.log.info("The peer can continue once it reads the answers")
        deadline = time.time() + 60
        while self.bytes_received() == received:
            assert time.time() < deadline, "the node doesn't receive anymore"
            for _ in range(20):
                sock.recv(1 << 16)
        sock.close()


if __name__ == '__main__':
    UrgentDataTest().main()
