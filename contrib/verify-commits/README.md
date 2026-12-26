Tooling for verification of PGP signed commits
----------------------------------------------

This is an incomplete work in progress, but currently includes a pre-push hook
script (`pre-push-hook.sh`) for maintainers to ensure that their own commits
are PGP signed (nearly always merge commits), as well as a Python 3 script to verify
commits against a trusted keys list.


Using verify-commits.py safely
------------------------------

Remember that you can't use an untrusted script to verify itself. This means
that checking out code, then running `verify-commits.py` against `HEAD` is
_not_ safe, because the version of `verify-commits.py` that you just ran could
be backdoored. Instead, you need to use a trusted version of verify-commits
prior to checkout to make sure you're checking out only code signed by trusted
keys:

 ```sh
 git fetch upstream && \
 ./contrib/verify-commits/verify-commits.py upstream/develop && \
 git checkout upstream/develop
 ```

Note that the above isn't a good UI/UX yet, and needs significant improvements
to make it more convenient and reduce the chance of errors; pull-reqs
improving this process would be much appreciated.

Unless `--clean-merge 0` is specified, `verify-commits.py` will attempt to verify that
each merge commit applies cleanly (with some exceptions). This requires using at least
git v2.38.0.

The `Verify Commits` workflow runs the script after every push to `develop`. It reports
a problem but never blocks a push. Only merges made with `contrib/devtools/github-merge.py`
by a key in `trusted-keys` pass: merges made with GitHub's merge button are signed by
GitHub and fail. The 0.16 branch (`v16.2.x`) doesn't contain the trusted root, so the
script refuses to verify it.

Configuration files
-------------------

* `trusted-git-root`: This file should contain a single git commit hash which is the first unsigned git commit (hence it is the "root of trust").
* `trusted-sha512-root-commit`: This file should contain a single git commit hash which is the first commit without a SHA512 root commitment.
* `trusted-keys`: This file should contain a \n-delimited list of all PGP fingerprints of authorized commit signers (primary, not subkeys).
* `allow-revsig-commits`: This file should contain a \n-delimited list of git commit hashes. See next section for more info.

Trusted keys
------------
Each maintainer can have several keys, for example one for each computer. To add one,
add its primary fingerprint to `trusted-keys` in a pull request and add the public key
to the maintainer's GitHub account:

| Maintainer | Fingerprint |
|---|---|
| d0wn3d | `01ECD1FB57B9C3DA4F2DCEC11168C9618EED4335` |
| d0wn3d | `95C02978C08948A3D581891C7FE877E647A94113` |
| erfan007p | `5E36D7B24CACD76C7D8A6B44D34458DB363D09AA` |
| GoByteDev | `FCE3249F3C800B67DA6D51D605B27874973306C2` |

To check signatures, import the public keys from GitHub. The script accepts only the
fingerprints in `trusted-keys`, so other keys in your keyring do no harm:

```sh
for user in d0wn3d erfan007p GoByteDev; do curl -fsSL "https://github.com/$user.gpg" | gpg --import; done
```

Key expiry/revocation
---------------------

When a key (or subkey) which has signed old commits expires or is revoked,
verify-commits will start failing to verify all commits which were signed by
said key. In order to avoid bumping the root-of-trust `trusted-git-root`
file, individual commits which were signed by such a key can be added to the
`allow-revsig-commits` file. That way, the PGP signatures are still verified
but no new commits can be signed by any expired/revoked key. To easily build a
list of commits which need to be added, verify-commits.py can be edited to test
each commit with BITCOIN_VERIFY_COMMITS_ALLOW_REVSIG set to both 1 and 0, and
those which need it set to 1 printed.
