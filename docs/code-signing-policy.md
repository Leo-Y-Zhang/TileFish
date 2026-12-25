# Code signing policy

**Not in force:** the application to SignPath Foundation was turned down in December 2026, and the downloads are
unsigned (see `docs/windows.md`). The policy below is kept for a later application and takes effect once the Windows
releases are signed.

Free code signing would then be provided by [SignPath.io](https://about.signpath.io), with a certificate by
[SignPath Foundation](https://signpath.org).

## What is signed

Only `tilefish.exe` in the Windows release download, built from this repository's source
by `.github/workflows/release.yml` on GitHub-hosted runners. Nothing built elsewhere,
and no third-party program, is signed under this policy.

## Team roles

- **Committers and reviewers:** the people with write access to this repository.
- **Approvers:** the repository owner. Every signing request is approved by hand in
  SignPath before a release is signed.

## Privacy

Tilefish does not send any information to other networked systems, and the program makes
no network access at all. Word lists it does not include are files the user supplies.
