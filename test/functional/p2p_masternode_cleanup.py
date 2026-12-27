#!/usr/bin/env python3
# Copyright (c) 2026 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

'''
p2p_masternode_cleanup.py

Checks which connections a masternode closes in CMasternodeUtils::ProcessMasternodeConnections
'''

import time

from test_framework.messages import msg_version, ser_uint256
from test_framework.mininode import P2PInterface, network_thread_start
from test_framework.test_framework import GoByteTestFramework
from test_framework.util import assert_equal


class msg_version_masternode(msg_version):
    def serialize(self):
        # An empty MNAUTH challenge, and the flag that says that this is a masternode connection
        return super().serialize() + ser_uint256(0) + b"\x01"


class MixingClient(P2PInterface):
    '''A wallet that mixes: it opens a masternode connection, but it can't send an MNAUTH.'''
    def peer_connect(self, *args, **kwargs):
        super().peer_connect(*args, send_version=False, **kwargs)
        vt = msg_version_masternode()
        vt.strSubVer = self.strSubVer
        self.sendbuf = self.build_message(vt)


class MasternodeCleanupTest(GoByteTestFramework):
    def set_test_params(self):
        self.set_gobyte_test_params(2, 1, fast_dip3_enforcement=True)

    def run_test(self):
        node = self.mninfo[0].node

        # Nothing is closed while there are less than 8 other connections
        for _ in range(8):
            node.add_p2p_connection(P2PInterface())
        client = node.add_p2p_connection(MixingClient())
        with node.assert_debug_log(['is an inbound masternode connection']):
            network_thread_start()
            for p2p in node.p2ps:
                p2p.wait_for_verack()
        peers = len(node.getpeerinfo())

        self.log.info("Mixing clients must not be disconnected")
        # The scheduler closes connections once per minute, and it doesn't use mocktime
        time.sleep(70)
        assert client.is_connected
        assert_equal(len(node.getpeerinfo()), peers)


if __name__ == '__main__':
    MasternodeCleanupTest().main()
