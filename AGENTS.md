# Agent Guidelines for GoByte Core

Development guidelines for AI agents working on the GoByte Core codebase. Claude Code loads this file
through `CLAUDE.md`.

## Project Overview

GoByte is a cryptocurrency node implementation and a direct fork of Dash, which is itself a fork of
Bitcoin Core. It is written mainly in C++ with Python functional tests and builds with autotools. It
includes masternodes, LLMQ (Long Living Masternode Quorums), InstantSend, ChainLocks, CoinJoin,
governance and sporks. Proof of work uses the **NeoScrypt** algorithm (Dash uses X11).

- **Released:** the 0.16.x line.
- **In development:** 17.x on `develop`, based on Dash 0.17.0.3. It drops the leading `0.` of the version, so the
  first release is 17.0.3, with the tag `v17.0.3`.
- **Roadmap:** follow Dash one major version at a time (17 → 18 → 19 → … → 24). Each step
  backports what changed between the two Dash versions onto `develop`, keeps GoByte's own parts, and
  activates that version's forks on GoByte's chain before the next step begins. Don't start again from
  a Dash release tag: that means redoing the rename and rebrand at every step.

This software runs a live network that holds real money. A mistake in consensus code, chain
parameters, sporks or the P2P protocol can split the chain or get nodes banned. See
[Consensus-Critical Code](#consensus-critical-code).

## Directory Structure

```
src/
├── bench/              # Performance benchmarks
├── bls/                # BLS cryptographic operations
├── coinjoin/           # CoinJoin mixing (replaces PrivateSend)
├── compat/             # Compatibility layer
├── consensus/          # Consensus rules (merkle, tx_verify, params)
├── crypto/             # Cryptographic primitives (sha256, neoscrypt.c)
├── evo/                # Evolution / deterministic masternode data, special transactions
├── governance/         # Governance system (proposals, voting, superblocks)
├── immer/              # Immutable data structures
├── interfaces/         # Node / wallet interfaces
├── leveldb/            # LevelDB database
├── llmq/               # LLMQ quorums, DKG, signing, InstantSend, ChainLocks
├── masternode/         # Masternode sync, metadata, payments
├── policy/             # Policy (fees, policy.cpp)
├── primitives/         # Transaction / block primitives
├── qt/                 # GUI implementation (Qt 5)
├── rpc/                # JSON-RPC server and endpoints
├── script/             # Script interpreter
├── secp256k1/          # Elliptic curve cryptography
├── support/            # Utility functions
├── test/               # Unit tests (Boost.Test)
├── univalue/           # JSON library
├── wallet/             # Wallet implementation
└── zmq/                # ZeroMQ notifications
test/functional/        # Python functional tests
test/lint/              # Lint scripts
```

### Directories to Exclude

**Under any circumstances**, do not change vendored dependencies:
- `src/{leveldb,secp256k1,univalue,immer}`
- `src/crypto/ctaes` (AES encryption)

**Unless specifically prompted**, avoid:
- `.github`: GitHub workflows and configs
- `depends`: dependency build system
- `ci`: continuous integration
- `contrib`: contributed scripts
- `doc`: documentation


## Consensus-Critical Code

Change these only when the task explicitly asks for it, and say in your summary that the change
affects consensus:

- `src/chainparams.cpp`, `src/consensus/`, `src/pow.cpp`, `src/validation.cpp`
- `src/crypto/neoscrypt.*`: any change must still reproduce the mainnet genesis hash
- `src/spork.*`, `src/evo/`, `src/llmq/`, `src/governance/`, `src/masternode/`
- `src/primitives/`, `src/serialize.h`, `src/protocol.*`, `src/version.h` (wire and disk formats)

Take extra care, in changes and in reviews, with:

- **Special transactions** (`src/evo/`): payload serialization, and the difference between what the
  mempool accepts and what a block accepts.
- **Masternode list and EvoDB:** updates must give the same list after a reorg, a restart or a reindex.
- **Quorums** (`src/llmq/`): DKG messages, signing sessions, recovered signatures, and choosing the quorum
  type and members by height.
- **InstantSend and ChainLocks:** conflicting locks, and locks that arrive before their transaction or block.
- **Governance:** votes, triggers and superblock payments.
- **Sporks:** they are active on GoByte's mainnet. Newer Dash versions fix their values on mainnet, so check
  every spork change that comes with a backport.
- **P2P messages:** size limits, work and memory that a peer can cause, and `Misbehaving()` for peers that did
  nothing wrong.
- **Proof of work and rewards:** NeoScrypt, difficulty, subsidy and masternode payments.
- **Time and shutdown:** mocktime, the scheduler, and threads that still run while the node stops.

Several Dash-era values look wrong but belong to the released chain: historical activation heights,
the `DarkCoin Signed Message:\n` magic, and the `BITCOIN_*` include guards. Don't "fix" them.

## Build Commands

`CMakeLists.txt` is only a stub for IDEs (CLion) and doesn't build anything.

### Initial Setup
```bash
./autogen.sh
./configure [options]
make -j"$(nproc)"
```

### Common Configure Options
```bash
./configure --enable-debug          # Debug build with symbols
./configure --disable-tests         # Skip building tests
./configure --disable-bench         # Skip building benchmarks
./configure --enable-lcov           # Enable code coverage
./configure --enable-werror         # Treat warnings as errors
./configure --with-sanitizers=address,undefined   # Address/undefined sanitizers
./configure --disable-wallet --with-gui=no --disable-zmq   # Fast node-only build (no functional tests)
```

### Building With depends
```bash
make -C depends -j"$(nproc)"        # add NO_QT=1 to skip the GUI
./configure --prefix="$PWD/depends/$(depends/config.guess)"
make -j"$(nproc)"
```

Release builds use `-O2`.

### Running Tests
```bash
make check                                    # Run all unit tests
src/test/test_gobyte                          # Run tests directly
src/test/test_gobyte --run_test=suite_name    # Run a specific test suite
src/test/test_gobyte --run_test=suite_name/test_case   # Run a specific test case
src/test/test_gobyte --log_level=all --run_test=suite_name   # Verbose output
src/test/test_gobyte --help                   # Show available options
```

### Running Functional Tests
Functional tests need a build with the wallet, utils and `gobyted` enabled. With the node-only
configuration, `test_runner.py` reports that no tests can run. Many GoByte tests also need the
`gobyte_hash` Python module (see `test/README.md`):

```bash
git clone https://github.com/gobytecoin/gobyte_hash && (cd gobyte_hash && python3 setup.py install)
```

```bash
test/functional/test_runner.py                # Run the base set of functional tests
test/functional/test_runner.py --extended     # Run extended tests
test/functional/test_runner.py feature_llmq_signing.py   # Run a specific test
test/functional/test_runner.py --coverage     # Track RPC coverage
test/functional/test_runner.py -j"$(nproc)"   # Parallel execution
test/functional/test_runner.py --failfast     # Stop at the first failure
```

Report test results as they are. CI passes on `develop`, so expect a new failure to come from your change.
If you think it doesn't, show that the test also fails without it. Local failures can come from the setup,
for example a missing Python module or a running node that uses the same port.

A regression test must fail without the fix and pass with it. Run it both ways, and say in the PR that you
did. It must check the behavior that was broken, not only something related to it. Add the check to an
existing test if one already covers the area.

### Linting
```bash
test/lint/all-lint.py                  # Run the Python lint checks (skips a few, see the script)
test/lint/lint-whitespace.py           # Trailing whitespace and tabs
test/lint/lint-includes.py             # Duplicate includes, Boost deps, bracket syntax
test/lint/lint-include-guards.py       # Include guards are present
test/lint/lint-format-strings.py       # Format string consistency
test/lint/lint-logs.py                 # Logs are terminated with \n
test/lint/lint-assertions.py           # Proper assertion usage in RPC
test/lint/lint-circular-dependencies.sh   # Circular dependencies
test/lint/lint-files.py                # File names and permissions
test/lint/lint-python.py               # Python lint
test/lint/lint-shell.py                # Shell script linting with shellcheck
test/lint/lint-shell-locale.py         # LC_ALL=C in shell scripts
test/lint/check-rpc-mappings.py        # RPC argument consistency
test/lint/cppcheck-gobyte.py           # cppcheck on GoByte's own files (a CI job of its own)
contrib/devtools/clang-format-diff.py  # C++ formatting of changed lines
```

## C++ Code Style

The project uses **C++14** (`configure.ac`). `doc/developer-notes.md` was partly copied from a newer
upstream and mentions APIs this tree doesn't have (`Assume`, `CHECK_NONFATAL`, `LogInfo`). Trust the
code over that document.

### Formatting (clang-format)
- Use `src/.clang-format`, but only on the lines you change. Never reformat whole files: it hides the
  real differences from Dash and makes every later Dash upgrade harder.
- 4-space indentation (no tabs) for every block except namespaces
- No indentation for `public`/`protected`/`private` or `namespace`
- Braces on new lines for classes, functions and methods
- Braces on the same line for control structures
- No extra spaces inside parentheses
- No space after function names; one space after `if`, `for`, `while`
- A single-line `if` without braces is allowed; otherwise use braces

### Naming Conventions
- **Match the surrounding code.** Most existing code uses Dash and Bitcoin's older Hungarian-style
  names (`nHeight`, `fValid`, `mapSporksActive`, `pindex`, `CSporkManager`). Don't rename existing
  symbols.
- **New code** may follow the newer convention:
  - Variables and functions: `snake_case` (e.g. `my_variable`, `get_value`)
  - Class names: `UpperCamelCase` (e.g. `MyClass`)
  - Member variables: `m_` prefix (e.g. `m_count`)
  - Global variables: `g_` prefix (e.g. `g_count`)
  - Constants: `ALL_CAPS` with underscores
- **Test suites:** `<source>_tests` (e.g. `getarg_tests`)

### Imports and Organization
- Use bracket syntax `#include <foo/bar.h>`, not quotes
- Include every header file you use directly
- Use include guards: `#ifndef BITCOIN_FOO_BAR_H`
- Terminate namespaces with a comment: `} // namespace foo`
- Don't use `using namespace ...` in headers

### Types and Casting
- Use `nullptr`, not `NULL` or `(void*)0`
- Use list initialization: `int{x}`
- Prefer `static_cast`, `reinterpret_cast` and `const_cast` over C-style casts
- Use `uint8_t` instead of bare `char` for bytes
- Align pointers and references left: `type& var`, not `type &var`
- C++14 only: no `std::optional` (use `boost::optional`), no `std::string_view`, no structured
  bindings, no `if constexpr`
- Use `Span<T>` (`src/span.h`) for flexible container parameters

### Error Handling
- Use `assert` for unrecoverable logic bugs, and `static_assert` where possible
- Never use assertions for user or network input validation
- Call `Misbehaving()` only for peers that are provably at fault
- Build with `-DDEBUG_LOCKORDER` when you test locking code

### Logging
- `LogPrintf(...)`: always logged (use instead of `printf`)
- `LogPrint(category, ...)`: logged only for that category (e.g. `LogPrint(BCLog::MEMPOOL, "msg\n")`)
- Terminate log messages with `\n`

### Doxygen Comments
```cpp
/** Description of function
 * @param[in] arg1 Description
 * @param[in] arg2 Another description
 * @pre Precondition for function
 */
bool function(int arg1, const char* arg2);

// For members:
int var; //!< Description after member
//! Description before member
int var2;
```

## Important Global Variables
```cpp
extern CCriticalSection cs_main;              // validation.h - main chain state
extern CTxMemPool mempool;                    // validation.h - transaction mempool
extern CChain& chainActive;                   // validation.h - active chain
extern BlockMap& mapBlockIndex;               // validation.h - block index map
extern std::unique_ptr<CCoinsViewCache> pcoinsTip;   // validation.h - UTXO cache
extern std::unique_ptr<CConnman> g_connman;   // net.h - network manager
extern std::atomic_bool g_is_mempool_loaded;  // validation.h - mempool loaded state
// Dash managers: sporkManager, governance, masternodeSync, deterministicMNManager, llmq::*
```

## Locking Model
```cpp
{
    LOCK(cs_main);       // ALWAYS use braces with locks
}
LOCK2(cs_main, cs_vNodes);  // Multiple locks
AssertLockHeld(cs_main);    // Check a lock is held
AssertLockNotHeld(cs_main);
```

Never take a subsystem lock and then `cs_main` (see the comments in `spork.cpp`).

## High-Level Architecture

GoByte extends Dash through composition:

```
GoByte Components
├── NeoScrypt (PoW, replaces Dash's X11)
├── Dash Foundation
│   ├── Masternodes (infrastructure)
│   │   ├── LLMQ (quorum infrastructure)
│   │   │   ├── InstantSend (transaction locking)
│   │   │   └── ChainLocks (block finality)
│   │   ├── CoinJoin (coin mixing)
│   │   └── Governance voting
│   └── Spork system (feature control)
└── Bitcoin Core Foundation (blockchain, consensus, networking)
```

### Key Components

- **Masternodes** (`src/masternode/`, `src/evo/`): deterministic masternode lists
  (`CDeterministicMNManager`), special transactions (ProRegTx, ProUpServTx, etc.)
- **LLMQ** (`src/llmq/`): quorums for ChainLocks (`CChainLocksHandler`), InstantSend
  (`CInstantSendManager`), signing and DKG
- **CoinJoin** (`src/coinjoin/`): coin mixing for privacy
- **Governance** (`src/governance/`): proposals, voting, treasury
- **Sporks** (`src/spork.*`): network-wide feature switches signed by the spork key
- **NeoScrypt** (`src/crypto/neoscrypt.c`, `neoscrypt_asm.S`): GoByte's PoW algorithm

### GoByte-Specific Databases

- **CFlatDB** (`src/flat-database.h`): flat-file database for Dash/GoByte data
  - `CMasternodeMetaMan`: masternode metadata (`mncache.dat`)
  - `CGovernanceManager`: governance objects (`governance.dat`)
  - `CSporkManager`: spork state (`sporks.dat`)
  - `CNetFulfilledRequestManager`: network request tracking (`netfulfilled.dat`)
- **CDBWrapper**: LevelDB wrapper for blockchain data
  - `CEvoDB`: deterministic masternode data
  - `CDKGSessionManager`: LLMQ DKG session data
  - `CQuorumManager`: quorum state
  - `CRecoveredSigsDb`: LLMQ recovered signatures
  - `CInstantSendDb`: InstantSend locks

### Integration Patterns

#### Initialization Flow (`src/init.cpp`)
1. **Basic setup**: core Bitcoin/Dash initialization
2. **Parameter interaction**: GoByte-specific configuration validation
3. **Manager setup**: global managers created (EvoDB, masternode, LLMQ, governance, sporks)
4. **Main initialization**: chain load, flat-file databases loaded, LLMQ threads started

#### Consensus Integration
- **Block validation extensions**: special transaction and CbTx validation
- **Mempool extensions**: special transaction handling and InstantSend conflicts
- **Chain state extensions**: masternode list and quorum state tracking
- **Fork prevention**: ChainLocks prevent reorganizations

#### Key Design Patterns
- **Manager pattern**: one global manager for each subsystem
- **Event-driven architecture**: `CValidationInterface` callbacks coordinate subsystems
  (`CDSNotificationInterface` forwards them to the Dash managers)
- **Immutable data structures**: masternode lists use the Immer library
- **Extension over modification**: minimal changes to the Bitcoin Core / Dash foundation

### Critical Interfaces
- **CValidationInterface** (`src/validationinterface.h`): block and transaction events
- **CDSNotificationInterface** (`src/dsnotificationinterface.h`): Dash subsystem notifications
- **Special transaction serialization**: payload routines in `src/evo/specialtx.h`
- **BLS integration** (`src/bls/`): the signature scheme behind quorums

## Python Code Style (Functional Tests)
- Follow PEP-8 and use flake8
- Avoid wildcard imports
- Use `'{}'.format(x)` or f-strings, not `'%s' % x`
- Test file naming: `<area>_<name>.py` (`feature_`, `rpc_`, `wallet_`, `p2p_`, ...)
- Base classes: `BitcoinTestFramework`, or `GoByteTestFramework` for tests that need masternodes or
  quorums (`test/functional/test_framework/test_framework.py`)

## RPC Guidelines
- Method names: lowercase with no separators (`getrawtransaction`), or Dash-style command groups
  (`masternode list`, `spork show`)
- Use the JSON parser for arguments
- Add non-string arguments to `vRPCConvertParams` in `src/rpc/client.cpp`
- An RPC method must be either wallet or non-wallet, not both

## Debugging Tips
```bash
# Full debug logging
src/gobyted -debug=1 -printtoconsole

# Category-specific
src/gobyted -debug=mempool -debug=net -debug=spork -debug=llmq

# Inspect running state
src/gobyte-cli spork show
src/gobyte-cli quorum list
src/gobyte-cli masternode count

# Memory debugging
valgrind --suppressions=contrib/valgrind.supp src/test/test_gobyte

# Debug with gdb
gdb --args src/gobyted -regtest
```

## Development Workflow

### Common Tasks
```bash
# Clean build
make clean

# Run gobyted with debug logging
src/gobyted -debug=all -printtoconsole
```

## Adding New Code

### Adding a New RPC
1. Implement `UniValue mycall(const JSONRPCRequest& request)` in the right `src/rpc/*.cpp` (or
   `src/wallet/rpcwallet.cpp`), and throw the help text when `request.fHelp` is set
2. Add it to that file's `static const CRPCCommand commands[]` table, which is registered by
   `Register*RPCCommands()` (`src/rpc/register.h`)
3. Add non-string arguments to `vRPCConvertParams` in `src/rpc/client.cpp`

### Adding a New Unit Test
1. Add a test file in `src/test/` named `<feature>_tests.cpp`
2. Add it to `src/Makefile.test.include`
3. Use `BOOST_FIXTURE_TEST_SUITE` / `BOOST_AUTO_TEST_CASE`

## Common Pitfalls
1. **Lock ordering**: always acquire `cs_main` before other locks
2. **map[key]**: use `.find()`, because reading with `map[key]` inserts
3. **Bare char**: use `uint8_t` or `int8_t`
4. **Include guards**: always use `#ifndef` in headers
5. **Signed/unsigned**: be careful with integer comparisons
6. **Null pointers**: check before logging objects
7. **C-style casts**: use `static_cast<>` instead
8. **Member init**: use member initialization: `m_count{0}`
9. **Uninitialized consensus parameters**: give every field in `Consensus::Params` a default value
10. **Newer-C++ features**: they don't compile under C++14

## Key Files
- `src/Makefile.am`: main build configuration
- `src/Makefile.test.include`: unit test sources
- `src/.clang-format`: C++ formatting rules
- `src/chainparams.cpp`: network parameters (consensus-critical)
- `src/validation.cpp`: main chain validation (`cs_main`)
- `src/net_processing.cpp`: P2P message handling
- `src/spork.cpp`: spork handling
- `src/rpc/server.cpp`: RPC dispatch
- `test/functional/`: functional test suite

## Porting From Dash
- **Bug fixes: look for an upstream fix first.** Before you write your own fix, search Dash Core and then
  Bitcoin Core for one (their current code, merged PRs and `git log -S`). Many bugs in this tree were fixed
  there years ago.
  - Backport the upstream fix with its tests, and name it: `backport: Dash #NNNN` or
    `backport: bitcoin#NNNN`. Say so if it is only a part of it, or if it differs, and why.
  - Review it like new code. Upstream fixes had bugs too, so look for follow-up fixes.
  - Write your own fix only if there is none, or if it doesn't fit this version. Say in the PR what you
    searched for.
  - Fixes that change consensus rules often have an activation upstream. Don't backport them without one.
- **Backports: compare the result with the upstream change, file by file.** Explain every difference in the
  commit message or the PR.
  - A partial backport says so in its title (`backport: partial Dash #NNNN`) and lists the commits, files or
    tests that were left out, and why.
  - Don't leave out upstream tests silently. Port them, or say what they need that this tree doesn't have.
  - If a change needs an earlier upstream PR, backport that one first or explain why it isn't needed.
  - Never remove Dash or GoByte code only to make a change apply.
- Follow Dash, not Bitcoin directly. Dash already contains the Bitcoin backports that matter.
- Keep GoByte's own parts: NeoScrypt, chain parameters, rewards, spork keys, ports and prefixes.
- Dash's fork activation heights belong to Dash's chain. Every fork needs its own GoByte height or
  deployment.
- Put renames (Dash → GoByte) in a separate commit from logic changes.
- **Fixes for 0.16:** a fix that `v16.2.x` needs too is merged into `develop` first, and its PR gets the
  label `backport-candidate-16.2.x`. Before a release, one PR brings the labelled fixes to `v16.2.x`, one
  commit per fix. Urgent security fixes get their own PR at once.

## Branches, Pull Requests and Merging

The rules come from `CONTRIBUTING.md`, `.github/workflows/`, `contrib/devtools/github-merge.py` and
`doc/release-process.md`.

### Branches
- `master`: released code only. It only ever moves by **fast-forward** to a release. Never open a PR
  into `master` (`prevent-master-pr.yml` fails it).
- `develop`: the default branch and the target of all PRs (17.x work).
- `v16.2.x`: 0.16 maintenance on upstream.
- Remotes: `upstream` (gobytecoin/gobyte) is the official repository. Nothing is pushed to it except
  the merge commits that `contrib/devtools/github-merge.py` creates. `origin` is the contributor's
  fork, where PR branches live.

### Working on a change
1. Update `develop` from `upstream/develop` (`git pull --ff-only`).
2. Create a topic branch from it (`fix/...`, `feat/...`, `docs/...`), one focused change per branch.
3. Push the branch to `origin` and open a PR into gobytecoin `develop`.
4. Rebase a PR only when it conflicts. Once review has started, rebase onto the same base commit, so
   reviewers can compare with `git range-diff`.

### Pull requests
- The title follows Conventional Commits with the types and scopes allowed in
  `.github/workflows/semantic-pull-request.yml` (for example `fix(net): ...`, `backport: Dash #NNNN`).
  `!` marks a breaking change.
- Fill in `.github/PULL_REQUEST_TEMPLATE.md`. Explain why, and how the change was tested.
- Never put `@` mentions in commit messages or PR descriptions.
- Prefix with `[WIP]` if the PR is not ready to merge.
- `develop` requires one approving review, verified (signed) commits and merge commits only. A push
  dismisses earlier approvals.
- Consensus-critical changes need a much higher review bar.

### Merging (maintainers)
- A PR is merged with a **`--no-ff`, GPG-signed merge commit** titled `Merge #N: <title>`, made with
  `contrib/devtools/github-merge.py`. The script builds the merge locally, shows the diff, runs the
  configured test command, signs and pushes.
- Code changes go only in non-merge commits. A merge commit never contains extra edits.
- Merging into `develop` happens **only** through `github-merge.py`. Never use direct pushes, GitHub's
  merge button, or squash or rebase merges.
- `merge-check.yml` checks after every push to `develop` that `master` can still fast-forward to it.
- `label-merge-conflicts.yml` puts the "needs rebase" label on PRs that conflict with their base branch.
- After a release, `master` is fast-forwarded to the release commit and then merged back into
  `develop`, so the next fast-forward works.

### Commits
- Use Conventional Commits: `feat(rpc): description`, `fix(log): description`
- Backports: `backport: Dash #NNNN`
- Commit messages: a subject of 50 characters or fewer, a blank line, then a detailed body
- Each commit must build and pass the tests on its own
- Don't mix formatting or code moves with code changes, and don't submit style-only changes
- Reference issues with `refs #1234` or `fixes #4321`
- Squash fixup commits before review
- A consensus change must state its activation height or deployment
- Commit, push or open PRs only when asked, and never rewrite published history
