pragma Singleton
import QtQuick

QtObject {
    property bool isDark: true
    property bool micaGlass: false
    property real micaOpacity: 0.88
    property bool compactMode: false

    // Helper for Mica translucency on Hyprland/Omarchy
    function surfaceAlpha(baseOpacity) {
        return micaGlass ? Math.min(baseOpacity, micaOpacity) : 1.0
    }

    // Core Surfaces (Windows 11 24H2/25H2 Fluent 2 Tokens)
    readonly property color windowBg: isDark
        ? Qt.rgba(32/255, 32/255, 32/255, surfaceAlpha(0.92))
        : Qt.rgba(243/255, 243/255, 243/255, surfaceAlpha(0.92))

    readonly property color tabBarBg: isDark
        ? Qt.rgba(28/255, 28/255, 28/255, surfaceAlpha(0.86))
        : Qt.rgba(232/255, 232/255, 232/255, surfaceAlpha(0.88))

    readonly property color toolbarBg: isDark
        ? Qt.rgba(44/255, 44/255, 44/255, surfaceAlpha(0.95))
        : Qt.rgba(249/255, 249/255, 249/255, surfaceAlpha(0.96))

    readonly property color commandBarBg: isDark
        ? Qt.rgba(36/255, 36/255, 36/255, surfaceAlpha(0.94))
        : Qt.rgba(244/255, 244/255, 244/255, surfaceAlpha(0.95))

    readonly property color sidebarBg: isDark
        ? Qt.rgba(30/255, 30/255, 30/255, surfaceAlpha(0.86))
        : Qt.rgba(240/255, 240/255, 240/255, surfaceAlpha(0.88))

    readonly property color canvasBg: isDark
        ? Qt.rgba(25/255, 25/255, 25/255, surfaceAlpha(0.96))
        : Qt.rgba(255/255, 255/255, 255/255, surfaceAlpha(0.98))

    readonly property color statusBarBg: isDark
        ? Qt.rgba(30/255, 30/255, 30/255, surfaceAlpha(0.94))
        : Qt.rgba(243/255, 243/255, 243/255, surfaceAlpha(0.95))

    readonly property color flyoutBg: isDark ? "#2C2C2C" : "#F9F9F9"
    readonly property color dialogBg: isDark ? "#2B2B2B" : "#FFFFFF"
    readonly property color cardBg: isDark ? "#2D2D2D" : "#FFFFFF"
    readonly property color inputBg: isDark ? "#202020" : "#FFFFFF"
    readonly property color inputFocusBg: isDark ? "#1B1B1B" : "#FFFFFF"

    // Interactive States
    readonly property color subtleHover: isDark ? Qt.rgba(1, 1, 1, 0.065) : Qt.rgba(0, 0, 0, 0.045)
    readonly property color subtlePressed: isDark ? Qt.rgba(1, 1, 1, 0.04) : Qt.rgba(0, 0, 0, 0.025)
    readonly property color selectedBg: isDark ? Qt.rgba(1, 1, 1, 0.095) : Qt.rgba(0, 103/255, 192/255, 0.10)
    readonly property color selectedHoverBg: isDark ? Qt.rgba(1, 1, 1, 0.13) : Qt.rgba(0, 103/255, 192/255, 0.15)
    readonly property color dangerBg: "#C42B1C"
    readonly property color dangerHoverBg: "#D13438"

    // Accent & Borders
    readonly property color accent: isDark ? "#60CDFF" : "#0067C0"
    readonly property color accentButtonBg: isDark ? "#4CC2FF" : "#0067C0"
    readonly property color accentButtonText: isDark ? "#000000" : "#FFFFFF"
    readonly property color driveLowSpace: isDark ? "#FF5C5C" : "#D13438"

    readonly property color border: isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.09)
    readonly property color strongBorder: isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.16)
    readonly property color divider: isDark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(0, 0, 0, 0.07)

    // Typography
    readonly property color textPrimary: isDark ? "#FFFFFF" : "#1A1A1A"
    readonly property color textSecondary: isDark ? "#CCCCCC" : "#5C5C5C"
    readonly property color textTertiary: isDark ? "#8E8E8E" : "#7A7A7A"
    readonly property color textDisabled: isDark ? "#5E5E5E" : "#A0A0A0"

    // Metrics
    readonly property int radiusSmall: 4
    readonly property int radiusMedium: 6
    readonly property int radiusLarge: 8
    readonly property int rowHeight: compactMode ? 26 : 32
    readonly property int tabBarHeight: 40
    readonly property int navBarHeight: 44
    readonly property int commandBarHeight: 46
    readonly property int statusBarHeight: 26
}
