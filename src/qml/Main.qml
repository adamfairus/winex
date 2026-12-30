import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window

ApplicationWindow {
    id: win
    visible: true
    width: 1240
    height: 780
    minimumWidth: 760
    minimumHeight: 480
    title: Tabs.currentTitle + " - File Explorer"
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"

    property string toastMessage: ""
    property string pendingRenamePath: ""
    property var trashItems: []
    property string typeAheadBuffer: ""
    readonly property var viewZoomOrder: ["extra_large", "large", "medium", "small", "tiles", "details"]
    property real wheelZoomAccum: 0

    function showToast(msg) {
        toastMessage = msg
        toastTimer.restart()
    }

    function handleCtrlWheelZoom(angleDeltaY, pixelDeltaY) {
        if (Tabs.isVirtualPage) return
        var delta = (angleDeltaY !== 0) ? angleDeltaY : (pixelDeltaY * 4)
        if (delta === 0) return
        if ((delta > 0 && wheelZoomAccum < 0) || (delta < 0 && wheelZoomAccum > 0)) {
            wheelZoomAccum = 0
        }
        wheelZoomAccum += delta
        wheelZoomResetTimer.restart()
        if (Math.abs(wheelZoomAccum) < 100) return

        var step = wheelZoomAccum > 0 ? 1 : -1
        wheelZoomAccum = 0

        var idx = viewZoomOrder.indexOf(Tabs.viewMode)
        if (idx < 0) idx = 1
        var next = Math.max(0, Math.min(viewZoomOrder.length - 1, idx - step))
        if (next !== idx) {
            Tabs.viewMode = viewZoomOrder[next]
        }
    }

    Timer {
        id: wheelZoomResetTimer
        interval: 350
        onTriggered: win.wheelZoomAccum = 0
    }

    Timer {
        id: toastTimer
        interval: 3500
        onTriggered: win.toastMessage = ""
    }

    Timer {
        id: typeAheadTimer
        interval: 750
        onTriggered: win.typeAheadBuffer = ""
    }

    // Unified Internal Drag & Drop Controller (Folder Rows/Tiles, Sidebar, Breadcrumb, Tab Bar)
    QtObject {
        id: dragCtrl
        property bool dragActive: false
        property var dragPaths: []
        property real dragX: 0
        property real dragY: 0
        property bool dragCopy: false
        property string hoverDropPath: ""
        property string hoverDropLabel: ""

        signal dragMoved(real gx, real gy)

        function beginDrag(paths, gx, gy, isCopy) {
            if (!paths || paths.length === 0) return
            dragPaths = paths
            dragX = gx
            dragY = gy
            dragCopy = isCopy
            hoverDropPath = ""
            hoverDropLabel = ""
            dragActive = true
        }

        function updateDrag(gx, gy, isCopy) {
            if (!dragActive) return
            dragX = gx
            dragY = gy
            dragCopy = isCopy
            hoverDropPath = ""
            hoverDropLabel = ""
            dragMoved(gx, gy)
        }

        function setHoverDropTarget(path, label) {
            hoverDropPath = path
            hoverDropLabel = label
        }

        function abortDrag() {
            dragActive = false
            hoverDropPath = ""
            hoverDropLabel = ""
            dragPaths = []
        }

        function finishDrag() {
            if (!dragActive) return
            var srcPaths = dragPaths
            var target = hoverDropPath
            var copyMode = dragCopy
            dragActive = false
            hoverDropPath = ""
            hoverDropLabel = ""
            dragPaths = []

            if (!target || srcPaths.length === 0) return
            if (target === "winex://trash") {
                FileOps.trashItems(srcPaths)
                return
            }
            if (target.startsWith("winex://")) return
            if (copyMode) FileOps.copyItems(srcPaths, target)
            else FileOps.moveItems(srcPaths, target)
        }
    }

    // Sync Theme singleton with persisted Settings
    Binding { target: Theme; property: "isDark"; value: Settings.theme !== "light" }
    Binding { target: Theme; property: "micaGlass"; value: Settings.micaGlass }
    Binding { target: Theme; property: "micaOpacity"; value: Settings.micaOpacity }
    Binding { target: Theme; property: "compactMode"; value: Settings.compactMode }

    Connections {
        target: FileOps
        function onOperationCompleted(summary) { win.showToast(summary) }
        function onOperationError(message) { win.showToast("Error: " + message) }
    }
    Connections {
        target: Archives
        function onArchiveCompleted(summary, outputPath, openWhenDone) {
            win.showToast(summary)
            if (openWhenDone && outputPath && outputPath.length > 0) {
                Tabs.navigate(outputPath)
            }
        }
        function onArchiveError(message) { win.showToast("Archive error: " + message) }
    }
    Connections {
        target: Drives
        function onDriveActionFinished(ok, message, mountedPath) {
            win.showToast(ok ? message : ("Drive error: " + message))
            if (ok && mountedPath && mountedPath.length > 0) {
                Tabs.navigate(mountedPath)
            }
        }
    }
    Connections {
        target: Undo
        function onOperationApplied(message) { win.showToast(message) }
        function onOperationFailed(error) { win.showToast("Undo error: " + error) }
    }
    Connections {
        target: Trash
        function onTrashChanged() { win.trashItems = Trash.listItemsVariant() }
        function onTrashError(message) { win.showToast("Recycle Bin error: " + message) }
    }
    Connections {
        target: Tabs
        function onActiveTabChanged() {
            if (Tabs.isTrash) win.trashItems = Trash.listItemsVariant()
            win.typeAheadBuffer = ""
        }
        function onSelectionRestored(row) {
            Qt.callLater(function() { win.ensureRowVisible(row, true) })
        }
        function onLoadingChanged() {
            if (Tabs.isLoading || win.pendingRenamePath.length === 0) return
            var p = win.pendingRenamePath
            win.pendingRenamePath = ""
            var row = Tabs.fileModel.rowForPath(p)
            if (row >= 0) {
                Tabs.fileModel.selectByPaths([p])
                win.ensureRowVisible(row, true)
                Qt.callLater(function() { win.doRename() })
            }
        }
    }

    function hasModalOpen() {
        return FileOps.conflictPending || propertiesDialog.visible || chooseDetailsDialog.visible ||
               customizeFolderDialog.visible || confirmDeleteDialog.visible ||
               openWithDialog.visible || extractDialog.visible || quickLookDialog.visible
    }

    // Helper: check if any text input or modal popup currently owns keyboard
    function isTypingInInput() {
        var fi = activeFocusItem
        if (fi && (fi instanceof TextInput || fi instanceof TextEdit)) return true
        if (hasModalOpen() || contextMenu.visible) return true
        return false
    }

    function ensureRowVisible(row, center) {
        if (row < 0) return
        if (Tabs.viewMode === "details") detailsView.ensureRowVisible(row, !!center)
        else iconGridView.ensureRowVisible(row, !!center)
    }

    // Action helpers
    function doCut() {
        var paths = Tabs.fileModel.selectedPaths()
        if (paths.length > 0) {
            Platform.copyFilesToClipboard(paths, true)
            showToast("Cut " + paths.length + " item(s)")
        }
    }
    function doCopy() {
        var paths = Tabs.fileModel.selectedPaths()
        if (paths.length > 0) {
            Platform.copyFilesToClipboard(paths, false)
            showToast("Copied " + paths.length + " item(s)")
        }
    }
    function doPaste() {
        if (Tabs.isVirtualPage) return
        var clip = Platform.readClipboardFiles()
        var paths = clip.paths || []
        if (paths.length === 0) return
        if (clip.isCut) FileOps.moveItems(paths, Tabs.currentPath)
        else FileOps.copyItems(paths, Tabs.currentPath)
    }
    function doRename() {
        var item = Tabs.fileModel.primarySelectedItem()
        if (!item.path) return
        if (Tabs.viewMode === "details") detailsView.startInlineRename(item.path)
        else iconGridView.startInlineRename(item.path)
    }
    function doTrash() {
        var paths = Tabs.fileModel.selectedPaths()
        if (paths.length > 0) FileOps.trashItems(paths)
    }
    function doPermanentDelete() {
        var paths = Tabs.fileModel.selectedPaths()
        if (paths.length > 0) {
            confirmDeleteDialog.targetPaths = paths
            confirmDeleteDialog.open()
        }
    }
    function doNewFolder() {
        if (Tabs.isVirtualPage) return
        var created = FileOps.createFolder(Tabs.currentPath, "New folder")
        if (created.length > 0) {
            win.pendingRenamePath = created
            showToast("Created folder")
        }
    }
    function doNewTextFile() {
        if (Tabs.isVirtualPage) return
        var created = FileOps.createTextFile(Tabs.currentPath, "New Text Document.txt")
        if (created.length > 0) {
            win.pendingRenamePath = created
            showToast("Created text document")
        }
    }
    function doProperties() {
        var paths = Tabs.fileModel.selectedPaths()
        if (paths.length > 0) propertiesDialog.openForPaths(paths)
        else if (!Tabs.isVirtualPage) propertiesDialog.openForPath(Tabs.currentPath)
    }
    function openPropertiesWithTab(path, tabIdx) {
        propertiesDialog.openForPath(path)
        propertiesDialog.currentTab = tabIdx
    }
    function openBgContextMenuDemo(subKey) {
        contextMenu.popupAt(340, 170, "", false, win.width, win.height)
        if (subKey && subKey.length > 0) {
            contextMenu.openSubmenu = subKey
            contextMenu.submenuY = 66
        }
    }
    function openChooseDetailsDemo() {
        chooseDetailsDialog.openDialog()
    }
    function openQuickLookDemo(path) {
        quickLookDialog.openForPath(path, Tabs.fileModel.primarySelectedItem())
    }
    function openOpenWithDemo(path) {
        openWithDialog.openForFile(path, false)
    }
    function doQuickLook() {
        var item = Tabs.fileModel.primarySelectedItem()
        if (!item.path) return
        if (quickLookDialog.visible) quickLookDialog.close()
        else quickLookDialog.openForPath(item.path, item)
    }
    function activateItem(path, isDir) {
        if (isDir) Tabs.navigate(path)
        else Platform.openFile(path)
    }

    // Windows 11 1:1 Global Keyboard Shortcuts
    Shortcut { sequence: "Ctrl+T"; onActivated: if (!win.hasModalOpen()) Tabs.openTab("winex://thispc", true) }
    Shortcut { sequence: "Ctrl+W"; onActivated: if (!win.hasModalOpen()) Tabs.closeTab(Tabs.activeIndex) }
    Shortcut { sequence: "Ctrl+Tab"; onActivated: if (!win.hasModalOpen()) Tabs.nextTab() }
    Shortcut { sequence: "Ctrl+Shift+Tab"; onActivated: if (!win.hasModalOpen()) Tabs.prevTab() }
    Shortcut { sequence: "Alt+Left"; onActivated: if (!win.hasModalOpen()) Tabs.goBack() }
    Shortcut { sequence: "Alt+Right"; onActivated: if (!win.hasModalOpen()) Tabs.goForward() }
    Shortcut { sequence: "Alt+Up"; onActivated: if (!win.hasModalOpen()) Tabs.goUp() }
    Shortcut { sequence: "Alt+D"; onActivated: if (!win.hasModalOpen()) navBar.focusAddressBar() }
    Shortcut { sequence: "Ctrl+L"; onActivated: if (!win.hasModalOpen()) navBar.focusAddressBar() }
    Shortcut { sequence: "Ctrl+F"; onActivated: if (!win.hasModalOpen()) navBar.focusSearchBox() }
    Shortcut { sequence: "F3"; onActivated: if (!win.hasModalOpen()) navBar.focusSearchBox() }
    Shortcut { sequence: "F5"; onActivated: if (!win.isTypingInInput()) Tabs.refresh() }
    Shortcut { sequence: "F2"; onActivated: if (!win.isTypingInInput()) win.doRename() }
    Shortcut { sequence: "Ctrl+C"; onActivated: if (!win.isTypingInInput()) win.doCopy() }
    Shortcut { sequence: "Ctrl+X"; onActivated: if (!win.isTypingInInput()) win.doCut() }
    Shortcut { sequence: "Ctrl+V"; onActivated: if (!win.isTypingInInput()) win.doPaste() }
    Shortcut { sequence: "Ctrl+Z"; onActivated: if (!win.isTypingInInput()) Undo.undo() }
    Shortcut { sequence: "Ctrl+Y"; onActivated: if (!win.isTypingInInput()) Undo.redo() }
    Shortcut { sequence: "Ctrl+Shift+N"; onActivated: if (!win.isTypingInInput()) win.doNewFolder() }
    Shortcut { sequence: "Ctrl+A"; onActivated: if (!win.isTypingInInput() && !Tabs.isVirtualPage) Tabs.fileModel.selectAll() }
    Shortcut { sequence: "Delete"; onActivated: if (!win.isTypingInInput()) win.doTrash() }
    Shortcut { sequence: "Shift+Delete"; onActivated: if (!win.isTypingInInput()) win.doPermanentDelete() }
    Shortcut { sequence: "Alt+Return"; onActivated: if (!win.isTypingInInput()) win.doProperties() }
    Shortcut { sequence: "Alt+Enter"; onActivated: if (!win.isTypingInInput()) win.doProperties() }

    // Main Windows 11 Rounded Frame + Keyboard Navigation & Type-Ahead Host
    Rectangle {
        id: frame
        anchors.fill: parent
        radius: win.visibility === Window.Maximized ? 0 : Theme.radiusLarge
        color: Theme.windowBg
        border.width: win.visibility === Window.Maximized ? 0 : 1
        border.color: Theme.strongBorder
        clip: true
        focus: true

        Keys.onPressed: function(event) {
            if (win.isTypingInInput()) return

            var shift = !!(event.modifiers & Qt.ShiftModifier)
            var ctrl = !!(event.modifiers & Qt.ControlModifier)
            var alt = !!(event.modifiers & Qt.AltModifier)

            if (event.key === Qt.Key_Backspace && !ctrl && !alt) {
                Tabs.goUp()
                event.accepted = true
                return
            }

            if (Tabs.isVirtualPage) return

            var cols = (Tabs.viewMode === "details") ? 1 : iconGridView.gridColumns
            if (event.key === Qt.Key_Down) {
                win.ensureRowVisible(Tabs.fileModel.moveGridVertical(1, cols, shift))
                event.accepted = true
            } else if (event.key === Qt.Key_Up) {
                win.ensureRowVisible(Tabs.fileModel.moveGridVertical(-1, cols, shift))
                event.accepted = true
            } else if (event.key === Qt.Key_Right && Tabs.viewMode !== "details") {
                win.ensureRowVisible(Tabs.fileModel.moveSelection(1, shift))
                event.accepted = true
            } else if (event.key === Qt.Key_Left && Tabs.viewMode !== "details") {
                win.ensureRowVisible(Tabs.fileModel.moveSelection(-1, shift))
                event.accepted = true
            } else if (event.key === Qt.Key_Home) {
                win.ensureRowVisible(Tabs.fileModel.jumpToEdge(false, shift))
                event.accepted = true
            } else if (event.key === Qt.Key_End) {
                win.ensureRowVisible(Tabs.fileModel.jumpToEdge(true, shift))
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                var it = Tabs.fileModel.primarySelectedItem()
                if (it.path) win.activateItem(it.path, it.isDir)
                event.accepted = true
            } else if (event.key === Qt.Key_Space && !ctrl && !alt && win.typeAheadBuffer.length === 0) {
                win.doQuickLook()
                event.accepted = true
            } else if (event.key === Qt.Key_Escape) {
                win.typeAheadBuffer = ""
                Tabs.fileModel.clearSelection()
                event.accepted = true
            } else if (!ctrl && !alt && event.text && event.text.length === 1 && event.text.charCodeAt(0) >= 32) {
                // Type-ahead jump!
                win.typeAheadBuffer += event.text
                typeAheadTimer.restart()
                var matchRow = Tabs.fileModel.findRowByPrefix(win.typeAheadBuffer)
                if (matchRow < 0 && win.typeAheadBuffer.length > 1) {
                    win.typeAheadBuffer = event.text
                    matchRow = Tabs.fileModel.findRowByPrefix(win.typeAheadBuffer)
                }
                if (matchRow >= 0) {
                    Tabs.fileModel.selectOnly(matchRow)
                    win.ensureRowVisible(matchRow)
                    win.showToast("Jump: " + win.typeAheadBuffer)
                }
                event.accepted = true
            }
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            ExplorerTabBar {
                Layout.fillWidth: true
                windowRef: win
                dragController: dragCtrl
            }

            NavigationBar {
                id: navBar
                Layout.fillWidth: true
                dragController: dragCtrl
                onFocusContentRequested: frame.forceActiveFocus()
            }

            CommandBar {
                Layout.fillWidth: true
                onNewFolderRequested: win.doNewFolder()
                onNewTextFileRequested: win.doNewTextFile()
                onCutRequested: win.doCut()
                onCopyRequested: win.doCopy()
                onPasteRequested: win.doPaste()
                onRenameRequested: win.doRename()
                onDeleteRequested: win.doTrash()
                onPropertiesRequested: win.doProperties()
                onOpenTerminalRequested: Platform.openInTerminal(Tabs.isVirtualPage ? Platform.homePath : Tabs.currentPath)
                onCustomizeFolderRequested: customizeFolderDialog.open()
                onChooseDetailsRequested: chooseDetailsDialog.openDialog()
            }

            SplitView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                orientation: Qt.Horizontal

                handle: Rectangle {
                    implicitWidth: 3
                    color: SplitHandle.hovered || SplitHandle.pressed ? Theme.accent : "transparent"
                    opacity: 0.45
                }

                NavigationPane {
                    SplitView.preferredWidth: 220
                    SplitView.minimumWidth: 160
                    SplitView.maximumWidth: 360
                    SplitView.fillHeight: true
                    dragController: dragCtrl
                }

                Item {
                    SplitView.fillWidth: true
                    SplitView.fillHeight: true

                    HomeView { anchors.fill: parent; visible: Tabs.isHome }
                    ThisPcView { anchors.fill: parent; visible: Tabs.isThisPc }

                    Rectangle {
                        anchors.fill: parent
                        visible: Tabs.isTrash
                        color: Theme.canvasBg

                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 16; spacing: 12
                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: "Recycle Bin (" + win.trashItems.length + " items)"; color: Theme.textPrimary; font.pixelSize: 15; font.weight: Font.DemiBold }
                                Item { Layout.fillWidth: true }
                                FluentButton {
                                    text: "Empty Recycle Bin"; iconName: "delete"; danger: true
                                    enabledState: win.trashItems.length > 0
                                    onClicked: { if (Trash.emptyAll()) win.showToast("Recycle Bin emptied") }
                                }
                            }
                            ListView {
                                Layout.fillWidth: true; Layout.fillHeight: true; clip: true
                                model: win.trashItems; spacing: 4
                                ScrollBar.vertical: FluentScrollBar {}
                                delegate: Rectangle {
                                    width: ListView.view.width - 8; height: 44; radius: Theme.radiusSmall
                                    color: trMa.containsMouse ? Theme.subtleHover : Theme.cardBg
                                    border.width: 1; border.color: Theme.border
                                    RowLayout {
                                        anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 8; spacing: 10
                                        FileIcon { iconKind: modelData.isDir ? "folder" : "file"; width: 20; height: 20 }
                                        ColumnLayout {
                                            Layout.fillWidth: true; spacing: 1
                                            Text { text: modelData.trashName; color: Theme.textPrimary; font.pixelSize: 13; elide: Text.ElideRight }
                                            Text { text: modelData.originalPath + "  |  " + modelData.deletionDate; color: Theme.textTertiary; font.pixelSize: 11; elide: Text.ElideMiddle }
                                        }
                                        FluentButton { text: "Restore"; onClicked: { if (Trash.restoreItem(modelData.trashName)) win.showToast("Restored " + modelData.trashName) } }
                                        FluentButton { iconName: "delete"; onClicked: Trash.deleteItemPermanently(modelData.trashName) }
                                    }
                                    MouseArea { id: trMa; anchors.fill: parent; z: -1; hoverEnabled: true }
                                }
                            }
                        }
                    }

                    DetailsView {
                        id: detailsView
                        anchors.fill: parent
                        visible: !Tabs.isVirtualPage && Tabs.viewMode === "details"
                        dragController: dragCtrl
                        onItemActivated: function(path, isDir) { frame.forceActiveFocus(); win.activateItem(path, isDir) }
                        onRenameCommitted: function(oldPath, newName) { FileOps.renameItem(oldPath, newName); frame.forceActiveFocus() }
                        onItemsDroppedOnFolder: function(paths, targetDir) { FileOps.moveItems(paths, targetDir) }
                        onContextMenuRequested: function(gx, gy, itemPath, isDir) {
                            contextMenu.popupAt(gx, gy, itemPath, isDir, win.width, win.height)
                        }
                        onChooseDetailsRequested: chooseDetailsDialog.openDialog()
                        onCtrlWheelZoom: function(ady, pdy) { win.handleCtrlWheelZoom(ady, pdy) }
                        onFocusRequested: frame.forceActiveFocus()
                    }

                    IconGridView {
                        id: iconGridView
                        anchors.fill: parent
                        visible: !Tabs.isVirtualPage && Tabs.viewMode !== "details"
                        viewMode: Tabs.viewMode
                        dragController: dragCtrl
                        onItemActivated: function(path, isDir) { frame.forceActiveFocus(); win.activateItem(path, isDir) }
                        onRenameCommitted: function(oldPath, newName) { FileOps.renameItem(oldPath, newName); frame.forceActiveFocus() }
                        onContextMenuRequested: function(gx, gy, itemPath, isDir) {
                            contextMenu.popupAt(gx, gy, itemPath, isDir, win.width, win.height)
                        }
                        onCtrlWheelZoom: function(ady, pdy) { win.handleCtrlWheelZoom(ady, pdy) }
                        onFocusRequested: frame.forceActiveFocus()
                    }
                }

                DetailsPane {
                    visible: Settings.showDetailsPane && !Tabs.isVirtualPage
                    SplitView.preferredWidth: 270
                    SplitView.minimumWidth: 220
                    SplitView.maximumWidth: 420
                    SplitView.fillHeight: true
                }
            }

            StatusBar {
                Layout.fillWidth: true
                statusMessage: win.toastMessage
                trashCount: win.trashItems.length
            }
        }

        // Floating Transfer Progress Overlay
        TransferProgressDialog {
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: 16
            anchors.bottomMargin: 36
            z: 80
        }

        // Floating Archive Compress / Extract Progress Card
        Rectangle {
            visible: Archives.busy
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: 16
            anchors.bottomMargin: FileOps.busy ? 176 : 36
            width: 340
            height: 92
            radius: Theme.radiusLarge
            color: Theme.flyoutBg
            border.width: 1
            border.color: Theme.strongBorder
            z: 82

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true
                    FluentIcons { name: "archive"; width: 15; height: 15; color: Theme.accent }
                    Text { Layout.fillWidth: true; text: Archives.title; color: Theme.textPrimary; font.pixelSize: 12; font.weight: Font.DemiBold; elide: Text.ElideRight }
                    FluentButton { iconName: "close"; iconSize: 10; width: 22; height: 22; onClicked: Archives.cancelCurrent() }
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 6
                    radius: 3
                    color: Theme.isDark ? "#333333" : "#E5E5E5"
                    clip: true
                    Rectangle {
                        width: Archives.progress >= 0 ? (parent.width * Math.min(1.0, Archives.progress)) : (parent.width * 0.4)
                        height: parent.height
                        radius: 3
                        color: Theme.accent
                    }
                }

                Text {
                    Layout.fillWidth: true
                    text: Archives.currentEntry
                    color: Theme.textSecondary
                    font.pixelSize: 11
                    elide: Text.ElideMiddle
                }
            }
        }

        // Windows 11 Floating Drag Ghost Pill
        Rectangle {
            visible: dragCtrl.dragActive
            x: Math.min(frame.width - width - 12, Math.max(12, dragCtrl.dragX + 14))
            y: Math.min(frame.height - height - 12, Math.max(12, dragCtrl.dragY + 14))
            width: dragPillRow.implicitWidth + 20
            height: 32
            radius: Theme.radiusMedium
            color: Theme.flyoutBg
            border.width: 1
            border.color: dragCtrl.hoverDropPath.length > 0 ? Theme.accent : Theme.strongBorder
            z: 120

            Row {
                id: dragPillRow
                anchors.centerIn: parent
                spacing: 8

                Rectangle {
                    width: 20; height: 20; radius: 10
                    color: Theme.accent
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        anchors.centerIn: parent
                        text: String(dragCtrl.dragPaths.length)
                        color: Theme.isDark ? "#000000" : "#FFFFFF"
                        font.pixelSize: 11
                        font.weight: Font.Bold
                    }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: {
                        var act = dragCtrl.hoverDropPath === "winex://trash"
                            ? "Recycle"
                            : (dragCtrl.dragCopy ? "Copy" : "Move")
                        return dragCtrl.hoverDropLabel.length > 0
                            ? (act + " to " + dragCtrl.hoverDropLabel)
                            : (act + " " + dragCtrl.dragPaths.length + (dragCtrl.dragPaths.length === 1 ? " item" : " items"))
                    }
                    color: Theme.textPrimary
                    font.pixelSize: 12
                }
            }
        }
    }

    // Dialogs & Context Menu
    ConflictDialog {}
    PropertiesDialog {
        id: propertiesDialog
        onChangeDefaultAppRequested: function(filePath) { openWithDialog.openForFile(filePath, true) }
    }
    CustomizeFolderDialog { id: customizeFolderDialog }
    ChooseDetailsDialog { id: chooseDetailsDialog }
    OpenWithDialog {
        id: openWithDialog
        onAppLaunched: function(appName) { win.showToast("Opening with " + appName) }
        onDefaultChanged: function(filePath, appName) { win.showToast("Default app set to " + appName) }
    }
    ExtractDialog { id: extractDialog }
    QuickLookDialog {
        id: quickLookDialog
        onOpenExternalRequested: function(path) { Platform.openFile(path) }
        onOpenWithRequested: function(path) { openWithDialog.openForFile(path, false) }
        onExtractArchiveRequested: function(path) { extractDialog.openForArchive(path) }
        onStepRequested: function(delta) {
            var nextRow = Tabs.fileModel.moveSelection(delta, false)
            if (nextRow >= 0) {
                win.ensureRowVisible(nextRow)
                var nextItem = Tabs.fileModel.primarySelectedItem()
                if (nextItem.path) quickLookDialog.openForPath(nextItem.path, nextItem)
            }
        }
    }
    ConfirmDeleteDialog {
        id: confirmDeleteDialog
        onConfirmed: function(paths) { FileOps.deletePermanently(paths) }
    }
    ContextMenuOverlay {
        id: contextMenu
        onOpenRequested: win.activateItem(itemPath, itemIsDir)
        onQuickLookRequested: win.doQuickLook()
        onOpenNewTabRequested: Tabs.openTab(itemPath, false)
        onOpenWithAppRequested: function(desktopId, appName) {
            Platform.openWithApplication(itemPath, desktopId)
            win.showToast("Opening with " + appName)
        }
        onChooseAnotherAppRequested: openWithDialog.openForFile(itemPath, false)
        onExtractAllRequested: extractDialog.openForArchive(itemPath)
        onExtractHereRequested: {
            if (!Tabs.isVirtualPage) Archives.extractArchive(itemPath, Tabs.currentPath, false)
        }
        onCompressZipRequested: {
            var sel = Tabs.fileModel.selectedPaths()
            if (sel.length === 0 && itemPath.length > 0) sel = [itemPath]
            if (sel.length > 0) Archives.compressToZip(sel)
        }
        onCutRequested: win.doCut()
        onCopyRequested: win.doCopy()
        onPasteRequested: win.doPaste()
        onRenameRequested: win.doRename()
        onDeleteRequested: win.doTrash()
        onPermanentDeleteRequested: win.doPermanentDelete()
        onCopyPathRequested: {
            var paths = Tabs.fileModel.selectedPaths()
            if (paths.length > 0) {
                Platform.copyPathsAsText(paths)
                win.showToast("Copied path to clipboard")
            }
        }
        onPinToggleRequested: {
            if (Settings.isPinned(itemPath)) Settings.unpinFolder(itemPath)
            else Settings.pinFolder(itemPath)
        }
        onNewFolderRequested: win.doNewFolder()
        onNewTextFileRequested: win.doNewTextFile()
        onOpenTerminalRequested: Platform.openInTerminal(itemIsDir ? itemPath : Tabs.currentPath)
        onPropertiesRequested: {
            var sel = Tabs.fileModel.selectedPaths()
            if (sel.length > 1) propertiesDialog.openForPaths(sel)
            else propertiesDialog.openForPath(itemPath)
        }
        onFolderPropertiesRequested: if (!Tabs.isVirtualPage) propertiesDialog.openForPath(Tabs.currentPath)
        onRefreshRequested: Tabs.refresh()
        onCustomizeFolderRequested: customizeFolderDialog.open()
        onChooseDetailsRequested: chooseDetailsDialog.openDialog()
    }

    MouseArea {
        width: 6; anchors { top: parent.top; bottom: parent.bottom; right: parent.right }
        cursorShape: Qt.SizeHorCursor
        onPressed: win.startSystemResize(Qt.RightEdge)
    }
    MouseArea {
        height: 6; anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        cursorShape: Qt.SizeVerCursor
        onPressed: win.startSystemResize(Qt.BottomEdge)
    }
    MouseArea {
        width: 12; height: 12; anchors { right: parent.right; bottom: parent.bottom }
        cursorShape: Qt.SizeFDiagCursor
        onPressed: win.startSystemResize(Qt.RightEdge | Qt.BottomEdge)
    }
}
