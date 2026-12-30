#!/usr/bin/env bash
set -euo pipefail

# Build & install winex (Windows 11 File Explorer for Linux / Omarchy)
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$PROJECT_ROOT/build-release}"
PREFIX="${PREFIX:-$HOME/.local}"

echo "==> Checking dependencies on Arch / Omarchy..."
if command -v pacman >/dev/null 2>&1; then
    MISSING=()
    for pkg in cmake ninja qt6-base qt6-declarative qt6-wayland ffmpegthumbnailer ffmpeg perl-image-exiftool zip unzip p7zip udisks2; do
        pacman -Qi "$pkg" >/dev/null 2>&1 || MISSING+=("$pkg")
    done
    if [ "${#MISSING[@]}" -gt 0 ]; then
        echo "Installing missing packages: ${MISSING[*]}"
        sudo pacman -S --needed --noconfirm "${MISSING[@]}"
    fi
fi

echo "==> Configuring CMake..."
cmake -S "$PROJECT_ROOT" -B "$BUILD_DIR" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DBUILD_TESTING=ON

echo "==> Building winex..."
cmake --build "$BUILD_DIR" -j"$(nproc)"

echo "==> Running unit tests..."
ctest --test-dir "$BUILD_DIR" --output-on-failure

echo "==> Installing to $PREFIX..."
cmake --install "$BUILD_DIR"

mkdir -p "$HOME/.local/share/applications" "$HOME/.local/share/icons/hicolor/scalable/apps"
install -m 644 "$SCRIPT_DIR/win11-explorer.desktop" "$HOME/.local/share/applications/winex.desktop"
install -m 644 "$SCRIPT_DIR/winex.svg" "$HOME/.local/share/icons/hicolor/scalable/apps/winex.svg"
sed -i "s|Exec=winex|Exec=$PREFIX/bin/winex|g" "$HOME/.local/share/applications/winex.desktop"
update-desktop-database "$HOME/.local/share/applications" 2>/dev/null || true
gtk-update-icon-cache -f -t "$HOME/.local/share/icons/hicolor" 2>/dev/null || true

echo ""
echo "Installed winex to $PREFIX/bin/winex"
echo "Optional Omarchy Hyprland Mica Glass rule: $SCRIPT_DIR/hyprland-mica.conf"
echo "Optional set default file manager: xdg-mime default winex.desktop inode/directory"
