# Security policy

## Report a vulnerability privately

Use [Report a vulnerability](https://github.com/itscherryade/wio/security/advisories/new) while signed in to GitHub. If the form is unavailable, open a public issue requesting a private contact channel. Keep technical details out of the public issue.

Include the affected commit (see the installed REVISION file), operating system and version, how you installed wio, a minimal reproduction using test data, expected behavior and impact. Remove credentials, device identifiers, private addresses and unrelated serial traffic. Coordinate disclosure with the maintainers before publishing details.

## Supported builds

Security fixes target the latest main branch. Development builds and older snapshots have no separate maintenance track. This project does not currently provide signed releases. For published builds, use GitHub Releases and compare the hashes with SHA256SUMS.txt. For development builds, use a successful main run from this repository and compare the Windows build archive hash against the run summary. A checksum alone cannot establish publisher identity.

## Use wio safely

- Connect only to devices and endpoints you trust. Serial and TCP output can include terminal control sequences.
- A TCP listener gives connected clients read and write access. Use a loopback address such as inet:127.0.0.1:5000 for local work. Preview 2 uses raw TCP. Protocol v2 uses plaintext by default. Use --tls on both endpoints outside trusted loopback sessions. Plaintext exposes session names and all serial traffic without authentication. Version 0.1.0 and encrypted v2 sessions use TLS 1.3 with an ephemeral key exchange and a shared 256-bit key. Keep the key private and outside the repository. Every key holder can impersonate another endpoint. Rotate it if access changes.
- Run as a standard user. Opening a port can assert DTR and RTS and reset a device.
- Review configuration, scripts and dependency changes before merging. Keep CI tokens read-only except for explicitly scoped analysis uploads. Keep secrets out of builds that run contributor code.

## Review a pull request

All changes to main require a pull request, passing CodeQL, MSVC analysis and cross-platform packaging checks, and resolved discussions. Direct pushes, force pushes and deletion are blocked for administrators too.

Anyone can leave a review. Only users with write access can merge. Currently @itscherryade is the sole maintainer. A separate approving review is not required, so the maintainer can merge their own pull requests. Release publication has its own approval step.
