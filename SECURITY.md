# Security policy

## Report a vulnerability privately

Use [Report a vulnerability](https://github.com/itscherryade/wio/security/advisories/new) while signed in to GitHub. If the form is unavailable, open a public issue requesting a private contact channel. Keep technical details out of the public issue.

Include the affected commit (see the installed REVISION file), Windows version, how you installed wio, a minimal reproduction using test data, expected behavior and impact. Remove credentials, device identifiers, private addresses and unrelated serial traffic. Coordinate disclosure with the maintainers before publishing details.

## Supported builds

Security fixes target the latest main branch. Development builds and older snapshots have no separate maintenance track. This project does not currently provide signed releases. For development builds, use a successful main run from this repository and compare the installer hash against the run summary. A checksum alone cannot establish publisher identity.

## Use wio safely

- Connect only to devices and endpoints you trust. Serial and TCP output can include terminal control sequences.
- A TCP listener gives connected clients read and write access. Use a loopback address such as inet:127.0.0.1:5000 for local work. Avoid exposing unauthenticated raw TCP to untrusted networks.
- Run as a standard user. Opening a port can assert DTR and RTS and reset a device.
- Review configuration, scripts and dependency changes before merging. Keep CI tokens read-only except for explicitly scoped analysis uploads. Keep secrets out of builds that run contributor code.

## Review a pull request

All changes to main require a pull request. Only @itscherryade may authorize a merge. After reviewing the diff and checks, the owner opens the **Owner review** run and selects **Review deployments** for **owner-approval**. This records permission for that revision, including for an owner-authored PR. The job runs no contributor code and deploys nothing. New commits need fresh approval.

### Check a change before approving it

1. Open the pull request and review **Files changed** and the latest commit ID. Confirm that the Windows build and installer checks passed.
2. In **Checks**, open **Owner review** and follow the link to the workflow run. Confirm the revision matches the PR.
3. Select **Review deployments**, select **owner-approval**, and approve or reject the revision. An ordinary review or comment cannot satisfy this gate.

The CODEOWNERS file routes review requests to @itscherryade. The protected environment enforces the personal decision even for PRs opened by the owner. Direct pushes, force pushes and deletion of main are blocked for administrators too.
