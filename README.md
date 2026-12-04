# pspfetch

A [neofetch](https://github.com/dylanaraps/neofetch)/[fastfetch](https://github.com/fastfetch-cli/fastfetch)-style system info screen for the PSP.

```
 ________________________     user@PSP-3000
/      .------------.    \    -------------
|  ^   |            | /\ |    OS: PSP System Software 6.61
| < >  |    PSP     |[] O|    Host: PSP-3000 (04g)
|  v   |            | X  |    Uptime: 0h 12m 5s
| (o)  '------------'    |    CPU: Allegrex MIPS32 @ 333 MHz
\________________________/    GPU: Graphics Engine @ 166 MHz
                              Display: 480x272 LCD
                              Memory: 23.3 MiB free (64 MiB total)
                              Disk (ms0): 3.1 / 7.4 GiB (41%)
                              Battery: 87% [AC] charging
                              Power: 4.12 V  31 C
                              WLAN: switch on
                              MAC: 00:1D:D9:XX:XX:XX
                              Time: 2026-12-04 23:24:22
```

The output above is illustrative. Actual values depend on the device.

## Features

- Nickname, PSP model and generation (01g–11g).
- Firmware version, uptime, CPU and bus clock.
- Free user RAM, memory stick capacity and usage.
- Battery: percentage, AC/charging state, voltage, temperature, time left.
- WLAN switch state, MAC address, date and time.
- Refreshes every second. Exit with **X** or **HOME**.

## Requirements

- A PSP running a CFW or HEN (PRO-C, ARK-4/ARK-5, LME). The EBOOT is unsigned, so official firmware refuses to run it.
- The model is read with `kuKernelGetModel()` from the CFW's KUBridge.

## Install

1. Download `pspfetch-vX.Y.Z.zip` from [Releases](https://github.com/hiiruki/pspfetch/releases).
2. Connect the PSP over USB and open **Settings → USB Connection**.
3. Extract the zip to the root of the memory stick. You should end up with `ms0:/PSP/GAME/pspfetch/EBOOT.PBP`.
4. Disconnect USB and open **Game → Memory Stick → pspfetch**.

PSP go: copy to `ef0:/PSP/GAME/pspfetch/` (internal storage) or to an M2 memory stick.

## Build

Requires the [pspdev](https://github.com/pspdev/pspdev) toolchain and CMake.

```bash
export PSPDEV=~/pspdev PATH=$PSPDEV/bin:$PATH
psp-cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The output is `build/EBOOT.PBP`. For a quick test, open it in [PPSSPP](https://www.ppsspp.org).

macOS (Apple Silicon): use the prebuilt `pspdev-macos-latest-arm64.tar.gz` release and install its dependencies:

```bash
brew install cmake gmp libmpc libusb mpfr zstd
```

Or use Docker:

```bash
docker run --rm -v "$PWD":/src -w /src pspdev/pspdev:latest \
  sh -c 'psp-cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build'
```

## Limitations

- User-mode APIs only. Motherboard model (TA-0xx), CFW version and battery serial are not shown yet.
- PPSSPP does not show battery voltage, because it does not implement `scePowerGetBatteryVolt`.

## Releases and versioning

Versions follow [Semantic Versioning](https://semver.org). Commit messages follow [Conventional Commits](https://www.conventionalcommits.org):

| Commit | Version bump |
|--------|--------------|
| `fix: ...` | patch (0.1.0 → 0.1.1) |
| `feat: ...` | minor (0.1.0 → 0.2.0) |
| `feat!: ...` or a `BREAKING CHANGE:` footer | major (minor while still 0.x) |
| `docs:`, `ci:`, `build:`, `chore:`, `refactor:` | no release |

GitHub Actions automates the flow ([`build.yml`](.github/workflows/build.yml)):

1. Every push and PR builds `EBOOT.PBP` and stores it as an artifact.
2. A push to `main` opens or updates a release PR from [release-please](https://github.com/googleapis/release-please). The PR bumps `version.txt` and writes `CHANGELOG.md`.
3. Merging the release PR creates the `vX.Y.Z` tag and a GitHub Release. A ready-to-copy zip is uploaded to that release.

`version.txt` is the single source of the version. CMake reads it into `PARAM.SFO`, the module info and the on-screen footer.
