# WinEx — Windows 11-inspired File Manager for Linux

[![CI](https://github.com/adamfairus/winex/actions/workflows/ci.yml/badge.svg)](https://github.com/adamfairus/winex/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

Native **C++20 + Qt 6 Quick (QML)** file manager inspired by **Windows 11 File Explorer** (Fluent Design 2), built for high-FPS Wayland performance on **Omarchy (Arch Linux / Hyprland)**.

![WinEx This PC view](docs/screenshots/this-pc.png)

## Features

- **Fluent 2 shell:** rounded top-merged tabs, clickable breadcrumb address bar, command bar, navigation pane (Home, Quick Access pins, This PC, drives with capacity bars), toggleable details pane, status bar, dark/light + Hyprland Mica glass.
- **Fast native core:** virtualized `ListView`/`GridView`, async `QThreadPool` directory scanner, async image + embedded-cover video thumbnails (`ffmpegthumbnailer`) with LRU memory + disk cache, debounced `inotify` watcher.
- **Explorer operations:** Windows-compatible natural sort, independent Sort By / collapsible Group By, cut/copy/paste with Wayland/XDG clipboard + GNOME/KDE interop, async copy/move/trash/delete with progress + pause/resume/cancel and conflict resolution, FreeDesktop Recycle Bin, undo/redo stack, inline `F2` rename, marquee selection, drag & drop, recursive search (`ext:`, `kind:`, wildcards), Properties dialog, SQLite per-folder view persistence.
- **Media metadata:** read/write tags, title, artist, comments via ExifTool; image/video/audio metadata columns.
- **Archives & drives:** create/extract ZIP/7z/RAR, MTP phone mount/eject, removable drives, NTFS Hidden attribute.

## Requirements

- Linux desktop with Qt **6.5+** (`Core`, `Gui`, `Qml`, `Quick`, `QuickControls2`, `Sql`, `Concurrent`)
- C++20 compiler, CMake 3.22+, Ninja (recommended)
- Runtime tools: `ffmpegthumbnailer`, `ffmpeg`, `perl-image-exiftool` (`libimage-exiftool-perl` on Debian/Ubuntu)
- Optional: `zip`, `unzip`, `p7zip`, `udisks2`, `gio`

### Arch Linux / Omarchy

```bash
sudo pacman -S --needed cmake ninja qt6-base qt6-declarative qt6-wayland qt6-svg \
  ffmpeg ffmpegthumbnailer perl-image-exiftool zip unzip p7zip udisks2
```

## Build & Run

### Omarchy (Arch Linux)

```bash
git clone https://github.com/adamfairus/winex.git
cd winex
chmod +x packaging/omarchy/install-omarchy.sh
./packaging/omarchy/install-omarchy.sh
winex
```

The script installs to `~/.local/bin/winex` and adds the desktop entry + icon. Set as default file manager:

```bash
xdg-mime default winex.desktop inode/directory
```

### Manual build (any distro with Qt 6.5+)

```bash
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build-release -j"$(nproc)"
ctest --test-dir build-release --output-on-failure
./build-release/winex
```

### WSL2 / WSLg

Qt 6.5+ is required (Ubuntu 24.04's apt Qt 6.4 is too old; use a Qt 6.5+ toolchain such as Arch WSL or Qt online installer).

```bash
cmake -S winex -B ~/build/winex -G Ninja -DBUILD_TESTING=ON
cmake --build ~/build/winex -j"$(nproc)"
ctest --test-dir ~/build/winex --output-on-failure
~/build/winex/winex
```

## Packaging

- `packaging/omarchy/install-omarchy.sh` — build, test, install to `~/.local`
- `packaging/omarchy/PKGBUILD` — Arch package recipe
- `packaging/omarchy/hyprland-mica.conf` — optional Hyprland opacity/blur rule

## Known Limitations

- Primary target is Omarchy / Hyprland Wayland; other desktop environments are untested.
- GUI interaction tests and live MTP hardware tests are limited; automated coverage focuses on core filesystem/model logic.
- Windows-specific features (Shell namespace extensions, WebDAV, indexed search) are not implemented.
- Qt 6.5+ is required; distro packages with older Qt need an external Qt toolchain.

## Contributing

Issues and pull requests are welcome. Run `ctest --test-dir build-release --output-on-failure` and `cmake --build build-release --target winex_qmllint` before submitting.

## Disclaimer

WinEx is an independent project and is **not affiliated with, endorsed by, or sponsored by Microsoft Corporation**. "Windows 11" and "File Explorer" are referenced only to describe visual/behavioral inspiration; Windows and Microsoft are trademarks of Microsoft Corporation.

## License

MIT — see [LICENSE](LICENSE).
