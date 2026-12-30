import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    height: Theme.navBarHeight
    color: Theme.toolbarBg

    property bool editingPath: false
    property alias searchInput: searchField
    property var dragController: null

    signal focusContentRequested()

    // Breadcrumb subfolder dropdown state
    property string dropdownParentPath: ""
    property string dropdownActiveChild: ""
    property var dropdownSubDirs: []

    function focusAddressBar() {
        editingPath = true
        pathField.text = Tabs.currentPath
        pathField.forceActiveFocus()
        pathField.selectAll()
    }

    function focusSearchBox() {
        searchField.forceActiveFocus()
        searchField.selectAll()
    }

    function openSubfolderDropdown(anchorItem, parentPath, activeChildName) {
        var subs = Tabs.subDirectories(parentPath)
        if (!subs || subs.length === 0) return
        dropdownParentPath = parentPath
        dropdownActiveChild = activeChildName || ""
        dropdownSubDirs = subs
        var pt = anchorItem.mapToItem(root, 0, anchorItem.height)
        subDirPopup.x = Math.max(8, Math.min(pt.x, root.width - 240))
        subDirPopup.y = pt.y + 4
        subDirPopup.open()
    }

    // Breadcrumb Subfolder Dropdown Flyout (Windows 11 style)
    FluentMenu {
        id: subDirPopup
        width: 230
        height: Math.min(340, subDirList.contentHeight + 12)

        ListView {
            id: subDirList
            anchors.fill: parent
            clip: true
            model: root.dropdownSubDirs
            spacing: 1
            ScrollBar.vertical: FluentScrollBar {}

            delegate: Rectangle {
                readonly property bool isCurrent: modelData === root.dropdownActiveChild
                width: subDirList.width - 6
                height: 30
                radius: Theme.radiusSmall
                color: sdMa.containsMouse ? Theme.subtleHover : (isCurrent ? Theme.selectedBg : "transparent")

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 8

                    FileIcon { iconKind: "folder"; width: 16; height: 16 }
                    Text {
                        Layout.fillWidth: true
                        text: modelData
                        color: isCurrent ? Theme.accent : Theme.textPrimary
                        font.pixelSize: 12
                        font.weight: isCurrent ? Font.DemiBold : Font.Normal
                        elide: Text.ElideRight
                    }
                }

                MouseArea {
                    id: sdMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        var base = root.dropdownParentPath
                        var target = (base === "/") ? ("/" + modelData) : (base + "/" + modelData)
                        subDirPopup.close()
                        Tabs.navigate(target)
                    }
                }
            }
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Theme.divider
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 10
        spacing: 4

        FluentButton { iconName: "back"; width: 32; height: 32; enabledState: Tabs.canGoBack; onClicked: Tabs.goBack() }
        FluentButton { iconName: "forward"; width: 32; height: 32; enabledState: Tabs.canGoForward; onClicked: Tabs.goForward() }
        FluentButton { iconName: "up"; width: 32; height: 32; enabledState: Tabs.canGoUp; onClicked: Tabs.goUp() }
        FluentButton { iconName: "refresh"; width: 32; height: 32; onClicked: Tabs.refresh() }

        // Windows 11 Breadcrumb / Editable Address Bar
        Rectangle {
            id: addressBox
            Layout.fillWidth: true
            height: 32
            radius: Theme.radiusMedium
            color: root.editingPath ? Theme.inputFocusBg : Theme.inputBg
            border.width: 1
            border.color: root.editingPath ? Theme.accent : Theme.border
            clip: true

            Item {
                anchors.fill: parent
                visible: !root.editingPath

                MouseArea {
                    anchors.fill: parent
                    onClicked: root.focusAddressBar()
                }

                Row {
                    id: crumbRow
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    spacing: 1

                    FluentIcons {
                        visible: Tabs.isVirtualPage
                        name: Tabs.isHome ? "home" : (Tabs.isThisPc ? "pc" : "delete")
                        width: 14; height: 14
                        anchors.verticalCenter: parent.verticalCenter
                        color: Theme.accent
                    }

                    FileIcon {
                        visible: !Tabs.isVirtualPage
                        iconKind: "folder"
                        width: 16; height: 16
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    Item { width: 4; height: 1 }

                    Repeater {
                        model: Tabs.breadcrumbs

                        Row {
                            spacing: 0
                            anchors.verticalCenter: parent.verticalCenter
                            readonly property bool isDirCrumb: !modelData.path.startsWith("winex://")
                            readonly property string nextChildLabel: (index + 1 < Tabs.breadcrumbs.length) ? Tabs.breadcrumbs[index + 1].label : ""

                            // Breadcrumb segment button (also accepts dropped files!)
                            Rectangle {
                                id: crumbBtn
                                readonly property bool isDropHover: root.dragController && root.dragController.dragActive &&
                                                                    root.dragController.hoverDropPath === modelData.path && isDirCrumb
                                height: 24
                                width: crumbLbl.implicitWidth + 14
                                radius: Theme.radiusSmall
                                color: isDropHover
                                    ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.28)
                                    : (crumbMa.containsMouse ? Theme.subtleHover : "transparent")
                                border.width: isDropHover ? 1 : 0
                                border.color: Theme.accent

                                Text {
                                    id: crumbLbl
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    color: Theme.textPrimary
                                    font.pixelSize: 13
                                }

                                DropArea {
                                    anchors.fill: parent
                                    enabled: isDirCrumb
                                    onDropped: function(drop) {
                                        if (drop.hasUrls && root.dragController) {
                                            var paths = []
                                            for (var i = 0; i < drop.urls.length; ++i) {
                                                var u = drop.urls[i].toString()
                                                if (u.startsWith("file://")) paths.push(decodeURIComponent(u.slice(7)))
                                            }
                                            if (paths.length > 0) FileOps.moveItems(paths, modelData.path)
                                        }
                                    }
                                }

                                MouseArea {
                                    id: crumbMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: Tabs.navigate(modelData.path)
                                }

                                // Track internal drag hit-testing
                                Connections {
                                    target: root.dragController
                                    function onDragMoved(gx, gy) {
                                        if (!isDirCrumb) return
                                        var p = crumbBtn.mapFromItem(null, gx, gy)
                                        if (p.x >= 0 && p.x <= crumbBtn.width && p.y >= 0 && p.y <= crumbBtn.height) {
                                            root.dragController.setHoverDropTarget(modelData.path, modelData.label)
                                        }
                                    }
                                }
                            }

                            // Clickable '>' chevron dropdown for subfolders at this breadcrumb level!
                            Rectangle {
                                id: chevBtn
                                visible: isDirCrumb
                                width: 18; height: 24
                                radius: Theme.radiusSmall
                                color: chevMa.containsMouse ? Theme.subtleHover : "transparent"

                                FluentIcons {
                                    anchors.centerIn: parent
                                    name: (subDirPopup.visible && root.dropdownParentPath === modelData.path) ? "chevron_down" : "chevron_right"
                                    width: 10; height: 10
                                    color: chevMa.containsMouse ? Theme.textPrimary : Theme.textTertiary
                                }

                                MouseArea {
                                    id: chevMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.openSubfolderDropdown(chevBtn, modelData.path, nextChildLabel)
                                }
                            }

                            // Static chevron for virtual 'This PC' segment
                            FluentIcons {
                                visible: !isDirCrumb && index < Tabs.breadcrumbs.length - 1
                                name: "chevron_right"
                                width: 11; height: 11
                                color: Theme.textTertiary
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                    }
                }
            }

            FluentTextField {
                id: pathField
                anchors.fill: parent
                visible: root.editingPath
                onAccepted: {
                    root.editingPath = false
                    Tabs.navigate(text)
                    root.focusContentRequested()
                }
                Keys.onEscapePressed: {
                    root.editingPath = false
                    root.focusContentRequested()
                }
                onActiveFocusChanged: {
                    if (!activeFocus) root.editingPath = false
                }
            }
        }

        // Windows 11 Search Box
        Rectangle {
            Layout.preferredWidth: 250
            Layout.minimumWidth: 160
            height: 32
            radius: Theme.radiusMedium
            color: searchField.activeFocus ? Theme.inputFocusBg : Theme.inputBg
            border.width: 1
            border.color: searchField.activeFocus ? Theme.accent : Theme.border

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 6
                spacing: 6

                TextInput {
                    id: searchField
                    Layout.fillWidth: true
                    color: Theme.textPrimary
                    selectionColor: Theme.accent
                    font.pixelSize: 13
                    clip: true
                    verticalAlignment: TextInput.AlignVCenter

                    Connections {
                        target: Tabs
                        function onActiveTabChanged() {
                            if (searchField.text !== Tabs.searchQuery) {
                                searchField.text = Tabs.searchQuery
                            }
                        }
                    }

                    Text {
                        anchors.fill: parent
                        verticalAlignment: Text.AlignVCenter
                        text: "Search " + Tabs.currentTitle
                        color: Theme.textTertiary
                        font.pixelSize: 13
                        visible: !searchField.text && !searchField.activeFocus
                        elide: Text.ElideRight
                    }

                    onAccepted: {
                        Tabs.runSearch(text)
                        root.focusContentRequested()
                    }
                    Keys.onEscapePressed: {
                        text = ""
                        Tabs.clearSearch()
                        focus = false
                        root.focusContentRequested()
                    }
                }

                FluentButton {
                    visible: searchField.text.length > 0
                    iconName: "close"
                    iconSize: 11
                    width: 22; height: 22
                    onClicked: {
                        searchField.text = ""
                        Tabs.clearSearch()
                        root.focusContentRequested()
                    }
                }

                FluentIcons {
                    name: "search"
                    width: 14; height: 14
                    color: Theme.textSecondary
                }
            }
        }
    }
}
