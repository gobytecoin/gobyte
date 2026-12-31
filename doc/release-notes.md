# GoByte Core version 0.16.2.3
===============================

This is a security release. It fixes bugs that let any peer crash a node, and it contains a
consensus fix. This release is **mandatory** for all masternodes, miners, exchanges and pools, and
strongly recommended for everybody else. Please upgrade as soon as possible.

Please report bugs using the issue tracker at GitHub:

  <https://github.com/gobytecoin/gobyte/issues>


# Upgrading and downgrading

## How to Upgrade

If you are running an older version, shut it down. Wait until it has completely
shut down (which might take a few minutes in some cases), then run the
installer (on Windows) or just copy over `/Applications/GoByte-Qt` (on macOS) or
`gobyted`/`gobyte-cli`/`gobyte-qt` (on Linux).

## Downgrade warning

### Downgrade to a version < **0.16.2.X**

Downgrading to a version older than **0.16.2.X** may not be supported, and will
likely require a reindex.

# Compatibility

GoByte Core is supported and tested on operating systems using the
Linux Kernel 3.17+, macOS 14+, and Windows 10+. GoByte Core
should also work on most other Unix-like systems but is not as
frequently tested on them. It is not recommended to use GoByte Core on
unsupported systems.

# Release Notes

Notable changes
===============

Security: invalid quorum messages could crash a node
----------------------------------------------------
Nodes didn't check all parts of the messages that masternodes exchange to create a quorum (DKG)
before using them:

- An invalid signature in such a message crashed the node. Any peer could send one, without owning a
  masternode, and every node was affected, not only masternodes.
- A quorum member could crash other members with an invalid secret key share, or nodes with an invalid
  justification message.
- A quorum member could copy the contribution of another member. Honest members were then accused of
  sending invalid data, or the quorum could not be created at all.

