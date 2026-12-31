GoByte Core version 17.0.3
==========================

Release is now available from:

  <https://www.gobyte.network/downloads/#wallets>

This is a new major version release, bringing new features, various bugfixes
and other improvements.

This release is mandatory for all nodes.

Please report bugs using the issue tracker at github:

  <https://github.com/gobytecoin/gobyte/issues>


Upgrading and downgrading
=========================

How to Upgrade
--------------

If you are running an older version, shut it down. Wait until it has completely
shut down (which might take a few minutes for older versions), then run the
installer (on Windows) or just copy over /Applications/GoByte-Qt (on Mac) or
gobyted/gobyte-qt (on Linux). If you upgrade after DIP0003 activation and you were
using version < 0.13 you will have to reindex (start with -reindex-chainstate
or -reindex) to make sure your wallet has all the new data synced. Upgrading
from version 0.13 should not require any additional actions.

When upgrading from a version prior to 0.14.0.3, the
first startup of GoByte Core will run a migration process which can take a few
minutes to finish. After the migration, a downgrade to an older version is only
possible with a reindex (or reindex-chainstate).

Downgrade warning
-----------------

### Downgrade to a version < 0.14.0.3

Downgrading to a version older than 0.14.0.3 is no longer supported due to
changes in the "evodb" database format. If you need to use an older version,
you must either reindex or re-sync the whole chain.

### Downgrade of masternodes to < 17.0.3

Starting with the 0.16 release, masternodes verify the protocol version of other
masternodes. This results in PoSe punishment/banning for outdated masternodes,
so downgrading even prior to the activation of the introduced hard-fork changes
is not recommended.

Notable changes
===============

New version numbers
-------------------
The leading `0.` of the version number is gone, as in Dash Core and Bitcoin Core. This release is 17.0.3,
because it is based on Dash 0.17.0.3. Version numbers have three parts: major, minor and build. The `version` field of
`getnetworkinfo` keeps growing as before: 160202 for 0.16.2.2 and 170003 for 17.0.3. The user agent that
other nodes see is `/GoByte Core:17.0.3/`. Scripts that parse the version as four numbers must be adapted.

Negative transaction versions are rejected
------------------------------------------
A transaction's `nVersion` and `nType` share one 32-bit field. Earlier releases
re-serialized a transaction with a negative `nVersion` with different bytes than
it was received with, so nodes could disagree about a block containing one.
This release serializes the field exactly as received and adds a consensus rule:
once DIP0003 is active, a transaction with a negative `nVersion` is invalid
(`bad-txns-version`). No such transaction exists on mainnet or testnet, so no
activation height is needed and existing blocks stay valid. Miners and
masternodes must upgrade. This is a backport of the Dash Core v23.1.9 fix.

Changes regarding misbehaving peers
-----------------------------------
Peers that misbehave (e.g. send invalid blocks) are not added to the list of
banned addresses anymore, because this list has no size limit (CVE-2020-14198).
They are disconnected and referred to as discouraged:

- Incoming connections are still allowed from them, but they're preferred for
  eviction. There are no outgoing connections to them.
- Discouragement doesn't time out after 24 hours or the `-bantime` setting, and
  is not persisted over restarts.
- There is no method to list discouraged addresses. The `listbanned` RPC only
  returns addresses that were banned with `setban`, and no longer has the
  `ban_reason` field.
- Discouragement cannot be removed with `setban remove` or `clearbanned`, only by
  restarting the node.

