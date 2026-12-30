# WinEx — Windows 11 File Explorer for Linux (Omarchy / Hyprland)

Native **C++20 + Qt 6 Quick (QML)** file manager modeled after **Windows 11 24H2/25H2 File Explorer** (Fluent Design 2), engineered for high-FPS Wayland performance on **Omarchy (Arch Linux / Hyprland)** and testable directly on Windows via **WSL2 / WSLg**.

## Screenshot

![WinEx This PC view](docs/screenshots/this-pc.png)

## Features
- **Windows 11 Fluent 2 Shell:** Rounded top-merged **Tabs** (`Ctrl+T`, `Ctrl+W`, `Ctrl+Tab`), **Navigation + Clickable Breadcrumb Address Bar** (`Alt+D` / `Ctrl+L`), **Command Bar**, **Navigation Pane** (Home, Recycle Bin, Quick Access pins, This PC, Drives with Windows 11 capacity bars), toggleable **Details Pane**, and **Status Bar** with quick view switchers.
- **High-Performance Native Core:** Virtualized `ListView`/`GridView`, async `QThreadPool` directory scanner, async scaled image & embedded-cover video thumbnails (`ffmpegthumbnailer -m`) with LRU memory + disk cache, debounced `inotify` watcher.
- **Complete Core Explorer Operations:**
  - Windows `StrCmpLogicalW`-compatible **Natural Sort** + independent **Sort By** and collapsible **Group By**.
  - Cut / Copy / Paste with Wayland/XDG `text/uri-list` + GNOME/KDE clipboard interoperability.
  - Async Copy / Move / Trash / Permanent Delete with **Transfer Progress Dialog** (speed, ETA, Pause/Resume, Cancel) and **Conflict Resolution** (Replace / Skip / Keep Both / Apply to all).
  - FreeDesktop.org **Recycle Bin** (`~/.local/share/Trash`) with Restore & Empty.
  - **Undo / Redo stack** (`Ctrl+Z` / `Ctrl+Y`) for Rename, Move, Copy, New Folder, New File, and Trash.
  - Inline `F2` rename (auto-selects filename without extension), marquee selection, drag & drop, Windows 11 context menu, recursive background search (`ext:` / `kind:` / wildcard support), Properties dialog (recursive folder size + `chmod`), and SQLite per-folder view persistence.
- **Dark, Light & Mica Glass (Hyprland):** Adapts cleanly to Omarchy/Hyprland compositor blur.

## Build & Run on Omarchy (Arch Linux)
```bash
git clone https://github.com/adamfairus/winex.git
cd winex
chmod +x packaging/omarchy/install-omarchy.sh
./packaging/omarchy/install-omarchy.sh
winex
```

## Build & Test in WSL2 Ubuntu (WSLg)
```bash
git clone https://github.com/adamfairus/winex.git winex
cmake -S winex -B ~/build/winex -G Ninja -DBUILD_TESTING=ON
cmake --build ~/build/winex -j$(nproc)
ctest --test-dir ~/build/winex --output-on-failure
~/build/winex/winex
```

## License
MIT — see [LICENSE](LICENSE).
