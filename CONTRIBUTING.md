# Working on wio

## Build from source

Install Visual Studio 2022 Build Tools with **Desktop development with C++** including CMake tools, Ninja and a Windows SDK. The first build downloads checksum-pinned Mbed TLS 3.6.8 and builds it statically under GPL-2.0-or-later. The distributed source ZIP includes the matching dependency archive for offline builds. In PowerShell at the repository root, run

```powershell
.\build.ps1 -Test
.\wio.exe --list
.\wio.exe COM12
```

The test suite checks configuration, argument handling and binary transfers over a duplex named pipe, plus IPv4 and IPv6 loopback transfers. To verify a physical loopback adapter, leave echo off and confirm each typed character returns once. Disconnect and reconnect the adapter to check recovery. Hardware flow control and modem lines require a compatible peer.

Run `.\package.ps1` from a Git checkout to build and test the committed HEAD. The local ZIP under build includes the executable, notices, commit ID and matching source.zip. The script does not publish anything.

## Static analysis

Run `.\build.ps1 -Analyze -Test` to scan the native Windows sources with MSVC. GitHub Actions runs this on pull requests, pushes to main and weekly. Project warnings fail the build. Download the `wio-msvc-analysis` SARIF artifact from the workflow run within 14 days.

CodeQL checks both the Windows and upstream Linux builds on public repositories. For a private repository with GitHub Code Security enabled, set the Actions variable `CODE_SECURITY_ENABLED` to `true` to run it too.

## Publish a Windows build

The repository owner opens [Windows packages](https://github.com/itscherryade/wio/actions/workflows/windows-package.yml) and selects **Run workflow** on main. Leave the tag blank for test artifacts only. For a release, enter an unused tag such as `v0.2.0-preview.1` for a prerelease or `v0.1.0` for a stable release.

Check the revision, installer tests and hashes. Select **Review deployments** for **release-approval** to authorize publication. The job refuses to publish if main moved during review. Run it again on the new revision in that case.
