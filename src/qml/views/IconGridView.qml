import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    color: Theme.canvasBg

    property string viewMode: "large" // extra_large, large, medium, small, tiles
    property string renamingPath: ""
    property var groupedRows
    property var dragController: null
    property int selectionTick: 0

    signal itemActivated(string path, bool isDir)
    signal contextMenuRequested(real gx, real gy, string itemPath, bool isDir)
    signal renameCommitted(string oldPath, string newName)
    signal ctrlWheelZoom(real angleDeltaY, real pixelDeltaY)
    signal focusRequested()

    onViewModeChanged: renamingPath = ""
    Connections {
        target: Tabs
        function onActiveTabChanged() { root.renamingPath = "" }
    }
    Connections {
        target: Tabs.fileModel
        function onModelReset() { root.renamingPath = "" }
    }

    readonly property bool isGrouped: Tabs.fileModel.groupBy !== "none"

    function startInlineRename(path) {
        renamingPath = path
    }

    function beginVerticalRename(card) {
        if (!card || root.renamingPath !== card.itemPath) return
        var w = Math.max(240, Math.min(root.width - 16, root.cellW + 140))
        verticalRenameField.targetPath = card.itemPath
        verticalRenameField.targetIsDir = card.itemIsDir
        verticalRenameField.width = w
        var p = card.mapToItem(root, 0, 0)
        verticalRenameField.x = Math.max(8, Math.min(root.width - w - 8, p.x + (card.width - w) / 2))
        var ty = p.y + root.iconPixelSize + 11
        verticalRenameField.y = Math.max(8, Math.min(root.height - verticalRenameField.height - 8, ty))
        verticalRenameField.text = card.itemName
        verticalRenameField.forceActiveFocus()
        var base = Platform.baseNameWithoutExtension(card.itemName, card.itemIsDir)
        verticalRenameField.select(0, base.length)
    }

    function ensureRowVisible(row, center) {
        if (row < 0) return
        if (!isGrouped) {
            if (row < ungroupedGrid.count) {
                ungroupedGrid.positionViewAtIndex(row, center ? GridView.Center : GridView.Contain)
            }
        } else {
            for (var i = 0; i < groupedRows.length; ++i) {
                var r = groupedRows[i]
                if (!r.isGroupHeader && r.items) {
                    for (var k = 0; k < r.items.length; ++k) {
                        if (r.items[k].modelRow === row) {
                            groupedList.positionViewAtIndex(i, center ? ListView.Center : ListView.Contain)
                            return
                        }
                    }
                }
            }
        }
    }

    readonly property int iconPixelSize: {
        if (viewMode === "extra_large") return 160
        if (viewMode === "large") return 96
        if (viewMode === "medium") return 56
        if (viewMode === "tiles") return 44
        return 32
    }

    readonly property int cellW: {
        if (viewMode === "extra_large") return 196
        if (viewMode === "large") return 132
        if (viewMode === "medium") return 100
        if (viewMode === "tiles") return 248
        return 178
    }

    readonly property int cellH: {
        if (viewMode === "extra_large") return 212
        if (viewMode === "large") return 148
        if (viewMode === "medium") return 108
        if (viewMode === "tiles") return 66
        return 44
    }

    readonly property int gridColumns: Math.max(1, Math.floor((width - 28) / cellW))

    function rebuildGrouped() {
        if (isGrouped) {
            groupedRows = Tabs.fileModel.groupedGridRows(gridColumns)
        } else {
            groupedRows = []
        }
    }

    onGridColumnsChanged: rebuildGrouped()
    onIsGroupedChanged: rebuildGrouped()
    Component.onCompleted: rebuildGrouped()

    Connections {
        target: Tabs.fileModel
        function onModelStatsChanged() { root.rebuildGrouped() }
        function onSelectionChanged() { root.selectionTick++ }
        function onSortGroupChanged() { root.rebuildGrouped() }
        function onDisplayOptionsChanged() { if (root.isGrouped) root.rebuildGrouped() }
        function onDataChanged(topLeft, bottomRight, roles) {
            // Skip rebuilding all grouped delegates on pure selection changes (120fps marquee!)
            if (root.isGrouped && (!roles || roles.length !== 1)) root.rebuildGrouped()
        }
    }

    // Reusable Icon/Tile Card (used in BOTH ungrouped GridView and grouped visual rows)
    component FileTileCard: Rectangle {
        id: card
        property int rowIndex: -1
        property string itemName: ""
        property string itemDisplayName: ""
        property string itemPath: ""
        property string itemIconKind: "file"
        property string itemExtension: ""
        property string itemTypeDescription: ""
        property string itemSizeText: ""
        property bool itemIsDir: false
        property bool itemIsHidden: false
        property bool itemHasThumbnail: false
        property string itemThumbnailUrl: ""
        property bool itemSelected: false

        readonly property bool isDropHover: root.dragController && root.dragController.dragActive &&
                                            card.itemIsDir && root.dragController.hoverDropPath === card.itemPath

        function maybePlaceVerticalRename() {
            if (root.renamingPath === card.itemPath && root.viewMode !== "tiles" && root.viewMode !== "small")
                Qt.callLater(function() { root.beginVerticalRename(card) })
        }
        Component.onCompleted: maybePlaceVerticalRename()
        onItemPathChanged: maybePlaceVerticalRename()
        Connections {
            target: root
            function onRenamingPathChanged() { card.maybePlaceVerticalRename() }
        }

        width: root.cellW - 6
        height: root.cellH - 6
        radius: Theme.radiusMedium
        color: {
            if (isDropHover) return Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.28)
            if (itemSelected) return tileMa.containsMouse ? Theme.selectedHoverBg : Theme.selectedBg
            if (tileMa.containsMouse) return Theme.subtleHover
            return "transparent"
        }
        border.width: (itemSelected || isDropHover) ? 1 : 0
        border.color: isDropHover ? Theme.accent : Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.55)

        Connections {
            target: root.dragController
            function onDragMoved(gx, gy) {
                if (!root.visible || !card.visible || !card.itemIsDir) return
                var rp = root.mapFromItem(null, gx, gy)
                if (rp.x < 0 || rp.x > root.width || rp.y < 0 || rp.y > root.height) return
                var p = card.mapFromItem(null, gx, gy)
                if (p.x >= 0 && p.x <= card.width && p.y >= 0 && p.y <= card.height) {
                    root.dragController.setHoverDropTarget(card.itemPath, card.itemName)
                }
            }
        }

        // Vertical icon layout (Extra Large / Large / Medium)
        ColumnLayout {
            visible: root.viewMode !== "tiles" && root.viewMode !== "small"
            anchors.fill: parent
            anchors.margins: 6
            spacing: 5

            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: root.iconPixelSize
                Layout.alignment: Qt.AlignHCenter

                Image {
                    id: thumbImg
                    anchors.fill: parent
                    visible: card.itemHasThumbnail && status === Image.Ready && implicitWidth > 0
                    source: card.itemHasThumbnail ? (card.itemThumbnailUrl + "&s=" + Math.max(128, root.iconPixelSize * 2)) : ""
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    cache: true
                    smooth: true
                    mipmap: true
                    opacity: card.itemIsHidden ? 0.55 : 1.0
                }

                FileIcon {
                    anchors.centerIn: parent
                    visible: !thumbImg.visible
                    width: Math.min(root.iconPixelSize, 88)
                    height: Math.min(root.iconPixelSize, 88)
                    iconKind: card.itemIconKind
                    extension: card.itemExtension
                    opacity: card.itemIsHidden ? 0.55 : 1.0
                }
            }

            Text {
                visible: root.renamingPath !== card.itemPath
                Layout.fillWidth: true
                text: card.itemDisplayName
                color: Theme.textPrimary
                font.pixelSize: 12
                horizontalAlignment: Text.AlignHCenter
                maximumLineCount: 2
                wrapMode: Text.WrapAnywhere
                elide: Text.ElideRight
            }
        }

        // Horizontal layout (Tiles & Small Icons)
        RowLayout {
            visible: root.viewMode === "tiles" || root.viewMode === "small"
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            spacing: 10

            Item {
                width: root.iconPixelSize
                height: root.iconPixelSize

                Image {
                    id: tileThumb
                    anchors.fill: parent
                    visible: card.itemHasThumbnail && status === Image.Ready && implicitWidth > 0
                    source: card.itemHasThumbnail ? (card.itemThumbnailUrl + "&s=96") : ""
                    fillMode: (card.itemIsDir || card.itemIconKind === "audio") ? Image.PreserveAspectFit : Image.PreserveAspectCrop
                    asynchronous: true
                    cache: true
                    smooth: true
                    mipmap: true
                    opacity: card.itemIsHidden ? 0.55 : 1.0
                }
                FileIcon {
                    anchors.centerIn: parent
                    visible: !tileThumb.visible
                    width: root.iconPixelSize - 4
                    height: root.iconPixelSize - 4
                    iconKind: card.itemIconKind
                    extension: card.itemExtension
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1
                Text {
                    visible: root.renamingPath !== card.itemPath
                    Layout.fillWidth: true
                    text: card.itemDisplayName
                    color: Theme.textPrimary
                    font.pixelSize: 13
                    elide: Text.ElideRight
                }
                FluentTextField {
                    visible: root.renamingPath === card.itemPath && (root.viewMode === "tiles" || root.viewMode === "small")
                    Layout.fillWidth: true
                    Layout.preferredHeight: 24
                    onVisibleChanged: {
                        if (visible) {
                            text = card.itemName
                            forceActiveFocus()
                            var base = Platform.baseNameWithoutExtension(card.itemName, card.itemIsDir)
                            select(0, base.length)
                        }
                    }
                    onAccepted: {
                        var oldP = card.itemPath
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
                Text {
                    visible: root.viewMode === "tiles" && root.renamingPath !== card.itemPath
                    Layout.fillWidth: true
                    text: card.itemTypeDescription + (card.itemSizeText ? (" | " + card.itemSizeText) : "")
                    color: Theme.textSecondary
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }
        }

        MouseArea {
            id: tileMa
            anchors.fill: parent
            visible: root.renamingPath !== card.itemPath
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
                    if (!card.itemSelected) Tabs.fileModel.selectOnly(card.rowIndex)
                    var gp = mapToItem(null, mouse.x, mouse.y)
                    root.contextMenuRequested(gp.x, gp.y, card.itemPath, card.itemIsDir)
                    return
                }
                if (mouse.modifiers & Qt.ControlModifier) Tabs.fileModel.toggleSelect(card.rowIndex)
                else if (mouse.modifiers & Qt.ShiftModifier) Tabs.fileModel.selectRange(-1, card.rowIndex)
                else if (!card.itemSelected) Tabs.fileModel.selectOnly(card.rowIndex)
            }
            onPositionChanged: function(mouse) {
                if (!(mouse.buttons & Qt.LeftButton) || !root.dragController) return
                var gp = mapToItem(null, mouse.x, mouse.y)
                if (!startedDrag && (Math.abs(mouse.x - pressX) > 8 || Math.abs(mouse.y - pressY) > 8)) {
                    startedDrag = true
                    var sel = Tabs.fileModel.selectedPaths()
                    if (sel.length === 0) sel = [card.itemPath]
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
                    Tabs.fileModel.selectOnly(card.rowIndex)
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
                    root.itemActivated(card.itemPath, card.itemIsDir)
                }
            }
        }
    }

    // MODE A: Ungrouped high-speed virtualized GridView
    GridView {
        id: ungroupedGrid
        visible: !root.isGrouped
        anchors.fill: parent
        anchors.margins: 12
        clip: true
        model: root.isGrouped ? null : Tabs.fileModel
        cellWidth: root.cellW
        cellHeight: root.cellH
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        reuseItems: true
        ScrollBar.vertical: FluentScrollBar {}

        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            acceptedModifiers: Qt.KeyboardModifierMask
            onWheel: function(event) {
                if (event.modifiers & Qt.ControlModifier) {
                    root.ctrlWheelZoom(event.angleDelta.y, event.pixelDelta.y)
                    event.accepted = true
                    return
                }
                var isTouchpad = (event.device && event.device.type === PointerDevice.TouchPad && event.pixelDelta.y !== 0)
                var dy = isTouchpad
                    ? (event.pixelDelta.y * 1.8)
                    : (event.angleDelta.y !== 0 ? (event.angleDelta.y * 1.65) : (event.pixelDelta.y * 2.5))
                if (dy !== 0) {
                    var maxY = Math.max(0, ungroupedGrid.contentHeight - ungroupedGrid.height)
                    ungroupedGrid.contentY = Math.max(0, Math.min(maxY, ungroupedGrid.contentY - dy))
                }
                event.accepted = true
            }
        }

        MouseArea {
            anchors.fill: parent
            z: -1
            preventStealing: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            property real startX: 0
            property real startY: 0
            property bool draggingBand: false

            onPressed: function(mouse) {
                root.renamingPath = ""
                root.focusRequested()
                if (mouse.button === Qt.RightButton) {
                    Tabs.fileModel.clearSelection()
                    var gp = mapToItem(null, mouse.x, mouse.y)
                    root.contextMenuRequested(gp.x, gp.y, "", false)
                    return
                }
                startX = mouse.x
                startY = mouse.y + ungroupedGrid.contentY
                draggingBand = true
                if (!(mouse.modifiers & Qt.ControlModifier)) {
                    Tabs.fileModel.clearSelection()
                }
            }
            onPositionChanged: function(mouse) {
                if (!draggingBand) return
                var curY = mouse.y + ungroupedGrid.contentY
                var x1 = Math.min(startX, mouse.x)
                var x2 = Math.max(startX, mouse.x)
                var y1 = Math.min(startY, curY)
                var y2 = Math.max(startY, curY)
                gridMarquee.x = x1
                gridMarquee.y = y1 - ungroupedGrid.contentY
                gridMarquee.width = Math.max(1, x2 - x1)
                gridMarquee.height = Math.max(1, y2 - y1)
                gridMarquee.visible = gridMarquee.width > 4 || gridMarquee.height > 4

                if (gridMarquee.visible) {
                    var paths = []
                    var cols = Math.max(1, Math.floor(ungroupedGrid.width / ungroupedGrid.cellWidth))
                    var c1 = Math.max(0, Math.floor(x1 / ungroupedGrid.cellWidth))
                    var c2 = Math.min(cols - 1, Math.floor(x2 / ungroupedGrid.cellWidth))
                    var r1 = Math.max(0, Math.floor(y1 / ungroupedGrid.cellHeight))
                    var r2 = Math.floor(y2 / ungroupedGrid.cellHeight)
                    for (var r = r1; r <= r2; ++r) {
                        for (var c = c1; c <= c2; ++c) {
                            var idx = r * cols + c
                            if (idx >= 0 && idx < ungroupedGrid.count) {
                                var p = Tabs.fileModel.pathAt(idx)
                                if (p.length > 0) paths.push(p)
                            }
                        }
                    }
                    Tabs.fileModel.selectByPaths(paths)
                }
            }
            onReleased: {
                draggingBand = false
                gridMarquee.visible = false
            }
        }

        Rectangle {
            id: gridMarquee
            visible: false
            z: 50
            color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.18)
            border.width: 1
            border.color: Theme.accent
            radius: 2
        }

        delegate: Item {
            width: ungroupedGrid.cellWidth
            height: ungroupedGrid.cellHeight

            FileTileCard {
                anchors.centerIn: parent
                rowIndex: index
                itemName: model.name || ""
                itemDisplayName: model.displayName || ""
                itemPath: model.path || ""
                itemIconKind: model.iconKind || "file"
                itemExtension: model.extension || ""
                itemTypeDescription: model.typeDescription || ""
                itemSizeText: model.sizeText || ""
                itemIsDir: !!model.isDir
                itemIsHidden: !!model.isHidden
                itemHasThumbnail: !!model.hasThumbnail
                itemThumbnailUrl: model.thumbnailUrl || ""
                itemSelected: !!model.selected
            }
        }
    }

    // MODE B: Grouped virtualized ListView with full-width collapsible Windows 11 section headers
    ListView {
        id: groupedList
        visible: root.isGrouped
        anchors.fill: parent
        anchors.margins: 12
        clip: true
        model: root.groupedRows
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        spacing: 2
        ScrollBar.vertical: FluentScrollBar {}

        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            acceptedModifiers: Qt.KeyboardModifierMask
            onWheel: function(event) {
                if (event.modifiers & Qt.ControlModifier) {
                    root.ctrlWheelZoom(event.angleDelta.y, event.pixelDelta.y)
                    event.accepted = true
                    return
                }
                var isTouchpad = (event.device && event.device.type === PointerDevice.TouchPad && event.pixelDelta.y !== 0)
                var dy = isTouchpad
                    ? (event.pixelDelta.y * 1.8)
                    : (event.angleDelta.y !== 0 ? (event.angleDelta.y * 1.65) : (event.pixelDelta.y * 2.5))
                if (dy !== 0) {
                    var maxY = Math.max(0, groupedList.contentHeight - groupedList.height)
                    groupedList.contentY = Math.max(0, Math.min(maxY, groupedList.contentY - dy))
                }
                event.accepted = true
            }
        }

        MouseArea {
            anchors.fill: parent
            z: -1
            preventStealing: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            property real startX: 0
            property real startY: 0
            property bool draggingBand: false

            onPressed: function(mouse) {
                root.renamingPath = ""
                root.focusRequested()
                if (mouse.button === Qt.RightButton) {
                    Tabs.fileModel.clearSelection()
                    var gp = mapToItem(null, mouse.x, mouse.y)
                    root.contextMenuRequested(gp.x, gp.y, "", false)
                    return
                }
                startX = mouse.x
                startY = mouse.y + groupedList.contentY
                draggingBand = true
                if (!(mouse.modifiers & Qt.ControlModifier)) {
                    Tabs.fileModel.clearSelection()
                }
            }
            onPositionChanged: function(mouse) {
                if (!draggingBand) return
                var curY = mouse.y + groupedList.contentY
                var x1 = Math.min(startX, mouse.x)
                var x2 = Math.max(startX, mouse.x)
                var y1 = Math.min(startY, curY)
                var y2 = Math.max(startY, curY)
                grpMarquee.x = x1
                grpMarquee.y = y1 - groupedList.contentY
                grpMarquee.width = Math.max(1, x2 - x1)
                grpMarquee.height = Math.max(1, y2 - y1)
                grpMarquee.visible = grpMarquee.width > 4 || grpMarquee.height > 4

                if (grpMarquee.visible && root.groupedRows) {
                    var paths = []
                    var ry = 0
                    for (var i = 0; i < root.groupedRows.length; ++i) {
                        var rowObj = root.groupedRows[i]
                        var rh = rowObj.isGroupHeader ? 36 : root.cellH
                        if (!rowObj.isGroupHeader && (ry + rh) >= y1 && ry <= y2 && rowObj.items) {
                            for (var c = 0; c < rowObj.items.length; ++c) {
                                var cx1 = 4 + c * (root.cellW)
                                var cx2 = cx1 + (root.cellW - 6)
                                if (cx2 >= x1 && cx1 <= x2 && rowObj.items[c].path) {
                                    paths.push(rowObj.items[c].path)
                                }
                            }
                        }
                        ry += rh + 2
                    }
                    Tabs.fileModel.selectByPaths(paths)
                }
            }
            onReleased: {
                draggingBand = false
                grpMarquee.visible = false
            }
        }

        Rectangle {
            id: grpMarquee
            visible: false
            z: 50
            color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.18)
            border.width: 1
            border.color: Theme.accent
            radius: 2
        }

        delegate: Item {
            width: groupedList.width - 12
            height: modelData.isGroupHeader ? 36 : root.cellH

            // Full-width Windows 11 collapsible group header
            Rectangle {
                visible: !!modelData.isGroupHeader
                anchors.fill: parent
                anchors.topMargin: 4
                radius: Theme.radiusSmall
                color: grpHdrMa.containsMouse ? Theme.subtleHover : "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 6
                    anchors.rightMargin: 8
                    spacing: 8

                    FluentIcons {
                        name: modelData.groupCollapsed ? "chevron_right" : "chevron_down"
                        width: 12; height: 12
                        color: Theme.accent
                    }
                    Text {
                        text: (modelData.groupLabel || "") + " (" + (modelData.groupCount || 0) + ")"
                        color: Theme.accent
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        height: 1
                        color: Theme.divider
                    }
                }

                MouseArea {
                    id: grpHdrMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: Tabs.fileModel.toggleGroupCollapsed(modelData.groupLabel)
                }
            }

            // Virtualized row of icon tiles underneath the group header
            Row {
                visible: !modelData.isGroupHeader
                anchors.fill: parent
                anchors.leftMargin: 4
                spacing: 6

                Repeater {
                    model: modelData.isGroupHeader ? [] : modelData.items

                    FileTileCard {
                        rowIndex: modelData.modelRow
                        itemName: modelData.name || ""
                        itemDisplayName: modelData.displayName || ""
                        itemPath: modelData.path || ""
                        itemIconKind: modelData.iconKind || "file"
                        itemExtension: modelData.extension || ""
                        itemTypeDescription: modelData.typeDescription || ""
                        itemSizeText: modelData.sizeText || ""
                        itemIsDir: !!modelData.isDir
                        itemIsHidden: !!modelData.isHidden
                        itemHasThumbnail: !!modelData.hasThumbnail
                        itemThumbnailUrl: modelData.thumbnailUrl || ""
                        itemSelected: (root.selectionTick >= 0) && Tabs.fileModel.isPathSelected(modelData.path || "")
                    }
                }
            }
        }
    }

    // Larger overlay editor for vertical icon modes so long names stay readable.
    FluentTextField {
        id: verticalRenameField
        visible: root.renamingPath.length > 0 && root.viewMode !== "tiles" && root.viewMode !== "small"
        z: 1000
        width: 240
        height: 34
        font.pixelSize: 15
        leftPadding: 8
        rightPadding: 8
        topPadding: 4
        bottomPadding: 4
        property string targetPath: ""
        property bool targetIsDir: false
        onAccepted: {
            var oldP = targetPath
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