Opcode updates
--------------
Several opcodes have been reactivated/introduced to broaden the functionality
of the system and enable developers to build new solutions. These opcodes are
a combination of previously disabled ones that have been found to be safe and
new ones previously introduced by Bitcoin Cash. Details of the opcodes are
provided in [DIP-0020](https://github.com/dashpay/dips/blob/master/dip-0020.md).

These opcodes are activated via a BIP9 style hard fork that uses bit 6. On
mainnet, signalling began on April 1st, 2026 and times out on July 1st, 2027.
On testnet it begins on January 15th, 2027. Any nodes that do not upgrade by the
time this feature is activated will diverge from the rest of the network.

From the activation of these opcodes on, each masternode and superblock payment
needs its own output in the coinbase transaction. Before, a block that owed two
payments with the same address and the same amount was also valid with only one
of them. `getblocktemplate` already lists every payment separately. Pools and
miners must not merge them.

`OP_CHECKDATASIG` and `OP_CHECKDATASIGVERIFY` count as one signature operation
each when a node decides whether to accept and relay a transaction. For example,
a P2SH script with more than 15 signature operations is non-standard. This
applies as soon as a node is upgraded. The limit for blocks doesn't count them.

DKG Data Sharing
----------------
Quorum resilience has been improved by enabling masternodes to request DKG data
from other quorum members. This makes it possible for corrupted masternodes to
recover the DKG data they need to participate in quorums they are part of.
Details are provided in [DIP-0021](https://github.com/dashpay/dips/blob/master/dip-0021.md).

Dash Platform
-------------
GoByte doesn't use Dash Platform. The quorum type `LLMQ_100_67`, which Dash 0.17
added for it, is therefore not part of this release. The RPCs that came with it
are, and so is the restricted RPC user (`-platform-user`). On a masternode, this
user can only call:
- `getbestblockhash`
- `getbestchainlock`
- `getblockcount`
- `getblockhash`
- `quorum verify`
- `verifyislock`

BLS update
----------
GoByte Core’s BLS signature library has been updated based on v1.0 of the
Chia BLS library to support migration to a new BLS signature scheme which will
be implemented in a future version of GoByteCore. These changes will be made to
align with standards and improve security.

Network performance improvements
--------------------------------
This version of GoByte Core includes multiple optimizations to the network and
p2p message handling code.

We reintroduced [Intra-Quorum Connections](https://github.com/dashpay/dips/blob/master/dip-0006.md#intra-quorum-communication)
which were temporary disabled with the introduction of
`SPORK_21_QUORUM_ALL_CONNECTED`. This should make communications for masternodes
belonging to the same quorum more robust and improve network connectivity in
general.

FreeBSD and MacOS machines will now default to the new `kqueue` network mode
which is similar to `epoll` mode on linux-based. It removes most of the CPU
overhead caused by the sub-optimal use of `select` in the network thread when
many connections were involved.

Wallet changes
--------------
Upgrading a non-Hierarchical Deterministic (HD) wallet to an HD wallet is now
possible. Previously new HD wallets could be created, but non-HD wallets could
not be upgraded. This update will enable existing non-HD wallets to upgrade to
take advantage of HD wallet features. Upgrades can be done via either the debug
console or command line and a new backup must be made when this upgrade is
performed.

Users can now load and unload wallets dynamically via RPC and GUI console.
It's now possible to have multiple wallets loaded at the same time, however only
one of them is going to be active and receive updates or be used for sending
transactions at a specific point in time.

Also, enabling wallet encryption no longer requires a wallet restart.

Sporks
------
Several spork changes have been made to streamline code and improve system
reliability. Activation of `SPORK_22_PS_MORE_PARTICIPANTS` in GoByteCore v0.16
has rendered that spork unnecessary. The associated logic has been hardened
and the spork removed. `SPORK_21_QUORUM_ALL_CONNECTED` logic has been split
into two sporks, `SPORK_21_QUORUM_ALL_CONNECTED` and `SPORK_23_QUORUM_POSE`,
so that masternode quorum connectivity and quorum Proof of Service (PoSe) can
be controlled independently. Finally, `SPORK_2_INSTANTSEND_ENABLED` has a new
mode (value: 1) that enables a smooth transition in case InstantSend needs to
be disabled.

Statoshi backport
------------------
This version includes a [backport](https://github.com/dashpay/dash/pull/2515)
of [Statoshi functionality](https://github.com/jlopp/statoshi) which allows
nodes to emit metrics to a StatsD instance. This can help node operators to
learn more about node performance and network state in general. We added
several command line options to give node operators more control, see options
starting with `-stats` prefix.

Payment requests (BIP70) are removed
------------------------------------
The wallet doesn't open payment requests anymore, neither from links nor from
files, and shows a message instead. `gobyte:` links with an address still work,
also if they contain a payment request. Merchants have to use an address or such
a link. Old transactions that were made with a payment request stay in the
wallet, but the name of the merchant isn't shown.

The options `-rootcertificates` and `-allowselfsignedrootcertificates` of
`gobyte-qt` are gone. Protobuf isn't needed anymore to build the wallet, and the
option `--with-protoc-bindir` of `configure` is removed.

PrivateSend rename
------------------
PrivateSend has been renamed to CoinJoin to better reflect the functionality
it provides and align with industry standard terminology. The renaming only
applies to the UI and RPCs but does not change functionality.

Build system
------------
Multiple packaged in `depends` were updated. Current versions are:
- biplist 1.0.3
- bls-gobyte 1.1.0
- boost 1.81.0
- cmake 3.14.7
- expat 2.2.5
- mac alias 2.0.7
- miniupnpc 2.0.20180203
- qt 5.15.18
- zeromq 4.2.3

Packages dbus, libX11, libXext, protobuf, xextproto, xtrans and zlib are no
longer used.

On Linux, `gobyte-qt` now needs more libraries of the system, because Qt doesn't
have its own copies of them anymore. Most desktops already have them. On Debian
and Ubuntu: `apt install libxkbcommon-x11-0 libxcb-icccm4 libxcb-image0
libxcb-keysyms1 libxcb-randr0 libxcb-render-util0 libxcb-shape0 libxcb-sync1
libxcb-xfixes0 libxcb-xinerama0 libxcb-xkb1`.

Minimum supported macOS version was bumped to 14.10.

RPC changes
-----------
There are seven new RPC commands which are GoByte specific and seven new RPC
commands introduced through Bitcoin backports. One previously deprecated RPC,
`estimatefee`, was removed and several RPCs have been deprecated.

The new RPCs are:
- `createwallet`
- `getaddressesbylabel`
- `getaddressinfo`
- `getzmqnotifications`
- `gobject list-prepared`
- `listlabels`
- `masternode payments`
- `quorum getdata`
- `quorum verify`
- `signrawtransactionwithkey`
- `signrawtransactionwithwallet`
- `unloadwallet`
- `verifychainlock`
- `verifyislock`
- `upgradetohd`

The deprecated RPCs are all related to the deprecation of wallet accounts and
will be removed in GoByteCore v0.18. Note that the deprecation of wallet accounts
means that any RPCs that previously accepted an “account” parameter are
affected — please refer to the RPC help for details about specific RPCs.

The deprecated RPCs are:
- `getaccount`
- `getaccountaddress`
- `getaddressbyaccount`
- `getreceivedbyaccount`
- `listaccounts`
- `listreceivedbyaccount`
- `masternode current`
- `masternode winner`
- `move`
- `sendfrom`
- `setaccount`

`protx register` and `protx register_fund` RPCs now accept an additional `submit` parameter
which allows producing and printing ProRegTx-es without relaying them
to the network.

Also, please note that all mixing-related RPCs have been renamed to replace
“PrivateSend” with “CoinJoin” (e.g. `setprivatesendrounds` -> `setcoinjoinrounds`).

Please check `help <command>` for more detailed information on specific RPCs.

Command-line options
--------------------
Changes in existing cmd-line options:

New cmd-line options:
- `-dip8params`
- `-llmq-data-recovery`
- `-llmq-qvvec-sync`
- `-llmqinstantsend`
- `-platform-user`
- `-statsenabled`
- `-statshost`
- `-statshostname`
- `-statsport`
- `-statsns`
- `-statsperiod`
- `-zmqpubhashrecoveredsig`
- `-zmqpubrawrecoveredsig`

Also, please note that all mixing-related command-line options have been
renamed to replace “PrivateSend” with “CoinJoin” (e.g. `setprivatesendrounds`
-> `setcoinjoinrounds`).

Please check `Help -> Command-line options` in Qt wallet or `gobyted --help` for
more information.

Backports from Bitcoin Core 0.17
--------------------------------

This release also introduces over 450 updates from Bitcoin v0.17 as well as
some updates from Bitcoin v0.18 and more recent versions. This includes a
number of performance improvements, dynamic loading of wallets via RPC, support
for signalling pruned nodes, and a number of other updates that will benefit
GoByte users. Bitcoin changes that do not align with GoByte’s product needs, such
as SegWit and RBF, are excluded from our backporting. For additional detail on
what’s included in Bitcoin v0.17, please refer to [their release notes](https://github.com/bitcoin/bitcoin/blob/master/doc/release-notes/release-notes-0.17.0.md).

Miscellaneous
-------------
A lot of refactoring, code cleanups and other small fixes were done in this release.

17.0.3 Change log
=================

See detailed [set of changes](https://github.com/gobytecoin/gobyte/compare/v0.16.2.2...v17.0.3).

Credits
=======

Thanks to everyone who directly contributed to this release:

The GoByte Core developers
 - sirbond
 - d0wn3d

The Dash Core developers, The Bitcoin Core developers

As well as everyone that submitted issues and reviewed pull requests.

Older releases
==============

GoByte is a fork of the Dash project, previously known as Darkcoin.

Darkcoin tree 0.8.x was a fork of Litecoin tree 0.8, original name was XCoin
which was first released on Jan/18/2014.

These release are considered obsolete. Old release notes can be found here:


- [v0.16.2.2](https://github.com/gobytecoin/gobyte/blob/master/doc/release-notes/gobyte/release-notes-0.16.2.2.md) released April/01/2026
- [v0.16.1.1](https://github.com/gobytecoin/gobyte/blob/master/doc/release-notes/gobyte/release-notes-0.16.1.1.md) released Octrober/05/2021
