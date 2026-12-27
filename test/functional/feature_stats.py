#!/usr/bin/env python3
# Copyright (c) 2025 The Dash Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test stats reporting."""

import queue
import socket
import threading
import time

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal


class StatsServer:
    def __init__(self):
        self.running = True
        self.queue = queue.Queue()
        self.s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.s.bind(('127.0.0.1', 0))
        self.s.settimeout(0.1)
        self.port = self.s.getsockname()[1]
        self.thread = threading.Thread(target=self.run)
        self.thread.daemon = True
        self.thread.start()

    def run(self):
        while self.running:
            try:
                data, _ = self.s.recvfrom(4096)
            except socket.timeout:
                continue
            self.queue.put(data.decode('utf-8'))

    def stop(self):
        self.running = False
        self.thread.join(timeout=5)
        self.s.close()

    def clear(self):
        while not self.queue.empty():
            self.queue.get()

    def wait_for_msg(self, expected_msg, timeout=30):
        """Wait for a message that starts with the given text"""
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                if self.queue.get(timeout=1).startswith(expected_msg):
                    return
            except queue.Empty:
                continue
        raise AssertionError("Did not receive a message starting with '{}' within {} seconds".format(expected_msg, timeout))


class StatsTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1

    def run_test(self):
        node = self.nodes[0]
        server = StatsServer()
        server_args = ['-statshost=127.0.0.1', '-statsport={}'.format(server.port)]

        self.log.info("Check that nothing is sent by default")
        self.restart_node(0, server_args)
        node.generate(1)
        time.sleep(2)
        assert server.queue.empty()

        self.log.info("Check that server can receive stats client messages")
        self.restart_node(0, server_args + ['-statsenabled'])
        server.clear()
        node.generate(1)
        height = node.getblockcount()
        assert_equal(height, 202)
        server.wait_for_msg("CheckBlock_us:")
        # This is sent while the block is being connected, so it is the height of the block before
        server.wait_for_msg("blocks.tip.Height:{}|g".format(height - 1))

        self.log.info("Check the namespace, the host name and the periodic stats")
        self.restart_node(0, server_args + ['-statsenabled', '-statsns=gobyte.', '-statshostname=node:0', '-statsperiod=5'])
        # Characters with a special meaning in the protocol are replaced
        server.wait_for_msg("gobyte.utxoset.blockHeight.node_0:{}|g".format(height))
        server.wait_for_msg("gobyte.transactions.mempool.totalTransactions.node_0:0|g")

        self.log.info("Check that the node still works without a server")
        server.stop()
        node.generate(1)
        assert_equal(node.getblockcount(), height + 1)


if __name__ == '__main__':
    StatsTest().main()
