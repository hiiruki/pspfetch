# pspfetch

A [neofetch](https://github.com/dylanaraps/neofetch)/[fastfetch](https://github.com/fastfetch-cli/fastfetch)-style system info screen for the PSP.

![pspfetch running in PPSSPP](docs/screenshot.png)

Captured with pspfetch's own screenshot button in a PPSSPP development build, which emulates a PSP-2000 running ARK.

![pspfetch running on a real PSP-3000](docs/screenshot-psp3006.png)

The same screenshot button on a real PSP-3006 (04g) with 6.61 PRO-C. On this unit the Board line reads `n/a` and the battery temperature is wrong (3768 C); both are known issues still being fixed.

## Features

- Nickname, PSP model and generation (01g–11g).
- **Board:** motherboard (TA-079 … TA-097) from the Tachyon, Baryon and Pommel chip versions.
- **CFW:** PRO-x, ARK-4/ARK-5 with version, or ME/LME.
- Firmware version, uptime, CPU and bus clock.
- Free user RAM, memory stick capacity and usage.
- **Packages:** PSP and PS1 EBOOTs in `ms0:/PSP/GAME`, ISO/CSO/ZSO/JSO/DAX images in `ms0:/ISO` (one level of category folders included).
- **Plugins:** enabled and total entries from ARK's `SEPLUGINS/plugins.txt`, or PRO's `vsh.txt`/`game.txt`/`pops.txt`.
- Battery: percentage, AC/charging state, voltage, temperature, time left.
- **Capacity:** remaining and full-charge mAh, with health relative to the stock pack (or a 2200 mAh extended pack).
- WLAN switch state, MAC address, date and time.
- **WiFi:** saved network profiles with their security type (the PSP supports open, WEP and WPA/WPA2-PSK only).
- **XMB entry:** game list icon, a description panel and a background, shown when pspfetch is highlighted in **Game → Memory Stick**.

## Controls

| Button | Action |
|--------|--------|
| □ | Save a screenshot to `ms0:/PICTURE/pspfetch_<date>_<time>.bmp` (viewable in the XMB Photo app) |
| X / HOME | Exit |

The screen refreshes every second.

## Requirements

- A PSP running a CFW or HEN (PRO-C, ARK-4/ARK-5, LME). The EBOOT is unsigned, so official firmware refuses to run it.
- The model is read with `kuKernelGetModel()` from the CFW's KUBridge. The motherboard is read by running the sysreg/syscon driver functions through the CFW's `sctrlHENFindFunction()` and `kuKernelCall()`, so no extra kernel module is needed.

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

The XMB images (`assets/ICON0.PNG`, `PIC0.PNG`, `PIC1.PNG`) are drawn with the PSP debug font by `assets/make_assets.py`. After changing the description text, regenerate them with `python3 assets/make_assets.py assets` (requires Pillow).

For hardware bug reports there is a diagnostics build. It shows the raw kernel-call and battery readings under the logo and writes them to `ms0:/pspfetch_debug.txt`:

```bash
psp-cmake -B build-debug -DCMAKE_BUILD_TYPE=Release -DPSPFETCH_DEBUG=ON
cmake --build build-debug
```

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

- Battery serial is not shown yet.
- CFW names come from each CFW's `sctrlHENGetVersion()` value (PRO `0x1001`+, ME/LME `0x1000`, ARK its minor version). Infinity is reported as the CFW it boots (e.g. PRO-C).
- The motherboard table follows [iplsdk](https://github.com/DaveeFTW/iplsdk). Boards that report identical chip versions (TA-088v1/v2, TA-096/097) cannot be told apart. Unknown combinations are shown raw (`T… B… P…`).
- Only `ms0:` is scanned for packages and plugins, so PSP go internal storage (`ef0:`) is not counted.
- WiFi security codes 0–3 map to open/WEP-64/WEP-128/WPA. Other codes are shown raw (`type N`) until they are mapped on hardware.
- PPSSPP does not implement `scePowerGetBatteryVolt` or the battery capacity calls, so voltage and the Capacity line are hidden there.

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
