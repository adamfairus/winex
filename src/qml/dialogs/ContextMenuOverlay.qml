import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root
    padding: 5
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property string itemPath: ""
    property bool itemIsDir: false
    property bool hasItem: itemPath.length > 0
    property bool isArchiveItem: hasItem && !itemIsDir && Archives.isArchivePath(itemPath)
    property var openWithApps: []
    property string openSubmenu: "" // "", "view", "sort", "group", "new", "openwith"
    property real submenuY: 0

    signal openRequested()
    signal quickLookRequested()
    signal openNewTabRequested()
    signal openWithAppRequested(string desktopId, string appName)
    signal chooseAnotherAppRequested()
    signal extractAllRequested()
    signal extractHereRequested()
    signal compressZipRequested()
    signal cutRequested()
    signal copyRequested()
    signal pasteRequested()
    signal renameRequested()
    signal deleteRequested()
    signal permanentDeleteRequested()
    signal copyPathRequested()
    signal pinToggleRequested()
    signal newFolderRequested()
    signal newTextFileRequested()
    signal openTerminalRequested()
    signal propertiesRequested()
    signal folderPropertiesRequested()
    signal refreshRequested()
    signal customizeFolderRequested()
    signal chooseDetailsRequested()

    onClosed: openSubmenu = ""

    function popupAt(gx, gy, path, isDir, maxW, maxH) {
        itemPath = path
        itemIsDir = isDir
        openSubmenu = ""
        if (path && !isDir) {
            var all = Platform.listApplicationsForFile(path)
            var rec = []
            for (var i = 0; i < all.length && rec.length < 7; ++i) {
                if (all[i].isDefault || all[i].isRecommended) rec.push(all[i])
            }
            if (rec.length === 0) {
                for (var j = 0; j < all.length && rec.length < 5; ++j) rec.push(all[j])
            }
            openWithApps = rec
        } else {
            openWithApps = []
        }
        x = Math.max(8, Math.min(gx, maxW - 260))
        y = Math.max(8, Math.min(gy, maxH - 440))
        open()
    }

    background: Rectangle {
        color: Theme.flyoutBg
        radius: Theme.radiusLarge
        border.width: 1
        border.color: Theme.strongBorder
    }

    component SubmenuTrigger: Rectangle {
        id: trig
        property string text: ""
        property string subKey: ""
        property string iconName: ""
        width: 232; height: 32
        radius: Theme.radiusSmall
        color: (root.openSubmenu === subKey || tMa.containsMouse) ? Theme.subtleHover : "transparent"

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 10

            Item {
                width: 16; height: 16
                FluentIcons {
                    anchors.fill: parent
                    visible: trig.iconName.length > 0
                    name: trig.iconName
                    color: Theme.textPrimary
                }
            }
            Text {
                Layout.fillWidth: true
                text: trig.text
                color: Theme.textPrimary
                font.pixelSize: 13
            }
            FluentIcons {
                name: "chevron_right"
                width: 11; height: 11
                color: Theme.textSecondary
            }
        }

        MouseArea {
            id: tMa
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onEntered: {
                root.openSubmenu = trig.subKey
                root.submenuY = trig.y
            }
            onClicked: {
                root.openSubmenu = trig.subKey
                root.submenuY = trig.y
            }
        }
    }

    Item {
        implicitWidth: mainCol.implicitWidth
        implicitHeight: mainCol.implicitHeight

        Column {
            id: mainCol
            spacing: 2

            // ==================== ITEM CONTEXT MENU ====================
            Row {
                visible: root.hasItem
                spacing: 4
                leftPadding: 4
                bottomPadding: 4

                FluentButton { iconName: "cut"; width: 38; height: 32; onClicked: { root.close(); root.cutRequested() } }
                FluentButton { iconName: "copy"; width: 38; height: 32; onClicked: { root.close(); root.copyRequested() } }
                FluentButton { iconName: "paste"; width: 38; height: 32; enabledState: Platform.hasClipboardFiles; onClicked: { root.close(); root.pasteRequested() } }
                FluentButton { iconName: "rename"; width: 38; height: 32; onClicked: { root.close(); root.renameRequested() } }
                FluentButton { iconName: "delete"; width: 38; height: 32; onClicked: { root.close(); root.deleteRequested() } }
            }

            Rectangle { visible: root.hasItem; width: 224; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }

            FluentMenuItem { visible: root.hasItem; width: 232; text: "Open"; shortcutText: "Enter"; onTriggered: { root.close(); root.openRequested() } }
            FluentMenuItem { visible: root.hasItem && !root.itemIsDir; width: 232; text: "Quick Look"; shortcutText: "Space"; iconName: "eye"; onTriggered: { root.close(); root.quickLookRequested() } }
            SubmenuTrigger { visible: root.hasItem && !root.itemIsDir; text: "Open with"; subKey: "openwith" }
            FluentMenuItem { visible: root.hasItem && root.itemIsDir; width: 232; text: "Open in new tab"; onTriggered: { root.close(); root.openNewTabRequested() } }
            FluentMenuItem { visible: root.hasItem && root.itemIsDir; width: 232; text: ((Settings.pinnedFolders.length >= 0) && Settings.isPinned(root.itemPath)) ? "Unpin from Quick access" : "Pin to Quick access"; iconName: "pin"; onTriggered: { root.close(); root.pinToggleRequested() } }
            FluentMenuItem { visible: root.hasItem; width: 232; text: "Copy as path"; onTriggered: { root.close(); root.copyPathRequested() } }

            Rectangle { visible: root.hasItem; width: 224; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }

            // Archive Actions (Windows 11 style)
            FluentMenuItem { visible: root.isArchiveItem; width: 232; text: "Extract All..."; iconName: "archive"; onTriggered: { root.close(); root.extractAllRequested() } }
            FluentMenuItem { visible: root.isArchiveItem; width: 232; text: "Extract Here"; iconName: "archive"; onTriggered: { root.close(); root.extractHereRequested() } }
            FluentMenuItem { visible: root.hasItem; width: 232; text: "Compress to ZIP file"; iconName: "archive"; onTriggered: { root.close(); root.compressZipRequested() } }

            Rectangle { visible: root.hasItem; width: 224; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }

            FluentMenuItem { visible: root.hasItem; width: 232; text: "Open in Terminal"; iconName: "terminal"; onTriggered: { root.close(); root.openTerminalRequested() } }
            FluentMenuItem { visible: root.hasItem; width: 232; text: "Delete permanently"; shortcutText: "Shift+Del"; iconName: "delete"; danger: true; onTriggered: { root.close(); root.permanentDeleteRequested() } }
            FluentMenuItem { visible: root.hasItem; width: 232; text: "Properties"; shortcutText: "Alt+Enter"; iconName: "properties"; onTriggered: { root.close(); root.propertiesRequested() } }

            // ==================== BACKGROUND CONTEXT MENU ====================
            SubmenuTrigger { visible: !root.hasItem; text: "View"; subKey: "view" }
            SubmenuTrigger { visible: !root.hasItem; text: "Sort by"; subKey: "sort" }
            SubmenuTrigger { visible: !root.hasItem; text: "Group by"; subKey: "group" }
            FluentMenuItem { visible: !root.hasItem; width: 232; text: "Refresh"; onTriggered: { root.close(); root.refreshRequested() } }

            Rectangle { visible: !root.hasItem; width: 224; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }

            FluentMenuItem { visible: !root.hasItem; width: 232; text: "Customize this folder..."; onTriggered: { root.close(); root.customizeFolderRequested() } }

            Rectangle { visible: !root.hasItem; width: 224; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }

            FluentMenuItem { visible: !root.hasItem; width: 232; text: "Paste"; enabledState: Platform.hasClipboardFiles; onTriggered: { root.close(); root.pasteRequested() } }
            FluentMenuItem {
                visible: !root.hasItem; width: 232
                text: Undo.canUndo ? Undo.undoLabel : "Undo"
                shortcutText: "Ctrl+Z"
                enabledState: Undo.canUndo
                onTriggered: { root.close(); Undo.undo() }
            }
            FluentMenuItem { visible: !root.hasItem; width: 232; text: "Open in Terminal"; iconName: "terminal"; onTriggered: { root.close(); root.openTerminalRequested() } }

            Rectangle { visible: !root.hasItem; width: 224; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }

            SubmenuTrigger { visible: !root.hasItem; text: "New"; subKey: "new" }

            Rectangle { visible: !root.hasItem; width: 224; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }

            FluentMenuItem { visible: !root.hasItem; width: 232; text: "Properties"; onTriggered: { root.close(); root.folderPropertiesRequested() } }
        }

        // ==================== CASCADING SUBMENU FLYOUT ====================
        Rectangle {
            id: subFlyout
            visible: root.openSubmenu.length > 0 && ((root.hasItem && root.openSubmenu === "openwith") || (!root.hasItem && root.openSubmenu !== "openwith"))
            x: (root.x + mainCol.width + width + 24 > (Overlay.overlay ? Overlay.overlay.width : 1200))
                ? -(width + 4)
                : (mainCol.width + 4)
            y: Math.max(-root.y + 8, Math.min(root.submenuY, (Overlay.overlay ? Overlay.overlay.height : 760) - root.y - height - 16))
            width: 234
            height: subStack.implicitHeight + 10
            radius: Theme.radiusLarge
            color: Theme.flyoutBg
            border.width: 1
            border.color: Theme.strongBorder
            z: 10

            Column {
                id: subStack
                anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
                anchors.margins: 5
                spacing: 1

                // OPEN WITH submenu (Linux .desktop apps for file MIME type)
                Column {
                    visible: root.openSubmenu === "openwith"
                    width: parent.width; spacing: 1
                    Repeater {
                        model: root.openWithApps
                        FluentMenuItem {
                            width: parent.width
                            text: modelData.name
                            checked: !!modelData.isDefault
                            onTriggered: {
                                root.close()
                                root.openWithAppRequested(modelData.desktopId, modelData.name)
                            }
                        }
                    }
                    Rectangle {
                        visible: root.openWithApps.length > 0
                        width: parent.width - 10; height: 1; color: Theme.divider
                        anchors.horizontalCenter: parent.horizontalCenter
                    }
                    FluentMenuItem {
                        width: parent.width
                        text: "Choose another app..."
                        onTriggered: {
                            root.close()
                            root.chooseAnotherAppRequested()
                        }
                    }
                }

                // VIEW submenu
                Column {
                    visible: root.openSubmenu === "view"
                    width: parent.width; spacing: 1
                    FluentMenuItem { width: parent.width; text: "Extra large icons"; checked: Tabs.viewMode === "extra_large"; onTriggered: { Tabs.viewMode = "extra_large"; root.close() } }
                    FluentMenuItem { width: parent.width; text: "Large icons"; checked: Tabs.viewMode === "large"; onTriggered: { Tabs.viewMode = "large"; root.close() } }
                    FluentMenuItem { width: parent.width; text: "Medium icons"; checked: Tabs.viewMode === "medium"; onTriggered: { Tabs.viewMode = "medium"; root.close() } }
                    FluentMenuItem { width: parent.width; text: "Small icons"; checked: Tabs.viewMode === "small"; onTriggered: { Tabs.viewMode = "small"; root.close() } }
                    FluentMenuItem { width: parent.width; text: "Details"; checked: Tabs.viewMode === "details"; onTriggered: { Tabs.viewMode = "details"; root.close() } }
                    FluentMenuItem { width: parent.width; text: "Tiles"; checked: Tabs.viewMode === "tiles"; onTriggered: { Tabs.viewMode = "tiles"; root.close() } }
                    Rectangle { width: parent.width - 10; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }
                    FluentMenuItem { width: parent.width; text: "Compact view"; checked: Settings.compactMode; onTriggered: { Settings.compactMode = !Settings.compactMode; root.close() } }
                    FluentMenuItem { width: parent.width; text: "Hidden items"; checked: Settings.showHidden; onTriggered: { Settings.showHidden = !Settings.showHidden; root.close() } }
                    FluentMenuItem { width: parent.width; text: "File name extensions"; checked: Settings.showExtensions; onTriggered: { Settings.showExtensions = !Settings.showExtensions; root.close() } }
                }

                // SORT BY submenu
                Column {
                    visible: root.openSubmenu === "sort"
                    width: parent.width; spacing: 1
                    Repeater {
                        model: Tabs.fileModel.activeColumns
                        FluentMenuItem {
                            width: parent.width
                            text: modelData.label
                            checked: Tabs.fileModel.sortBy === modelData.key
                            onTriggered: { Tabs.fileModel.sortBy = modelData.key; root.close() }
                        }
                    }
                    FluentMenuItem {
                        visible: (Tabs.fileModel.activeColumns.length >= 0) && !Tabs.fileModel.hasExtraColumn("created")
                        width: parent.width
                        text: "Date created"
                        checked: Tabs.fileModel.sortBy === "created"
                        onTriggered: { Tabs.fileModel.sortBy = "created"; root.close() }
                    }
                    Rectangle { width: parent.width - 10; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }
                    FluentMenuItem { width: parent.width; text: "Ascending"; checked: Tabs.fileModel.sortAscending; onTriggered: { Tabs.fileModel.sortAscending = true; root.close() } }
                    FluentMenuItem { width: parent.width; text: "Descending"; checked: !Tabs.fileModel.sortAscending; onTriggered: { Tabs.fileModel.sortAscending = false; root.close() } }
                    Rectangle { width: parent.width - 10; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }
                    FluentMenuItem { width: parent.width; text: "More..."; onTriggered: { root.close(); root.chooseDetailsRequested() } }
                }

                // GROUP BY submenu
                Column {
                    visible: root.openSubmenu === "group"
                    width: parent.width; spacing: 1
                    Repeater {
                        model: Tabs.fileModel.activeColumns
                        FluentMenuItem {
                            width: parent.width
                            text: modelData.label
                            checked: Tabs.fileModel.groupBy === modelData.key
                            onTriggered: { Tabs.fileModel.groupBy = modelData.key; root.close() }
                        }
                    }
                    FluentMenuItem {
                        visible: (Tabs.fileModel.activeColumns.length >= 0) && !Tabs.fileModel.hasExtraColumn("tags")
                        width: parent.width
                        text: "Tags"
                        checked: Tabs.fileModel.groupBy === "tags"
                        onTriggered: { Tabs.fileModel.groupBy = "tags"; root.close() }
                    }
                    FluentMenuItem { width: parent.width; text: "(None)"; checked: Tabs.fileModel.groupBy === "none"; onTriggered: { Tabs.fileModel.groupBy = "none"; root.close() } }
                    Rectangle { width: parent.width - 10; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }
                    FluentMenuItem { width: parent.width; text: "Ascending"; checked: Tabs.fileModel.groupAscending; onTriggered: { Tabs.fileModel.groupAscending = true; root.close() } }
                    FluentMenuItem { width: parent.width; text: "Descending"; checked: !Tabs.fileModel.groupAscending; onTriggered: { Tabs.fileModel.groupAscending = false; root.close() } }
                    Rectangle { width: parent.width - 10; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }
                    FluentMenuItem { width: parent.width; text: "More..."; onTriggered: { root.close(); root.chooseDetailsRequested() } }
                }

                // NEW submenu
                Column {
                    visible: root.openSubmenu === "new"
                    width: parent.width; spacing: 1
                    FluentMenuItem { width: parent.width; text: "Folder"; shortcutText: "Ctrl+Shift+N"; iconName: "plus"; onTriggered: { root.close(); root.newFolderRequested() } }
                    FluentMenuItem { width: parent.width; text: "Text Document"; iconName: "rename"; onTriggered: { root.close(); root.newTextFileRequested() } }
                }
            }
        }
    }
}
