# WinEx Design Reference

WinEx is a native Linux file manager modeled after Windows 11 File Explorer (Fluent Design 2), built with **C++20 + Qt 6 Quick (QML)** for Omarchy (Arch Linux / Hyprland).

## Visual Tokens (Fluent 2)

| Element | Size / Height | Dark Surface | Light Surface |
| :--- | :--- | :--- | :--- |
| Tab Bar (Mica Alt) | `40px` | `#1C1C1C` | `#E8E8E8` |
| Navigation & Address Bar | `44px` | `#2C2C2C` | `#F9F9F9` |
| Command Bar | `46px` | `#242424` | `#F4F4F4` |
| Navigation Pane | `220px` (resizable) | `#1E1E1E` | `#F0F0F0` |
| Content Viewport | Fill | `#191919` | `#FFFFFF` |
| Details Row | `32px` (`26px` compact) | Hover `rgba(255,255,255,0.065)` / Selected `0.095` + `#60CDFF` 3px pill | Hover `rgba(0,0,0,0.045)` / Selected `#0067C0` 10% |
| Status Bar | `26px` | `#1E1E1E` | `#F3F3F3` |
| Accent / Low-Space Drive Bar | — | `#60CDFF` / `#FF5C5C` (`>=90%`) | `#0067C0` / `#D13438` (`>=90%`) |

## Keyboard Shortcuts

- **Tabs:** `Ctrl+T` (new tab), `Ctrl+W` (close tab), `Ctrl+Tab` / `Ctrl+Shift+Tab` (switch tab)
- **Navigation:** `Alt+Left` (Back), `Alt+Right` (Forward), `Alt+Up` (Parent), `Alt+D` / `Ctrl+L` (Address Bar), `Ctrl+F` / `F3` (Search), `F5` (Refresh)
- **File Operations:** `Ctrl+Shift+N` (New Folder), `F2` (Inline Rename, selects basename), `Ctrl+C/X/V` (Copy/Cut/Paste), `Ctrl+Z/Y` (Undo/Redo), `Delete` (Recycle Bin), `Shift+Delete` (Permanent Delete), `Alt+Enter` (Properties), `Ctrl+A` (Select All)

## Architecture Map

| Subsystem | Location | Responsibility |
| :--- | :--- | :--- |
| Core utilities | `src/core/` | Natural sort, settings persistence (SQLite), undo stack |
| Filesystem operations | `src/fs/` | Async directory loader, copy/move/trash, archive, MTP/drive monitor, search |
| Media | `src/media/` | Async thumbnails + LRU/disk cache, ExifTool metadata loader |
| Models | `src/models/` | Virtualized file list model, tabs + per-folder view state |
| Platform bridge | `src/platform/` | Clipboard, file properties, metadata write, open-with, permissions |
| UI | `src/qml/` | Fluent shell, icon/details views, dialogs, theme tokens |
| Tests | `tests/` | Qt Test regression suite (natural sort, file ops, settings/search, drive monitor) |