Such messages are now rejected, and only the members that are at fault are excluded from the quorum.
If a whole contribution was copied, both the copy and the original are excluded, because they can't be
told apart. (gobyte#108)

All 0.16 releases before 0.16.2.3 are affected by these and the next bug. There is no workaround other than upgrading.

Security: one small message could keep a CPU core busy
------------------------------------------------------
A `getdata` message with an unknown type was never removed from the queue of the peer. The node then
used a whole CPU core until the peer disconnected. Any peer could cause this. Unknown types are now
dropped. (gobyte#111)

Security: limits for messages from other nodes
----------------------------------------------
Several problems that Bitcoin and Dash have fixed are now fixed here too (gobyte#161):

- Votes from other nodes could damage the memory of a node. (Dash Core #8122)
- A node could run out of ids for addresses and stop, if peers sent billions of them. The ids are larger
  now (bitcoin#30568, CVE-2024-52919), and a peer can only send one address every 10 seconds on average
  (bitcoin#22387). `getpeerinfo` shows the numbers as `addr_processed` and `addr_rate_limited`.
- Short messages could make a node reserve much memory for a spork or vote signature. (Dash Core #7438,
  #7440)
- Governance votes for unknown objects were kept without checking them. (Dash Core #7527)
- Masternodes: a peer could announce any number of signing sessions, and two parts of the code used
  shared data without a lock, which could crash the node. (Dash Core #7351, #7820, #4054)
- Masternodes stopped responding if a quorum had only one or two members. (Dash Core #4796)

Security: other nodes could use up the memory of a node
-------------------------------------------------------
Sizes in messages were checked too late or not at all, and several queues had no limit. The worst case was
a small message to a masternode that made it reserve gigabytes. These problems are fixed (gobyte#164):

- Signing messages, quorum commitments, bloom filters and mixing messages are checked before the memory is
  reserved. (Dash Core #7418, #7532, #7444, #7419)
- The queues for recovered signatures and signature shares and the list of seen ChainLocks are limited.
  (Dash Core #7402, #7415, #7424)
- The messages for the creation of quorums have a maximum size, and a limit for every masternode. All other
  peers share one limit. (Dash Core #7583)
- One `govsync` message could keep a node busy for a long time.
- A copy of a governance vote with a wrong signature could suppress the real vote. (Dash Core #7569)
- A masternode can have at most three inbound connections to a node. (Dash Core #7522)
- Peers that don't take part in a mixing session can't abort it anymore. (Dash Core #7419)

Security: InstantSend locks with an invalid signature were accepted
-------------------------------------------------------------------
Nodes did not reject every InstantSend lock with an invalid signature. Any peer could use this to crash a
node, or to block a payment with a lock that no masternode had signed. Such locks are now rejected, and
the peer that sent them is penalized. (gobyte#153)

Security: repeated wrong block messages could stop a node
---------------------------------------------------------
A peer that answered the request for the transactions of a new block (`blocktxn`) wrongly more than once
could stop a node. Any peer could cause this. The peer is now disconnected instead. This is a partial backport
of bitcoin#26898 (CVE-2024-35202) and Dash Core #7398. (gobyte#159)

Security: peers could delay new blocks
--------------------------------------
- A peer could cancel the download of a block from another peer by sending a changed copy of it.
  (bitcoin#27608, CVE-2024-52921)
- A new block was only requested from the first peer that announced it, and the node waited for several
  minutes if this peer didn't answer. The missing parts of a new block are now requested from up to three
  peers. (bitcoin#27626, bitcoin#27743, CVE-2024-52922)

Security: peers could change the clock of a node
------------------------------------------------
A node corrects its clock with the time of its peers. A few peers that sent a negative time right after the
start could move the clock so far that the node refused every new block. (gobyte#169, CVE-2024-52912)

Security: an invalid block could crash a node
---------------------------------------------
If a block was rejected early, other threads could still read its data after it was freed. Somebody has to
mine an invalid block to cause this. (gobyte#163, CVE-2024-52911)

Security: payment requests (BIP70) are switched off
---------------------------------------------------
A link or a file from somebody else could make the wallet download and read a payment request, with an old
version of OpenSSL that has known errors. A very large download could crash the wallet (CVE-2024-52918). The
wallet shows a message now instead. Links with an address (`gobyte:`) still work. (gobyte#171)

Connections could stall or slow down a node
-------------------------------------------
- Connections could stall if two nodes had a lot of data to send to each other at the same time.
  (bitcoin#27981)
- A peer that sent data faster than the node could process it could keep the network thread at 100% CPU,
  which slowed down all other connections. (Dash Core #7397)
- On Linux, a node could keep a peer in its list of connections after the peer had closed the connection.
  (Dash Core #7951, #8646)
- Masternodes: many idle connections at once could keep other masternodes out. At most 16 new connections
  are protected now, and the connection of a removed peer is closed at once. (Dash Core 773ca61f38,
  d60c6e46ad)

Security: urgent data could use up the memory of a node
-------------------------------------------------------
A peer could send TCP urgent data to make a node receive more although its receive buffer was full. This
affects nodes with `-socketevents=select`, which is the default on Windows and macOS. (bitcoin#36665,
CVE-2026-117350)

Security: misbehaving peers are not banned anymore
--------------------------------------------------
Every misbehaving peer was added to the list of banned addresses, which has no size limit. An attacker with
many addresses could fill the memory of a node (bitcoin#19219, CVE-2020-14198). Such peers are now
disconnected and "discouraged" instead:

- They can connect again, but they are the first ones to be disconnected if there isn't enough space. The
  node makes no connections to them.
- This lasts until the node is restarted. `-bantime`, `setban remove` and `clearbanned` have no effect on it,
  and discouraged addresses can't be listed.
- `listbanned` only returns addresses that were banned with `setban` or in the GUI, and doesn't have the
  field `ban_reason` anymore. `-bantime` only applies to these bans.

Mining could stop because of masternode transactions
----------------------------------------------------
Some transactions in the mempool are valid alone, but not in the same block. The node still selected them, so
`getblocktemplate` failed and no block could be created. This happened in these cases:

- A masternode was updated, and at the same time a new registration with the same collateral replaced it.
  (Dash Core #7489, #4154, #3980, gobyte#167)
- The collateral of a new registration was spent before the registration was mined. (partial Dash Core #7473,
  gobyte#189)
- A reorganization of the chain removed or changed a masternode, but its updates stayed in the mempool.
  (Dash Core #8214, #7638)

Problems after a reorganization of the chain
--------------------------------------------
- A node stopped if a transaction in a block with a ChainLock conflicted with two InstantSend locks.
  (Dash Core #4650)
- After a reorganization, a node could reject a valid block with `bad-cbtx-quorummerkleroot`.
  (Dash Core #7491)
- A node could stop, or stay on a chain with less work, after invalid blocks were reconsidered. ChainLocks
  and the RPC `reconsiderblock` do this. (Dash Core #3965, #4545)

Consensus: negative transaction versions are rejected
-----------------------------------------------------
A transaction's `nVersion` and `nType` share one 32-bit field. Earlier releases re-serialized a
transaction with a negative `nVersion` with different bytes than it was received with, so nodes could
disagree about a block containing one. This release serializes the field exactly as received and adds a
consensus rule: once DIP0003 is active, a transaction with a negative `nVersion` is invalid
(`bad-txns-version`). No such transaction exists on mainnet up to block 1,688,412 or on testnet, so no
activation height is needed and existing blocks stay valid. **Miners and masternodes must upgrade.**
This is a backport of the Dash Core v23.1.9 fix. (gobyte#96)

Sporks signed with the previous key
-----------------------------------
The mainnet spork key changed in 0.16.2.2. Nodes banned peers that still relayed sporks signed with the
previous key, although these peers did nothing wrong. Such sporks are now ignored without banning the
peer. (gobyte#100)

`submitblock` could crash a node
--------------------------------
The node could stop with a crash after `submitblock`, which mining pools call for every block. (gobyte#129)

A ChainLock could be replaced by an older one
---------------------------------------------
If two ChainLocks arrived at almost the same time, a node could replace the newer one with the older one.
The newest block then had no ChainLock on this node until the next block got one. This is a backport of
Dash Core #6924. (gobyte#146)

New testnet
-----------
The testnet starts again from a new genesis block, together with GoByte Core 0.17. Back up testnet
wallets that you still need, then delete the `testnet3` folder before you start this version on
testnet. DIP0020 can activate there after January 15, 2027. 0.16 doesn't know it, so testnet nodes need
0.17 after that. Mainnet isn't affected. (gobyte#128)

Existing regtest data has to be deleted too. (gobyte#127)

Other changes
-------------
- Links that start with `gobyte://` give the right address now. (gobyte#130)
- Creating denominations for PrivateSend could freeze the wallet and the node. (gobyte#194)
- Masternodes only accept a PrivateSend collateral with one input and one output, which is how every wallet
  creates it. (partial Dash Core #7136, Dash Core edd522a47e, gobyte#222)
- `importprivkey` without a label keeps the label of an address that is already in the wallet. (bitcoin#13381)
- Confirmed coins with a lock time don't disappear from the balance anymore if the clock goes back.
  (partial bitcoin#24067)
- A node could crash while it was shutting down. This was rare. (partial Dash Core #4563, gobyte#226)
- The JSON data of a governance object can have at most 512 nested levels, as in newer versions of Dash Core. Real
  objects have at most 3. (gobyte#252)
- Text that is longer than any address or key is refused early when it is read as one. (bitcoin#17511)
- Three small fixes from upstream: pending masternode updates in the mempool when an operator key changes (Dash Core
  6c1f611f59), one answer for several announced blocks (bitcoin#18962), and a size check in ZeroMQ (libzmq 4.3.1).
- Announced blocks during the header sync are handled as in Bitcoin again: the node also asks one more peer for each new
  block. It only asks this peer for more if it sends new headers. (Dash Core 26d477b6ae, bitcoin#25720, part of
  bitcoin#25454)
- Two smaller errors are fixed: in the time check of mixing queues (Dash Core #7236) and in the HTTP server at
  shutdown (bitcoin#25983).
- Release files are named after the full version, for example
  `gobytecore-0.16.2.3-x86_64-linux-gnu.tar.gz`. (gobyte#136)

See detailed [set of changes][set-of-changes].

# Credits

Thanks to everyone who directly contributed to this release:

- D0WN3D
- The Bitcoin Core Developers
- The Dash Core Developers

As well as everyone that submitted issues, reviewed pull requests and helped
debug the release candidates.

# Older releases

These releases are considered obsolete. Old release notes can be found here:

- [v16.2.2](https://github.com/gobytecoin/gobyte/blob/master/doc/release-notes/gobyte/release-notes-0.16.2.2.md) released Apr/01/2026
- [v16.2.1](https://github.com/gobytecoin/gobyte/blob/master/doc/release-notes/gobyte/release-notes-0-16.2.1.md) released Dec/06/2021
- [v16.1.1](https://github.com/gobytecoin/gobyte/blob/master/doc/release-notes/gobyte/release-notes-0-16.1.1.md) released Oct/05/2021
- [v12.2.4](https://github.com/gobytecoin/gobyte/blob/master/doc/release-notes/gobyte/release-notes-0-12.2.4.md) released Jun/18/2018

[set-of-changes]: https://github.com/gobytecoin/gobyte/compare/v0.16.2.2...gobytecoin:v0.16.2.3
