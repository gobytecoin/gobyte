#!/usr/bin/env python3
# Copyright (c) 2018-2020 The Dash Core developers
# Copyright (c) 2017-2021 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
import time

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import connect_nodes, wait_until

'''
multikeysporks.py

Test logic for several signer keys usage for spork broadcast.

We set 5 possible keys for sporks signing and set minimum
required signers to 3. We check 1 and 2 signers can't set the spork
value, any 3 signers can change spork value and other 3 signers
can change it again.
'''


class MultiKeySporkTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 5
        self.setup_clean_chain = True
        self.is_network_split = False

    def setup_network(self):
        # secret(base58): cXfsWQHV7koi4ScASoNMRFA3pGqC4Yp39BsSezRGA34FbF3biABP
        # keyid(hex): 5dc48b4109607fd2e66c003f392e7349a9e6d140
        # address(base58): nDQMa7iiKMXnZoU3CXaXs7VXvugYCjFsPn

        # secret(base58): cWSoJQ9TQ8b2cuHAu9VEqHWT5SidzL1MX9xmif3B6PZQfmevRbCb
        # keyid(hex): 5402333299192d6fd9604bbcd8e9d79a44368772
        # address(base58): nCWkg8kPkKDz3bWrFyySNPNYN1eJjVshJp

        # secret(base58): cZAPASDfrVk2xMk1Vm2g5nyxKFZNrozF6ia27dDu1JNXktL9jVSX
        # keyid(hex): 6a1eae7d18153827953bf4cd46e2c431522c6bc0
        # address(base58): nEXffHrEqPb21AQMK8T2uW2cWBFG6GjfHB

        # secret(base58): ceSjCTTatoznRFiPzHRd4NLhqe7Jb333fm9oCYQ2X7JYDvcmWknx
        # keyid(hex): 1575895bd714e92202a02a657b1947d645988b9f
        # address(base58): n6p2GmroGpzzWKJZWW4JMA6kp7zWSVajki

        # secret(base58): cWaiBKc79taerRCoUPr8ccAWeE2njTvwA3w83ka2ZpQ1gw9V3uBf
        # keyid(hex): 93c28fe04730c44460140d9d617fce90033451dc
        # address(base58): nJKqgmUGTpx8TL1TkPtC1RJZ9tGJxfU73x

        self.add_nodes(5)

        self.start_node(0, ["-sporkkey=cXfsWQHV7koi4ScASoNMRFA3pGqC4Yp39BsSezRGA34FbF3biABP",
                            "-sporkaddr=nDQMa7iiKMXnZoU3CXaXs7VXvugYCjFsPn",
                            "-sporkaddr=nCWkg8kPkKDz3bWrFyySNPNYN1eJjVshJp",
                            "-sporkaddr=nEXffHrEqPb21AQMK8T2uW2cWBFG6GjfHB",
                            "-sporkaddr=n6p2GmroGpzzWKJZWW4JMA6kp7zWSVajki",
                            "-sporkaddr=nJKqgmUGTpx8TL1TkPtC1RJZ9tGJxfU73x",
                            "-minsporkkeys=3"])
        self.start_node(1, ["-sporkkey=cWSoJQ9TQ8b2cuHAu9VEqHWT5SidzL1MX9xmif3B6PZQfmevRbCb",
                            "-sporkaddr=nDQMa7iiKMXnZoU3CXaXs7VXvugYCjFsPn",
                            "-sporkaddr=nCWkg8kPkKDz3bWrFyySNPNYN1eJjVshJp",
                            "-sporkaddr=nEXffHrEqPb21AQMK8T2uW2cWBFG6GjfHB",
                            "-sporkaddr=n6p2GmroGpzzWKJZWW4JMA6kp7zWSVajki",
                            "-sporkaddr=nJKqgmUGTpx8TL1TkPtC1RJZ9tGJxfU73x",
                            "-minsporkkeys=3"])
        self.start_node(2, ["-sporkkey=cZAPASDfrVk2xMk1Vm2g5nyxKFZNrozF6ia27dDu1JNXktL9jVSX",
                            "-sporkaddr=nDQMa7iiKMXnZoU3CXaXs7VXvugYCjFsPn",
                            "-sporkaddr=nCWkg8kPkKDz3bWrFyySNPNYN1eJjVshJp",
                            "-sporkaddr=nEXffHrEqPb21AQMK8T2uW2cWBFG6GjfHB",
                            "-sporkaddr=n6p2GmroGpzzWKJZWW4JMA6kp7zWSVajki",
                            "-sporkaddr=nJKqgmUGTpx8TL1TkPtC1RJZ9tGJxfU73x",
                            "-minsporkkeys=3"])
        self.start_node(3, ["-sporkkey=ceSjCTTatoznRFiPzHRd4NLhqe7Jb333fm9oCYQ2X7JYDvcmWknx",
                            "-sporkaddr=nDQMa7iiKMXnZoU3CXaXs7VXvugYCjFsPn",
                            "-sporkaddr=nCWkg8kPkKDz3bWrFyySNPNYN1eJjVshJp",
                            "-sporkaddr=nEXffHrEqPb21AQMK8T2uW2cWBFG6GjfHB",
                            "-sporkaddr=n6p2GmroGpzzWKJZWW4JMA6kp7zWSVajki",
                            "-sporkaddr=nJKqgmUGTpx8TL1TkPtC1RJZ9tGJxfU73x",
                            "-minsporkkeys=3"])
        self.start_node(4, ["-sporkkey=cWaiBKc79taerRCoUPr8ccAWeE2njTvwA3w83ka2ZpQ1gw9V3uBf",
                            "-sporkaddr=nDQMa7iiKMXnZoU3CXaXs7VXvugYCjFsPn",
                            "-sporkaddr=nCWkg8kPkKDz3bWrFyySNPNYN1eJjVshJp",
                            "-sporkaddr=nEXffHrEqPb21AQMK8T2uW2cWBFG6GjfHB",
                            "-sporkaddr=n6p2GmroGpzzWKJZWW4JMA6kp7zWSVajki",
                            "-sporkaddr=nJKqgmUGTpx8TL1TkPtC1RJZ9tGJxfU73x",
                            "-minsporkkeys=3"])
        # connect nodes at start
        for i in range(0, 5):
            for j in range(i, 5):
                connect_nodes(self.nodes[i], j)

    def get_test_spork_value(self, node):
        info = node.spork('show')
        # use InstantSend spork for tests
        return info['SPORK_2_INSTANTSEND_ENABLED']

    def set_test_spork_value(self, node, value):
        # use InstantSend spork for tests
        node.spork('SPORK_2_INSTANTSEND_ENABLED', value)

    def run_test(self):
        # check test spork default state
        for node in self.nodes:
            assert(self.get_test_spork_value(node) == 4070908800)

        self.bump_mocktime(1)
        # first and second signers set spork value
        self.set_test_spork_value(self.nodes[0], 1)
        self.set_test_spork_value(self.nodes[1], 1)
        # spork change requires at least 3 signers
        time.sleep(10)
        for node in self.nodes:
            assert(self.get_test_spork_value(node) != 1)

        # third signer set spork value
        self.set_test_spork_value(self.nodes[2], 1)
        # now spork state is changed
        for node in self.nodes:
            wait_until(lambda: self.get_test_spork_value(node) == 1, sleep=0.1, timeout=10)

        self.bump_mocktime(1)
        # now set the spork again with other signers to test
        # old and new spork messages interaction
        self.set_test_spork_value(self.nodes[2], 2)
        self.set_test_spork_value(self.nodes[3], 2)
        self.set_test_spork_value(self.nodes[4], 2)
        for node in self.nodes:
            wait_until(lambda: self.get_test_spork_value(node) == 2, sleep=0.1, timeout=10)


if __name__ == '__main__':
    MultiKeySporkTest().main()
