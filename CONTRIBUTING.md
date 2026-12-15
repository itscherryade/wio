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

CodeQL scans the Windows, POSIX and upstream Linux builds. The required package check verifies every native test, scanner job and distribution checksum. Publishing uses the same verified artifact.

## Publish a release

The repository owner opens [CI and release](https://github.com/itscherryade/wio/actions/workflows/ci.yml) and selects **Run workflow** on main. Leave the tag blank for test artifacts only. For a release, enter an unused tag such as `v0.2.0-preview.1` for a prerelease or `v0.1.0` for a stable release.

Check the revision, curl installation tests and hashes. Select **Review deployments** for **release-approval** to authorize publication. The job refuses to publish if main moved during review. Run it again on the new revision in that case.

## Upstream compatibility

The Meson target retains the original command set, device selection and hex output. Use `Ctrl-T ?` for the command list. Includes resolve within the configuration directory, TTY paths under `/dev/` and serial logs use regular files owned by the current user with mode 0600. Native wio builds use the Windows or CMake entry point instead.

In Meson profiles, `exclude-devices`, `exclude-drivers` and `exclude-tids` are independent filters. Use `rs-485-config` for line settings. Enabling timestamps preserves the inherited format unless the profile specifies `timestamp-format`.
