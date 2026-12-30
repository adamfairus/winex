import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    color: Theme.canvasBg

    property string renamingPath: ""
    property var dragController: null
    property string resizingKey: ""
    property int resizingWidth: 0
    readonly property var columns: Tabs.fileModel.activeColumns

    signal itemActivated(string path, bool isDir)
    signal contextMenuRequested(real gx, real gy, string itemPath, bool isDir)
    signal renameCommitted(string oldPath, string newName)
    signal itemsDroppedOnFolder(var paths, string targetDir)
    signal chooseDetailsRequested()
    signal ctrlWheelZoom(real angleDeltaY, real pixelDeltaY)
    signal focusRequested()

    Connections {
        target: Tabs
        function onActiveTabChanged() { root.renamingPath = "" }
    }
    Connections {
        target: Tabs.fileModel
        function onModelReset() { root.renamingPath = "" }
    }

    function startInlineRename(path) {
        renamingPath = path
    }

    function ensureRowVisible(row, center) {
        if (row >= 0 && row < listView.count) {
            listView.positionViewAtIndex(row, center ? ListView.Center : ListView.Contain)
        }
    }

    function resolvedWidth(col) {
        var baseW = (root.resizingKey === col.key && root.resizingWidth > 0) ? root.resizingWidth : col.width
        if (col.key === "name") {
            if (root.resizingKey === "name" && root.resizingWidth > 0) return root.resizingWidth
            var otherSum = 0
            for (var i = 0; i < columns.length; ++i) {
                if (columns[i].key !== "name") {
                    otherSum += (root.resizingKey === columns[i].key && root.resizingWidth > 0)
                                ? root.resizingWidth : columns[i].width
                }
            }
            var flexW = width - otherSum - 28
            return Math.max(baseW, flexW)
        }
        return baseW
    }

    readonly property real totalColumnsWidth: {
        var sum = 0
        for (var i = 0; i < columns.length; ++i) {
            sum += resolvedWidth(columns[i])
        }
        return Math.max(width - 20, sum)
    }

    // Column chooser popup on right-clicking the column header bar
    FluentMenu {
        id: columnMenu
        Column {
            spacing: 2
            Repeater {
                model: [
                    { key: "name", label: "Name" },
                    { key: "modified", label: "Date modified" },
                    { key: "created", label: "Date created" },
                    { key: "type", label: "Type" },
                    { key: "size", label: "Size" },
                    { key: "media_created", label: "Media created" },
                    { key: "date_taken", label: "Date taken" },
                    { key: "tags", label: "Tags" },
                    { key: "year", label: "Year" },
                    { key: "artists", label: "Contributing artists" },
                    { key: "length", label: "Length" }
                ]
                FluentMenuItem {
                    text: modelData.label
                    checked: (Tabs.fileModel.activeColumns.length >= 0) && Tabs.fileModel.hasExtraColumn(modelData.key)
                    enabledState: modelData.key !== "name"
                    onTriggered: Tabs.fileModel.toggleExtraColumn(modelData.key)
                }
            }
            Rectangle { width: 200; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }
            FluentMenuItem {
                text: "More..."
                onTriggered: {
                    columnMenu.close()
                    root.chooseDetailsRequested()
                }
            }
        }
    }

    // Column Header Bar (dynamic columns from Choose Details)
    Rectangle {
        id: headerBar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 32
        color: Theme.canvasBg
        clip: true

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: Theme.divider
        }

        Row {
            id: headerRow
            x: 8 - listView.contentX
            y: 0
            height: headerBar.height - 1

            Repeater {
                model: root.columns

                Rectangle {
                    id: ch
                    width: root.resolvedWidth(modelData)
                    height: headerBar.height - 1
                    color: chMa.containsMouse ? Theme.subtleHover : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 4

                        Text {
                            Layout.fillWidth: true
                            text: modelData.label
                            color: Theme.textSecondary
                            font.pixelSize: 12
                            horizontalAlignment: modelData.rightAlign ? Text.AlignRight : Text.AlignLeft
                            elide: Text.ElideRight
                        }

                        FluentIcons {
                            visible: Tabs.fileModel.sortBy === modelData.key
                            name: Tabs.fileModel.sortAscending ? "chevron_up" : "chevron_down"
                            width: 11; height: 11
                            color: Theme.accent
                        }
                    }

                    Rectangle {
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.topMargin: 5
                        anchors.bottomMargin: 5
                        width: resizeMa.containsMouse || resizeMa.pressed ? 2 : 1
                        color: resizeMa.containsMouse || resizeMa.pressed ? Theme.accent : Theme.divider
                    }

                    MouseArea {
                        id: chMa
                        anchors.fill: parent
                        anchors.rightMargin: 6
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: function(mouse) {
                            if (mouse.button === Qt.RightButton) {
                                var pt = mapToItem(root, mouse.x, mouse.y)
                                columnMenu.x = Math.max(8, Math.min(pt.x, root.width - 230))
                                columnMenu.y = headerBar.height + 2
                                columnMenu.open()
                            } else {
                                Tabs.fileModel.toggleSort(modelData.key)
                            }
                        }
                    }

                    // Interactive column resize handle + double-click auto-fit!
                    MouseArea {
                        id: resizeMa
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.right: parent.right
                        width: 8
                        hoverEnabled: true
                        cursorShape: Qt.SplitHCursor
                        property real startGlobalX: 0
                        property int startWidth: 120
                        property bool dragged: false

                        onPressed: function(mouse) {
                            startGlobalX = mapToItem(null, mouse.x, mouse.y).x
                            startWidth = ch.width
                            dragged = false
                            root.resizingKey = modelData.key
                            root.resizingWidth = startWidth
                        }
                        onPositionChanged: function(mouse) {
                            if (!pressed) return
                            var curX = mapToItem(null, mouse.x, mouse.y).x
                            var newW = Math.max(48, Math.min(720, Math.round(startWidth + (curX - startGlobalX))))
                            if (newW !== startWidth) dragged = true
                            root.resizingWidth = newW
                        }
                        onReleased: {
                            var k = root.resizingKey
                            var w = root.resizingWidth
                            root.resizingKey = ""
                            root.resizingWidth = 0
                            if (dragged && k.length > 0 && w > 0) {
                                Tabs.fileModel.setColumnWidth(k, w)
                            }
                            dragged = false
                        }
                        onCanceled: {
                            root.resizingKey = ""
                            root.resizingWidth = 0
                            dragged = false
                        }
                        onDoubleClicked: {
                            root.resizingKey = ""
                            root.resizingWidth = 0
                            dragged = false
                            Tabs.fileModel.autoFitColumnWidth(modelData.key)
                        }
                    }
                }
            }
        }
    }

    // Virtualized File ListView
    ListView {
        id: listView
        anchors.top: headerBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        anchors.topMargin: 4
        clip: true
        model: Tabs.fileModel
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        reuseItems: true
        spacing: 1
        contentWidth: root.totalColumnsWidth
        ScrollBar.vertical: FluentScrollBar {}
        ScrollBar.horizontal: FluentScrollBar { orientation: Qt.Horizontal }

        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            acceptedModifiers: Qt.KeyboardModifierMask
            onWheel: function(event) {
                if (event.modifiers & Qt.ControlModifier) {
                    root.ctrlWheelZoom(event.angleDelta.y, event.pixelDelta.y)
                    event.accepted = true
                    return
                }
                var isTouchpad = (event.device && event.device.type === PointerDevice.TouchPad &&
                                  (event.pixelDelta.y !== 0 || event.pixelDelta.x !== 0))
                var dy = isTouchpad
                    ? (event.pixelDelta.y * 1.8)
                    : (event.angleDelta.y !== 0 ? (event.angleDelta.y * 1.25) : (event.pixelDelta.y * 2.2))
                var dx = isTouchpad
                    ? (event.pixelDelta.x * 1.8)
                    : (event.angleDelta.x !== 0 ? (event.angleDelta.x * 1.25) : (event.pixelDelta.x * 2.2))
                if ((event.modifiers & Qt.ShiftModifier) && dx === 0) {
                    dx = dy; dy = 0
                }
                if (dy !== 0) {
                    var maxY = Math.max(0, listView.contentHeight - listView.height)
                    listView.contentY = Math.max(0, Math.min(maxY, listView.contentY - dy))
                }
                if (dx !== 0) {
                    var maxX = Math.max(0, listView.contentWidth - listView.width)
                    listView.contentX = Math.max(0, Math.min(maxX, listView.contentX - dx))
                }
                event.accepted = true
            }
        }

        MouseArea {
            id: bgMa
            anchors.fill: parent
            z: -1
            preventStealing: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            property real startX: 0
            property real startY: 0
            property bool draggingBand: false
            property int lastIdx1: -1
            property int lastIdx2: -1

            onPressed: function(mouse) {
                root.renamingPath = ""
                root.focusRequested()
                lastIdx1 = -1
                lastIdx2 = -1
                if (mouse.button === Qt.RightButton) {
                    Tabs.fileModel.clearSelection()
                    var gp = mapToItem(null, mouse.x, mouse.y)
                    root.contextMenuRequested(gp.x, gp.y, "", false)
                    return
                }
                startX = mouse.x
                startY = mouse.y + listView.contentY
                draggingBand = true
                if (!(mouse.modifiers & Qt.ControlModifier)) {
                    Tabs.fileModel.clearSelection()
                }
            }
            onPositionChanged: function(mouse) {
                if (!draggingBand) return
                var curY = mouse.y + listView.contentY
                var y1 = Math.min(startY, curY)
                var y2 = Math.max(startY, curY)
                marquee.x = Math.min(startX, mouse.x)
                marquee.y = y1 - listView.contentY
                marquee.width = Math.abs(mouse.x - startX)
                marquee.height = Math.max(1, y2 - y1)
                marquee.visible = marquee.width > 4 || marquee.height > 4

                if (marquee.visible && listView.count > 0 && listView.contentHeight > 0) {
                    var maxContentY = listView.contentHeight - 2
                    if (y1 > maxContentY) {
                        if (lastIdx1 !== -2) {
                            lastIdx1 = -2; lastIdx2 = -2
                            Tabs.fileModel.clearSelection()
                        }
                        return
                    }
                    var cy1 = Math.max(2, Math.min(maxContentY, y1))
                    var cy2 = Math.max(2, Math.min(maxContentY, y2))
                    var idx1 = listView.indexAt(12, cy1)
                    var idx2 = listView.indexAt(12, cy2)
                    if (idx1 >= 0 && idx2 >= 0 && (idx1 !== lastIdx1 || idx2 !== lastIdx2)) {
                        lastIdx1 = idx1
                        lastIdx2 = idx2
                        Tabs.fileModel.selectRange(idx1, idx2)
                    }
                }
            }
            onReleased: {
                draggingBand = false
                marquee.visible = false
                lastIdx1 = -1
                lastIdx2 = -1
            }
        }

        Rectangle {
            id: marquee
            visible: false
            z: 50
            color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.18)
            border.width: 1
            border.color: Theme.accent
            radius: 2
        }

        delegate: Item {
            id: rowDelegate
            readonly property bool hdr: !!model.isGroupHeader
            readonly property bool dirFlag: !!model.isDir
            readonly property bool selFlag: !!model.selected
            readonly property bool hiddenFlag: !!model.isHidden
            readonly property string itemPath: model.path || ""
            readonly property string itemName: model.name || ""
            readonly property string itemDisplayName: model.displayName || ""
            readonly property string itemIconKind: model.iconKind || "file"
            readonly property string itemExtension: model.extension || ""
            readonly property bool itemHasThumbnail: !!model.hasThumbnail
            readonly property string itemThumbnailUrl: model.thumbnailUrl || ""
            readonly property var colVals: model.columnValues || ({})

            width: Math.max(listView.width - 10, root.totalColumnsWidth)
            height: hdr ? 34 : Theme.rowHeight

            // Group By Collapsible Header
            Rectangle {
                visible: rowDelegate.hdr
                anchors.fill: parent
                color: grpMa.containsMouse ? Theme.subtleHover : "transparent"
                radius: Theme.radiusSmall

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 6
                    anchors.rightMargin: 8
                    spacing: 8

                    FluentIcons {
                        name: model.groupCollapsed ? "chevron_right" : "chevron_down"
                        width: 12; height: 12
                        color: Theme.accent
                    }
                    Text {
                        text: (model.groupLabel || "") + " (" + (model.groupCount || 0) + ")"
                        color: Theme.accent
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                    }
                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.divider }
                }

                MouseArea {
                    id: grpMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: Tabs.fileModel.toggleGroupCollapsed(model.groupLabel)
                }
            }

            // Regular File / Folder Row
            Rectangle {
                id: itemRow
                visible: !rowDelegate.hdr
                anchors.fill: parent
                radius: Theme.radiusSmall
                clip: true
                readonly property bool isInternalDropHover: root.dragController && root.dragController.dragActive &&
                                                            rowDelegate.dirFlag &&
                                                            root.dragController.hoverDropPath === model.path
                color: {
                    if ((dropArea.containsDrag || isInternalDropHover) && rowDelegate.dirFlag) return Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.25)
                    if (rowDelegate.selFlag) return rowMa.containsMouse ? Theme.selectedHoverBg : Theme.selectedBg
                    if (rowMa.containsMouse) return Theme.subtleHover
                    return "transparent"
                }
                border.width: ((dropArea.containsDrag || isInternalDropHover) && rowDelegate.dirFlag) ? 1 : 0
                border.color: Theme.accent

                Rectangle {
                    visible: rowDelegate.selFlag
                    width: 3
                    height: parent.height - 12
                    radius: 1.5
                    color: Theme.accent
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                }

                Row {
                    anchors.fill: parent
                    spacing: 0

                    Repeater {
                        model: root.columns

                        Item {
                            width: root.resolvedWidth(modelData)
                            height: itemRow.height

                            // Name column includes Icon + Inline Rename
                            RowLayout {
                                visible: modelData.key === "name"
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 8
                                spacing: 9

                                Item {
                                    width: 18; height: 18

                                    Image {
                                        id: detailsFolderIcon
                                        anchors.fill: parent
                                        visible: rowDelegate.dirFlag && rowDelegate.itemHasThumbnail && status === Image.Ready && implicitWidth > 0
                                        source: (rowDelegate.dirFlag && rowDelegate.itemHasThumbnail) ? (rowDelegate.itemThumbnailUrl + "&s=48") : ""
                                        fillMode: Image.PreserveAspectFit
                                        asynchronous: true
                                        cache: true
                                        smooth: true
                                        mipmap: true
                                        opacity: rowDelegate.hiddenFlag ? 0.55 : 1.0
                                    }

                                    FileIcon {
                                        anchors.fill: parent
                                        visible: !detailsFolderIcon.visible
                                        iconKind: rowDelegate.itemIconKind
                                        extension: rowDelegate.itemExtension
                                        opacity: rowDelegate.hiddenFlag ? 0.55 : 1.0
                                    }
                                }

                                Text {
                                    visible: root.renamingPath !== rowDelegate.itemPath
                                    Layout.fillWidth: true
                                    text: rowDelegate.itemDisplayName
                                    color: Theme.textPrimary
                                    opacity: rowDelegate.hiddenFlag ? 0.65 : 1.0
                                    font.pixelSize: 13
                                    elide: Text.ElideRight
                                }

                                FluentTextField {
                                    visible: root.renamingPath === rowDelegate.itemPath
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 26
                                    onVisibleChanged: {
                                        if (visible) {
                                            text = rowDelegate.itemName
                                            forceActiveFocus()
                                            var base = Platform.baseNameWithoutExtension(rowDelegate.itemName, rowDelegate.dirFlag)
                                            select(0, base.length)
                                        }
                                    }
                                    onAccepted: {
                                        var oldP = rowDelegate.itemPath
                                        var newN = text
                                        root.renamingPath = ""
                                        root.renameCommitted(oldP, newN)
                                    }
                                    Keys.onEscapePressed: {
                                        root.renamingPath = ""
                                        root.focusRequested()
                                    }
                                    onActiveFocusChanged: {
                                        if (!activeFocus && visible) root.renamingPath = ""
                                    }
                                }
                            }

                            // All other columns (dynamic from Choose Details)
                            Text {
                                visible: modelData.key !== "name"
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                horizontalAlignment: modelData.rightAlign ? Text.AlignRight : Text.AlignLeft
                                leftPadding: 10
                                rightPadding: 10
                                color: Theme.textSecondary
                                font.pixelSize: 12
                                elide: Text.ElideRight
                                text: rowDelegate.hdr ? "" : (rowDelegate.colVals[modelData.key] || "")
                            }
                        }
                    }
                }

                DropArea {
                    id: dropArea
                    anchors.fill: parent
                    enabled: rowDelegate.dirFlag
                    onDropped: function(drop) {
                        if (drop.hasUrls) {
                            var paths = []
                            for (var i = 0; i < drop.urls.length; ++i) {
                                var u = drop.urls[i].toString()
                                if (u.startsWith("file://")) paths.push(decodeURIComponent(u.slice(7)))
                            }
                            if (paths.length > 0) root.itemsDroppedOnFolder(paths, model.path)
                        }
                    }
                }

                Connections {
                    target: root.dragController
                    function onDragMoved(gx, gy) {
                        if (!root.visible || !itemRow.visible || !rowDelegate.dirFlag || rowDelegate.hdr) return
                        var vp = listView.mapFromItem(null, gx, gy)
                        if (vp.x < 0 || vp.x > listView.width || vp.y < 0 || vp.y > listView.height) return
                        var p = itemRow.mapFromItem(null, gx, gy)
                        if (p.x >= 0 && p.x <= itemRow.width && p.y >= 0 && p.y <= itemRow.height) {
                            root.dragController.setHoverDropTarget(model.path, model.name)
                        }
                    }
                }

                MouseArea {
                    id: rowMa
                    anchors.fill: parent
                    visible: root.renamingPath !== rowDelegate.itemPath
                    hoverEnabled: true
                    preventStealing: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    property real pressX: 0
                    property real pressY: 0
                    property bool startedDrag: false

                    onPressed: function(mouse) {
                        root.renamingPath = ""
                        root.focusRequested()
                        startedDrag = false
                        pressX = mouse.x
                        pressY = mouse.y
                        if (mouse.button === Qt.RightButton) {
                            if (!rowDelegate.selFlag) Tabs.fileModel.selectOnly(index)
                            var gp = mapToItem(null, mouse.x, mouse.y)
                            root.contextMenuRequested(gp.x, gp.y, model.path, rowDelegate.dirFlag)
                            return
                        }
                        if (mouse.modifiers & Qt.ControlModifier) Tabs.fileModel.toggleSelect(index)
                        else if (mouse.modifiers & Qt.ShiftModifier) Tabs.fileModel.selectRange(-1, index)
                        else if (!rowDelegate.selFlag) Tabs.fileModel.selectOnly(index)
                    }
                    onPositionChanged: function(mouse) {
                        if (!(mouse.buttons & Qt.LeftButton) || !root.dragController) return
                        var gp = mapToItem(null, mouse.x, mouse.y)
                        if (!startedDrag && (Math.abs(mouse.x - pressX) > 8 || Math.abs(mouse.y - pressY) > 8)) {
                            startedDrag = true
                            var sel = Tabs.fileModel.selectedPaths()
                            if (sel.length === 0) sel = [model.path]
                            root.dragController.beginDrag(sel, gp.x, gp.y, !!(mouse.modifiers & Qt.ControlModifier))
                        } else if (startedDrag) {
                            root.dragController.updateDrag(gp.x, gp.y, !!(mouse.modifiers & Qt.ControlModifier))
                        }
                    }
                    onReleased: function(mouse) {
                        if (startedDrag && root.dragController) {
                            startedDrag = false
                            root.dragController.finishDrag()
                            return
                        }
                        if (mouse.button === Qt.LeftButton && !(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) {
                            Tabs.fileModel.selectOnly(index)
                        }
                    }
                    onCanceled: {
                        if (startedDrag && root.dragController) {
                            startedDrag = false
                            root.dragController.abortDrag()
                        }
                    }
                    onDoubleClicked: function(mouse) {
                        if (mouse.button === Qt.LeftButton) {
                            root.itemActivated(model.path, rowDelegate.dirFlag)
                        }
                    }
                }
            }
        }
    }

    Text {
        anchors.centerIn: parent
        visible: !Tabs.isLoading && Tabs.fileModel.totalCount === 0 && Tabs.loadError.length === 0
        text: Tabs.searchQuery.length > 0 ? "No items match your search." : "This folder is empty."
        color: Theme.textTertiary
        font.pixelSize: 13
    }

    Text {
        anchors.centerIn: parent
        visible: Tabs.loadError.length > 0
        text: Tabs.loadError
        color: Theme.driveLowSpace
        font.pixelSize: 13
    }
}
