# hdslave Necronomicon — macOS (and Windows) Desktop CLAP Plug-in

**Desktop 0.1.8** · Mac [CLAP](https://github.com/hdslave/hdslave-Necronomicon-Synth/releases/download/desktop-v0.1.8/Necronomicon-0.1.8-macOS-universal-CLAP.zip) · Windows [CLAP](https://github.com/hdslave/hdslave-Necronomicon-Synth/releases/download/desktop-v0.1.8/Necronomicon-0.1.8-Windows-x64-CLAP.zip)

Separate desktop CLAP build of **hdslave Necronomicon** for **FL Studio** (2024+) and any other CLAP host on macOS (Apple Silicon / Intel) and Windows (x64).

![Necronomicon oscillators, dividers and rhythm wheels during playback](assets/desktop-preview.webp)

- **Multi-Screen MPC Dashboard:** displays all of hdslave Necronomicon's native MPC screens simultaneously on one resizable Retina/HiDPI panel (with the hardware `K1`–`K3` footer panels removed) and direct mouse, trackpad, and touch control over every parameter, plot, sequencer, and pad.
- **Standalone from the MPC Sample build:** this directory is completely separate from the MPC Sample build in the repository root (`../src`, `../build.sh`). GitHub releases remain MPC Sample-only for now while the desktop builds are being finalized.

## hdslave plug-in license

You may use these plug-ins to make, perform, record and sell music, including paid client work, without royalties or credit to hdslave. You may share complete, unchanged official releases for free with their notices intact. Selling the software, including it in a paid product or subscription, or distributing a modified version requires prior written permission from hdslave. Third-party components keep their own licenses. [Full plug-in license](../LICENSE.txt).

## Build & Install (macOS)

Requires Xcode Command Line Tools and CMake 3.20+ (Ninja optional):

```bash
cd mac-clap
./build-macos.sh
./install-macos.sh
```

`install-macos.sh` builds, ad-hoc signs, tests, and installs `Necronomicon.clap` to `/Library/Audio/Plug-Ins/CLAP/` (pass `--user` to install to `~/Library/Audio/Plug-Ins/CLAP/`). Quit and reopen FL Studio after reinstalling so macOS reloads the updated bundle.

## Build (Windows x64)

```powershell
cd mac-clap
.\build-windows.ps1
```

Copy `build\windows\clap\Release\Necronomicon.clap` to `C:\Program Files\Common Files\CLAP\`.
