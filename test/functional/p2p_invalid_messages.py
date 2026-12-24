#!/usr/bin/env python3
# Copyright (c) 2015-2018 The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test node responses to invalid network messages."""
import struct

from test_framework import messages
from test_framework.mininode import P2PDataStore, network_thread_join, network_thread_start
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal


class msg_unrecognized:
    """Nonsensical message. Modeled after similar types in test_framework.messages."""

    command = b'badmsg'

    def __init__(self, str_data):
        self.str_data = str_data.encode() if not isinstance(str_data, bytes) else str_data

    def serialize(self):
        return messages.ser_string(self.str_data)

    def __repr__(self):
        return "{}(data={})".format(self.command, self.str_data)


class msg_nametoolong(msg_unrecognized):

    command = b'thisnameiswayyyyyyyyytoolong'


class InvalidMessagesTest(BitcoinTestFramework):

    def set_test_params(self):
        self.num_nodes = 1
        self.setup_clean_chain = True

    def connect_p2ps(self, count=1):
        for _ in range(count):
            self.nodes[0].add_p2p_connection(P2PDataStore())
        network_thread_start()
        for p2p in self.nodes[0].p2ps:
            p2p.wait_for_verack()

    def disconnect_p2ps(self):
        self.nodes[0].disconnect_p2ps()
        network_thread_join()

    def run_test(self):
        """
        0. Send a bunch of large (3MB) messages of an unrecognized type. Check to see
           that it isn't an effective DoS against the node.

        1. Send an oversized (3MB+) message and check that we're disconnected.

        2. Send a few messages with an incorrect data size in the header, ensure the
           sender is disconnected.

        3. Send an unrecognized message with a command name longer than 12 characters.

        """
        node = self.nodes[0]
        self.connect_p2ps(2)
        conn2 = node.p2ps[1]

        msg_limit = 3 * 1024 * 1024  # 3MiB, per MAX_PROTOCOL_MESSAGE_LENGTH
        valid_data_limit = msg_limit - 5  # Account for the 4-byte length prefix

        #
        # 0.
        #
        # Send as large a message as is valid, ensure we aren't disconnected.
        #
        msg_at_size = msg_unrecognized("b" * valid_data_limit)
        assert_equal(len(msg_at_size.serialize()), msg_limit)

        self.log.info("Sending a bunch of large, junk messages. May take a bit...")
        for _ in range(20):
            node.p2p.send_message(msg_at_size)

        # Check that, even though the node is being hammered by nonsense from one
        # connection, it can still service other peers in a timely way.
        for _ in range(20):
            conn2.sync_with_ping(timeout=10)

        # Peer 1, despite serving up a bunch of nonsense, should still be connected.
        self.log.info("Waiting for node to drop junk messages.")
        node.p2p.sync_with_ping(timeout=60)
        assert node.p2p.is_connected

        #
        # 1.
        #
        # Send an oversized message, ensure we're disconnected.
        #
        msg_over_size = msg_unrecognized("b" * (valid_data_limit + 1))
        assert_equal(len(msg_over_size.serialize()), msg_limit + 1)

        with node.assert_debug_log(["Oversized message from peer=0, disconnecting"]):
            # An unknown message type (or *any* message type) over
            # MAX_PROTOCOL_MESSAGE_LENGTH should result in a disconnect.
            node.p2p.send_message(msg_over_size)
            node.p2p.wait_for_disconnect(timeout=10)

        self.disconnect_p2ps()

        #
        # 2.
        #
        # Send messages with an incorrect data size in the header.
        #
        msg = msg_unrecognized("b" * 100)

        for wrong_size in (2, 77, 78, 79):
            self.log.info("Sending a message with incorrect size of {}".format(wrong_size))
            self.connect_p2ps()

            # Unmodified message should submit okay.
            node.p2p.send_and_ping(msg)

            # A message that claims to be shorter than it is leaves bytes behind that the
            # node reads as the start of the next message, which has no valid magic then.
            node.p2p.send_raw_message(self._tweak_msg_data_size(msg, wrong_size))

            # The leftover may be shorter than a message header, so send something after it.
            try:
                node.p2p.send_message(messages.msg_ping(nonce=123123))
            except IOError:
                pass

            node.p2p.wait_for_disconnect(timeout=10)
            self.disconnect_p2ps()

        #
        # 3.
        #
        # Send a message with a too-long command name.
        #
        self.connect_p2ps()
        node.p2p.send_message(msg_nametoolong("foobar"))
        node.p2p.wait_for_disconnect(timeout=10)
        self.disconnect_p2ps()

        # Node is still up.
        self.connect_p2ps()
        node.p2p.sync_with_ping()

    def _tweak_msg_data_size(self, message, wrong_size):
        """
        Return a raw message based on another message but with an incorrect data size in
        the message header.
        """
        raw_msg = self.nodes[0].p2p.build_message(message)

        bad_size_bytes = struct.pack("<I", wrong_size)
        num_header_bytes_before_size = 4 + 12

        # Replace the correct data size in the message with an incorrect one.
        raw_msg_with_wrong_size = (
            raw_msg[:num_header_bytes_before_size] +
            bad_size_bytes +
            raw_msg[(num_header_bytes_before_size + len(bad_size_bytes)):]
        )
        assert len(raw_msg) == len(raw_msg_with_wrong_size)

        return raw_msg_with_wrong_size


if __name__ == '__main__':
    InvalidMessagesTest().main()
