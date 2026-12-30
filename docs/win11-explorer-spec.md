# Windows 11 File Explorer Reference Specification (REA-Assisted)

Dokumen ini merangkum temuan inspeksi statis menggunakan **REA (`rea-agents` v6.10.1)** terhadap instalasi lokal **Windows 11 25H2 (Build 26200.9974)** serta pemetaannya ke arsitektur native **WinEx (C++20 + Qt 6 Quick)** untuk Linux / Omarchy (Hyprland).

## 1. Bukti Inspeksi REA (2026-11-28)

1. **`C:\Windows\SystemApps\Microsoft.Windows.FileExplorer_cw5n1h2txyewy`** (`docs/rea-fileexplorer-app.json`)
   - 48 file terinspeksi: `FileExplorer.exe`, `AppxManifest.xml`, `resources.pri`, `Assets/BitMDL2.ttf`, serta aset multi-scale (`100% / 200% / 400%`) untuk folder & tile.
2. **`C:\Windows\System32\Windows.UI.FileExplorer.dll`** (`docs/rea-winui-explorer-imports.json`)
   - Arsitektur: `amd64`, `imphash`: `c08ddd5b90790a1f36a221654384465e`, 74 import DLL + 7 delay-load DLL.
   - Pola arsitektur yang teramati dan dipetakan ke WinEx:
     - `DwmSetWindowAttribute` → Rounded corners, Dark/Light chrome, dan efek Mica (`SettingsStore::micaGlass` + Hyprland blur).
     - `PSPropertyBag_*` & `PSCreateMemoryPropertyStore` → Persistensi state per folder (`SettingsStore::folder_views` di SQLite: `view_mode`, `sort_by`, `sort_asc`, `group_by`, `group_asc`).
     - `Shell_GetCachedImageIndexW` → Thumbnail & icon cache berjenjang (`ThumbnailProvider` LRU RAM + disk cache SHA-256).
     - `SHCreateShellItemArrayFromShellItem` & `ShellExecuteExW` → Multi-selection path arrays (`FileListModel::selectedPaths`) & peluncuran aplikasi (`PlatformBridge::openFile`).
3. **`C:\Windows\System32\ExplorerFrame.dll`** (`docs/rea-explorerframe-imports.json`)
   - Arsitektur: `amd64`, `imphash`: `3ac39f276f472a2d47b0c5b3ade53128`, 59 import DLL + 24 delay-load DLL.
   - Pola interaksi yang dipetakan ke WinEx:
     - `OpenClipboard` / `SetClipboardData` / `AddClipboardFormatListener` → `PlatformBridge` Wayland/XDG clipboard (`text/uri-list` + `x-special/gnome-copied-files` + `application/x-kde-cutselection`) + live state `hasClipboardFiles`.
     - `DragQueryFileW` → Drag & Drop internal antar folder/view dan eksternal `file://` URI.
     - Accelerator table → Matriks keyboard shortcut 1:1 Windows 11 di `src/qml/Main.qml`.

## 2. Token Visual Fluent 2 (Windows 11 24H2/25H2)

| Elemen | Tinggi / Ukuran | Dark Surface | Light Surface |
| :--- | :--- | :--- | :--- |
| Tab Bar (Mica Alt) | `40px` | `#1C1C1C` (Mica alpha) | `#E8E8E8` |
| Navigation & Address Bar | `44px` | `#2C2C2C` | `#F9F9F9` |
| Command Bar | `46px` | `#242424` | `#F4F4F4` |
| Navigation Pane | `220px` (resizable) | `#1E1E1E` | `#F0F0F0` |
| Content Viewport | Fill | `#191919` | `#FFFFFF` |
| Details Row | `32px` (`26px` compact) | Hover `rgba(255,255,255,0.065)` / Selected `0.095` + `#60CDFF` 3px pill | Hover `rgba(0,0,0,0.045)` / Selected `#0067C0` 10% |
| Status Bar | `26px` | `#1E1E1E` | `#F3F3F3` |
| Accent / Low-Space Drive Bar | — | `#60CDFF` / `#FF5C5C` (`>=90%`) | `#0067C0` / `#D13438` (`>=90%`) |

## 3. Matriks Shortcut Keyboard 1:1

- **Tabs:** `Ctrl+T` (tab baru), `Ctrl+W` (tutup tab), `Ctrl+Tab` / `Ctrl+Shift+Tab` (pindah tab)
- **Navigasi:** `Alt+Left` (Back), `Alt+Right` (Forward), `Alt+Up` (Parent), `Alt+D` / `Ctrl+L` (Address Bar), `Ctrl+F` / `F3` (Search), `F5` (Refresh)
- **Operasi File:** `Ctrl+Shift+N` (New Folder), `F2` (Inline Rename pilih basename), `Ctrl+C/X/V` (Copy/Cut/Paste), `Ctrl+Z/Y` (Undo/Redo), `Delete` (Recycle Bin), `Shift+Delete` (Permanent Delete), `Alt+Enter` (Properties), `Ctrl+A` (Select All)
