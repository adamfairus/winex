# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [0.1.0] - 2026-12-30

### Added
- Native C++20 + Qt 6 Quick Windows 11-style file manager shell: tabs, breadcrumb address bar, command bar, navigation pane, details pane, status bar, dark/light and Hyprland Mica glass.
- Virtualized icon and details views with async directory loading, natural sort, grouping, drag and drop, marquee selection, inline rename, and recursive search.
- Async copy/move/trash/permanent delete with progress, pause/resume/cancel, conflict resolution, FreeDesktop Recycle Bin, and undo/redo stack.
- Archive create/extract (ZIP/7z/RAR), drive and MTP mount/eject support, thumbnail cache, ExifTool metadata reading/writing, and SQLite per-folder view persistence.
- Omarchy packaging script, Arch PKGBUILD, desktop entry, and app icon.
- Qt Test regression suite and GitHub Actions CI (Arch container build, test, QML lint, headless smoke, ASan/UBSan job).
- Regression fixes: ExifTool tag replacement no longer duplicates keywords; new folder/file auto-enters inline rename; larger rename editor overlay in icon views.

[Unreleased]: https://github.com/adamfairus/winex/compare/v0.1.0...HEAD
[0.1.0]: https://github.com/adamfairus/winex/releases/tag/v0.1.0
