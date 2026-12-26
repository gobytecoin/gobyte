# Security Policy

## Supported Versions

| Version                 | Supported          |
| ----------------------- | ------------------ |
| 0.16.2.x                | :white_check_mark: |
| 0.16.1.x and older      | :x:                |

Security fixes go into the newest 0.16.2.x release, so please run that one. Version 0.17 is in
development on the `develop` branch and not released yet. Problems in it can be reported in the
same way.

## Reporting a Vulnerability

Please don't open a public issue or pull request for a security problem.

The preferred way is GitHub's
[**Report a vulnerability**](https://github.com/gobytecoin/gobyte/security/advisories/new) button on
this repository's Security tab. Only the maintainers can read these reports.

Otherwise, send an email to security@gobyte.network (not for support).

If you encrypt the email, please encrypt it to all of these keys, so that any of us can read it:

| Name | Fingerprint |
|------|-------------|
| sirbond | 5E36 D7B2 4CAC D76C 7D8A 6B44 D344 58DB 363D 09AA |
| D0WN3D | 95C0 2978 C089 48A3 D581 891C 7FE8 77E6 47A9 4113 |
| D0WN3D | 01EC D1FB 57B9 C3DA 4F2D CEC1 1168 C961 8EED 4335 |

You can import the keys from the maintainers' GitHub accounts and compare the fingerprints with the
list above:

```sh
curl -fsSL https://github.com/erfan007p.gpg | gpg --import
curl -fsSL https://github.com/d0wn3d.gpg | gpg --import
gpg --fingerprint
```
