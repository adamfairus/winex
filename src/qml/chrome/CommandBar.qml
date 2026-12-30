import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root
    height: Theme.commandBarHeight
    color: Theme.commandBarBg

    signal newFolderRequested()
    signal newTextFileRequested()
    signal cutRequested()
    signal copyRequested()
    signal pasteRequested()
    signal renameRequested()
    signal deleteRequested()
    signal propertiesRequested()
    signal openTerminalRequested()
    signal customizeFolderRequested()
    signal chooseDetailsRequested()

    readonly property bool hasSelection: Tabs.fileModel.selectedCount > 0
    readonly property bool inDirectory: !Tabs.isVirtualPage

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Theme.divider
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        spacing: 4

        FluentButton {
            id: newBtn
            iconName: "plus"
            text: "New"
            dropdown: true
            enabledState: root.inDirectory
            onClicked: newMenu.open()

            FluentMenu {
                id: newMenu
                y: newBtn.height + 4
                Column {
                    spacing: 2
                    FluentMenuItem { text: "Folder"; shortcutText: "Ctrl+Shift+N"; iconName: "plus"; onTriggered: { newMenu.close(); root.newFolderRequested() } }
                    FluentMenuItem { text: "Text Document"; iconName: "rename"; onTriggered: { newMenu.close(); root.newTextFileRequested() } }
                }
            }
        }

        Rectangle { width: 1; height: 20; color: Theme.divider; Layout.leftMargin: 4; Layout.rightMargin: 4 }

        FluentButton { iconName: "cut"; enabledState: root.hasSelection && root.inDirectory; onClicked: root.cutRequested() }
        FluentButton { iconName: "copy"; enabledState: root.hasSelection && root.inDirectory; onClicked: root.copyRequested() }
        FluentButton { iconName: "paste"; enabledState: Platform.hasClipboardFiles && root.inDirectory; onClicked: root.pasteRequested() }
        FluentButton { iconName: "rename"; enabledState: Tabs.fileModel.selectedCount === 1 && root.inDirectory; onClicked: root.renameRequested() }
        FluentButton { iconName: "delete"; enabledState: root.hasSelection && root.inDirectory; onClicked: root.deleteRequested() }

        Rectangle { width: 1; height: 20; color: Theme.divider; Layout.leftMargin: 4; Layout.rightMargin: 4 }

        // Sort & Group dropdown mirroring active Choose Details columns + More...
        FluentButton {
            id: sortBtn
            iconName: "sort"
            text: "Sort"
            dropdown: true
            enabledState: root.inDirectory
            onClicked: sortMenu.open()

            FluentMenu {
                id: sortMenu
                y: sortBtn.height + 4
                Row {
                    spacing: 6
                    Column {
                        spacing: 1
                        Text { text: "  Sort by"; color: Theme.textTertiary; font.pixelSize: 11; topPadding: 4; bottomPadding: 2 }
                        Repeater {
                            model: Tabs.fileModel.activeColumns
                            FluentMenuItem {
                                text: modelData.label
                                checked: Tabs.fileModel.sortBy === modelData.key
                                onTriggered: { Tabs.fileModel.sortBy = modelData.key; sortMenu.close() }
                            }
                        }
                        FluentMenuItem {
                            visible: (Tabs.fileModel.activeColumns.length >= 0) && !Tabs.fileModel.hasExtraColumn("created")
                            text: "Date created"
                            checked: Tabs.fileModel.sortBy === "created"
                            onTriggered: { Tabs.fileModel.sortBy = "created"; sortMenu.close() }
                        }
                        Rectangle { width: 200; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }
                        FluentMenuItem { text: "Ascending"; checked: Tabs.fileModel.sortAscending; onTriggered: { Tabs.fileModel.sortAscending = true; sortMenu.close() } }
                        FluentMenuItem { text: "Descending"; checked: !Tabs.fileModel.sortAscending; onTriggered: { Tabs.fileModel.sortAscending = false; sortMenu.close() } }
                        Rectangle { width: 200; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }
                        FluentMenuItem { text: "More..."; onTriggered: { sortMenu.close(); root.chooseDetailsRequested() } }
                    }

                    Rectangle { width: 1; height: Math.max(220, (Tabs.fileModel.activeColumns.length + ((Tabs.fileModel.activeColumns.length >= 0 && Tabs.fileModel.hasExtraColumn("tags")) ? 0 : 1)) * 33 + 110); color: Theme.divider; anchors.verticalCenter: parent.verticalCenter }

                    Column {
                        spacing: 1
                        Text { text: "  Group by"; color: Theme.textTertiary; font.pixelSize: 11; topPadding: 4; bottomPadding: 2 }
                        Repeater {
                            model: Tabs.fileModel.activeColumns
                            FluentMenuItem {
                                text: modelData.label
                                checked: Tabs.fileModel.groupBy === modelData.key
                                onTriggered: { Tabs.fileModel.groupBy = modelData.key; sortMenu.close() }
                            }
                        }
                        FluentMenuItem {
                            visible: (Tabs.fileModel.activeColumns.length >= 0) && !Tabs.fileModel.hasExtraColumn("tags")
                            text: "Tags"
                            checked: Tabs.fileModel.groupBy === "tags"
                            onTriggered: { Tabs.fileModel.groupBy = "tags"; sortMenu.close() }
                        }
                        FluentMenuItem { text: "(None)"; checked: Tabs.fileModel.groupBy === "none"; onTriggered: { Tabs.fileModel.groupBy = "none"; sortMenu.close() } }
                        Rectangle { width: 200; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }
                        FluentMenuItem { text: "Group ascending"; checked: Tabs.fileModel.groupAscending; onTriggered: { Tabs.fileModel.groupAscending = true; sortMenu.close() } }
                        FluentMenuItem { text: "Group descending"; checked: !Tabs.fileModel.groupAscending; onTriggered: { Tabs.fileModel.groupAscending = false; sortMenu.close() } }
                        Rectangle { width: 200; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }
                        FluentMenuItem { text: "More..."; onTriggered: { sortMenu.close(); root.chooseDetailsRequested() } }
                    }
                }
            }
        }

        FluentButton {
            id: viewBtn
            iconName: Tabs.viewMode === "details" ? "view_list" : "view_grid"
            text: "View"
            dropdown: true
            enabledState: root.inDirectory
            onClicked: viewMenu.open()

            FluentMenu {
                id: viewMenu
                y: viewBtn.height + 4
                Column {
                    spacing: 2
                    FluentMenuItem { text: "Extra large icons"; checked: Tabs.viewMode === "extra_large"; onTriggered: { Tabs.viewMode = "extra_large"; viewMenu.close() } }
                    FluentMenuItem { text: "Large icons"; checked: Tabs.viewMode === "large"; onTriggered: { Tabs.viewMode = "large"; viewMenu.close() } }
                    FluentMenuItem { text: "Medium icons"; checked: Tabs.viewMode === "medium"; onTriggered: { Tabs.viewMode = "medium"; viewMenu.close() } }
                    FluentMenuItem { text: "Small icons"; checked: Tabs.viewMode === "small"; onTriggered: { Tabs.viewMode = "small"; viewMenu.close() } }
                    FluentMenuItem { text: "Details"; checked: Tabs.viewMode === "details"; onTriggered: { Tabs.viewMode = "details"; viewMenu.close() } }
                    FluentMenuItem { text: "Tiles"; checked: Tabs.viewMode === "tiles"; onTriggered: { Tabs.viewMode = "tiles"; viewMenu.close() } }
                    Rectangle { width: 200; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }
                    FluentMenuItem { text: "Choose details (More...)"; onTriggered: { viewMenu.close(); root.chooseDetailsRequested() } }
                    FluentMenuItem { text: "Compact view"; checked: Settings.compactMode; onTriggered: { Settings.compactMode = !Settings.compactMode; viewMenu.close() } }
                    FluentMenuItem { text: "File name extensions"; checked: Settings.showExtensions; onTriggered: { Settings.showExtensions = !Settings.showExtensions; viewMenu.close() } }
                    FluentMenuItem { text: "Hidden items"; checked: Settings.showHidden; onTriggered: { Settings.showHidden = !Settings.showHidden; viewMenu.close() } }
                    FluentMenuItem { text: "Mica Glass (Hyprland)"; checked: Settings.micaGlass; onTriggered: { Settings.micaGlass = !Settings.micaGlass; viewMenu.close() } }
                }
            }
        }

        FluentButton {
            id: moreBtn
            iconName: "more"
            onClicked: moreMenu.open()

            FluentMenu {
                id: moreMenu
                y: moreBtn.height + 4
                Column {
                    spacing: 2
                    FluentMenuItem { text: Undo.canUndo ? Undo.undoLabel : "Undo"; shortcutText: "Ctrl+Z"; iconName: "undo"; enabledState: Undo.canUndo; onTriggered: { moreMenu.close(); Undo.undo() } }
                    FluentMenuItem { text: Undo.canRedo ? Undo.redoLabel : "Redo"; shortcutText: "Ctrl+Y"; enabledState: Undo.canRedo; onTriggered: { moreMenu.close(); Undo.redo() } }
                    Rectangle { width: 200; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }
                    FluentMenuItem { text: "Choose details..."; enabledState: root.inDirectory; onTriggered: { moreMenu.close(); root.chooseDetailsRequested() } }
                    FluentMenuItem { text: "Customize this folder..."; enabledState: root.inDirectory; onTriggered: { moreMenu.close(); root.customizeFolderRequested() } }
                    FluentMenuItem { text: "Open in Terminal"; iconName: "terminal"; enabledState: root.inDirectory; onTriggered: { moreMenu.close(); root.openTerminalRequested() } }
                    FluentMenuItem { text: "Select all"; shortcutText: "Ctrl+A"; enabledState: root.inDirectory; onTriggered: { moreMenu.close(); Tabs.fileModel.selectAll() } }
                    FluentMenuItem { text: "Properties"; shortcutText: "Alt+Enter"; iconName: "properties"; enabledState: root.hasSelection && root.inDirectory; onTriggered: { moreMenu.close(); root.propertiesRequested() } }
                }
            }
        }

        Item { Layout.fillWidth: true }

        FluentButton {
            iconName: "details_pane"
            text: "Details"
            active: Settings.showDetailsPane
            onClicked: Settings.showDetailsPane = !Settings.showDetailsPane
        }
    }
}
