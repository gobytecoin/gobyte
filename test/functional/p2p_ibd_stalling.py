#!/usr/bin/env python3
# Copyright (c) 2022 The Bitcoin Core developers
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test stalling logic during IBD.

The stalling timeout is always 2 seconds here. bitcoin#25880 made it adaptive, that part of the test needs it.
"""

import time

from test_framework.blocktools import create_block, create_coinbase
from test_framework.messages import CBlockHeader, MSG_BLOCK, msg_block, msg_headers
from test_framework.mininode import P2PDataStore, mininode_lock, network_thread_start
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, wait_until

NUM_BLOCKS = 1025  # One more than BLOCK_DOWNLOAD_WINDOW
NUM_PEERS = 4
MESSAGE_HEADER_SIZE = 24


class P2PStaller(P2PDataStore):
    def __init__(self, stall_block, block_store):
        super().__init__()
        self.stall_block = stall_block
        self.block_store = block_store

    def on_getdata(self, message):
        for inv in message.inv:
            self.getdata_requests.append(inv.hash)
            if inv.type == MSG_BLOCK and inv.hash != self.stall_block:
                self.send_message(msg_block(self.block_store[inv.hash]))

    def on_getheaders(self, message):
        pass


class P2PIBDStallingTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1
        # The blocks have simple coinbase transactions
        self.extra_args = [["-dip3params=2000:2000"]]

    def run_test(self):
        node = self.nodes[0]

        self.log.info("Prepare blocks without sending them to the node")
        tip = int(node.getbestblockhash(), 16)
        block_time = node.getblock(node.getbestblockhash())['time'] + 1
        # Let the last block be a day old, so that the node stays in IBD
        node.setmocktime(block_time + NUM_BLOCKS + 24 * 60 * 60)
        blocks = []
        for height in range(1, NUM_BLOCKS + 1):
            block = create_block(tip, create_coinbase(height), block_time)
            block.solve()
            blocks.append(block)
            tip = block.sha256
            block_time += 1
        block_dict = {block.sha256: block for block in blocks}
        stall_block = blocks[0].sha256

        self.log.info("Check that a staller does not get disconnected if the 1024 block lookahead buffer is filled")
        peers = [node.add_p2p_connection(P2PStaller(stall_block, block_dict)) for _ in range(NUM_PEERS)]
        network_thread_start()
        for peer in peers:
            peer.wait_for_verack()
        for peer in peers:
            peer.send_message(msg_headers([CBlockHeader(b) for b in blocks[:NUM_BLOCKS - 1]]))

        # Wait until all blocks except the stalled one are received. There is no RPC for the number of blocks
        # that are downloaded but not connected, so count the bytes.
        expected_bytes = sum(MESSAGE_HEADER_SIZE + len(b.serialize()) for b in blocks[1:NUM_BLOCKS - 1])
        wait_until(lambda: self.total_bytes_recv_for_blocks() == expected_bytes, timeout=120)
        assert_equal(node.getblockcount(), 0)

        self.all_sync_with_ping(peers)
        # If there was a peer marked for stalling, it would get disconnected
        time.sleep(3)
        self.all_sync_with_ping(peers)
        assert_equal(len(node.getpeerinfo()), NUM_PEERS)

        self.log.info("Check that increasing the window beyond 1024 blocks triggers stalling logic")
        with node.assert_debug_log(['Stall started']):
            for peer in peers:
                peer.send_message(msg_headers([CBlockHeader(b) for b in blocks]))

        self.log.info("Check that the stalling peers are disconnected one after the other")
        for remaining in range(NUM_PEERS - 1, 0, -1):
            wait_until(lambda: len(node.getpeerinfo()) == remaining, timeout=30)
            # The block is requested from another peer, which is the next one to stall
            wait_until(lambda: self.is_block_requested(peers, stall_block), timeout=30)

        self.log.info("Provide the withheld block and check that all outstanding blocks get connected")
        for peer in peers:
            if peer.is_connected:
                peer.send_message(msg_block(block_dict[stall_block]))
        wait_until(lambda: node.getblockcount() == NUM_BLOCKS, timeout=120)
        assert_equal(len(node.getpeerinfo()), 1)

    def total_bytes_recv_for_blocks(self):
        return sum(info["bytesrecv_per_msg"].get("block", 0) for info in self.nodes[0].getpeerinfo())

    def all_sync_with_ping(self, peers):
        for peer in peers:
            peer.sync_with_ping()

    def is_block_requested(self, peers, block_hash):
        with mininode_lock:
            return any(peer.is_connected and block_hash in peer.getdata_requests for peer in peers)


if __name__ == '__main__':
    P2PIBDStallingTest().main()
