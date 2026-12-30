import QtQuick
import QtQuick.Layouts
import QtQuick.Window

Rectangle {
    id: root
    property var windowRef: null
    property var dragController: null
    property int draggingIndex: -1
    property int dropTargetIndex: -1
    property real dragOffsetX: 0
    property bool tearOffPending: false
    readonly property real computedTabWidth: Math.min(220, Math.max(120, (root.width - 210) / Math.max(1, Tabs.tabs.length)))
    readonly property real tabStride: computedTabWidth + 2
    height: Theme.tabBarHeight
    color: Theme.tabBarBg

    // Subtle bottom hairline under inactive tabs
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
        anchors.rightMargin: 0
        spacing: 2

        // Scrollable tabs strip (never pushes '+' or window buttons off-screen at 9+ tabs)
        Flickable {
            id: tabFlick
            Layout.fillHeight: true
            Layout.preferredWidth: Math.min(tabRow.implicitWidth, Math.max(120, root.width - 220))
            Layout.maximumWidth: Math.max(120, root.width - 220)
            contentWidth: tabRow.implicitWidth
            contentHeight: height
            clip: true
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds

            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: function(event) {
                    if (tabFlick.contentWidth <= tabFlick.width) return
                    var d = (event.angleDelta.y !== 0 ? event.angleDelta.y : event.angleDelta.x)
                    tabFlick.contentX = Math.max(0, Math.min(tabFlick.contentWidth - tabFlick.width, tabFlick.contentX - d * 0.5))
                    event.accepted = true
                }
            }

            Row {
                id: tabRow
                height: parent.height
                spacing: 2
                topPadding: 6

            Repeater {
                model: Tabs.tabs

                Item {
                    id: tabItem
                    readonly property bool isActive: modelData.active
                    readonly property bool isBeingDragged: root.draggingIndex === index
                    readonly property bool acceptsDrop: !modelData.path.startsWith("winex://")
                    readonly property bool isDropHover: root.dragController && root.dragController.dragActive &&
                                                        root.dragController.hoverDropPath === modelData.path && acceptsDrop
                    width: root.computedTabWidth
                    height: root.height - 6
                    z: isBeingDragged ? 20 : (isActive ? 2 : 1)

                    Connections {
                        target: root.dragController
                        function onDragMoved(gx, gy) {
                            if (!tabItem.acceptsDrop) return
                            var p = tabItem.mapFromItem(null, gx, gy)
                            if (p.x >= 0 && p.x <= tabItem.width && p.y >= 0 && p.y <= tabItem.height) {
                                root.dragController.setHoverDropTarget(modelData.path, modelData.title)
                            }
                        }
                    }

                    // Visual container gets the smooth drag Translate while tabItem & tabMa stay stationary (no coordinate feedback jitter!)
                    Item {
                        id: tabVisual
                        anchors.fill: parent
                        opacity: (tabItem.isBeingDragged && root.tearOffPending) ? 0.65 : 1.0

                        transform: Translate {
                            x: {
                                if (tabItem.isBeingDragged) {
                                    return root.tearOffPending ? 0 : root.dragOffsetX
                                }
                                if (root.draggingIndex < 0 || root.tearOffPending) return 0
                                if (root.draggingIndex < root.dropTargetIndex && index > root.draggingIndex && index <= root.dropTargetIndex) {
                                    return -root.tabStride
                                }
                                if (root.draggingIndex > root.dropTargetIndex && index >= root.dropTargetIndex && index < root.draggingIndex) {
                                    return root.tabStride
                                }
                                return 0
                            }
                            y: (tabItem.isBeingDragged && root.tearOffPending) ? 8 : 0
                            Behavior on x {
                                enabled: !tabItem.isBeingDragged
                                NumberAnimation { duration: 130; easing.type: Easing.OutCubic }
                            }
                        }

                        // Windows 11 rounded-top active tab surface
                        Rectangle {
                            anchors.fill: parent
                            anchors.bottomMargin: tabItem.isActive ? -1 : 3
                            radius: tabItem.isActive ? 7 : 5
                            color: tabItem.isDropHover
                                ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.28)
                                : ((tabItem.isActive || tabItem.isBeingDragged)
                                    ? Theme.toolbarBg
                                    : (tabMa.containsMouse ? Theme.subtleHover : "transparent"))
                            border.width: (tabItem.isActive || tabItem.isDropHover || tabItem.isBeingDragged) ? 1 : 0
                            border.color: (tabItem.isDropHover || tabItem.isBeingDragged) ? Theme.accent : Theme.border

                            // Flatten bottom corners of active tab so it merges seamlessly into NavigationBar
                            Rectangle {
                                visible: tabItem.isActive && !tabItem.isDropHover && !tabItem.isBeingDragged
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.leftMargin: 1
                                anchors.rightMargin: 1
                                height: 8
                                color: Theme.toolbarBg
                            }
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 6
                            anchors.bottomMargin: tabItem.isActive ? 0 : 2
                            spacing: 7

                            FluentIcons {
                                visible: modelData.iconKind !== "folder"
                                name: modelData.iconKind === "trash" ? "delete" : modelData.iconKind
                                width: 14; height: 14
                                color: tabItem.isActive ? Theme.accent : Theme.textSecondary
                            }

                            FileIcon {
                                visible: modelData.iconKind === "folder"
                                iconKind: "folder"
                                width: 16; height: 16
                            }

                            Text {
                                Layout.fillWidth: true
                                text: modelData.title
                                color: tabItem.isActive ? Theme.textPrimary : Theme.textSecondary
                                font.pixelSize: 13
                                font.weight: tabItem.isActive ? Font.Medium : Font.Normal
                                elide: Text.ElideRight
                            }

                            // Tab close button
                            Rectangle {
                                width: 22; height: 22
                                radius: Theme.radiusSmall
                                color: closeMa.containsMouse ? Theme.subtleHover : "transparent"

                                FluentIcons {
                                    anchors.centerIn: parent
                                    name: "close"
                                    width: 10; height: 10
                                    color: closeMa.containsMouse ? Theme.textPrimary : Theme.textSecondary
                                }

                                MouseArea {
                                    id: closeMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: Tabs.closeTab(index)
                                }
                            }
                        }
                    }

                    MouseArea {
                        id: tabMa
                        anchors.fill: parent
                        anchors.rightMargin: 28
                        hoverEnabled: true
                        preventStealing: true
                        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                        property real startRowX: 0
                        property real startRowY: 0
                        property bool startedTabDrag: false

                        onPressed: function(mouse) {
                            if (mouse.button !== Qt.LeftButton) return
                            var pt = mapToItem(tabRow, mouse.x, mouse.y)
                            startRowX = pt.x
                            startRowY = pt.y
                            startedTabDrag = false
                        }

                        onPositionChanged: function(mouse) {
                            if (!(mouse.buttons & Qt.LeftButton) || Tabs.tabs.length <= 1) return
                            var pt = mapToItem(tabRow, mouse.x, mouse.y)
                            var dx = pt.x - startRowX
                            var dy = pt.y - startRowY
                            if (!startedTabDrag && (Math.abs(dx) > 8 || Math.abs(dy) > 28)) {
                                startedTabDrag = true
                                root.draggingIndex = index
                                root.dropTargetIndex = index
                            }
                            if (startedTabDrag) {
                                var minDx = -index * root.tabStride
                                var maxDx = (Tabs.tabs.length - 1 - index) * root.tabStride
                                root.dragOffsetX = Math.max(minDx, Math.min(maxDx, dx))
                                root.dropTargetIndex = Math.max(0, Math.min(Tabs.tabs.length - 1, Math.round(index + dx / root.tabStride)))
                                root.tearOffPending = (Math.abs(dy) > 42)
                            }
                        }

                        onReleased: function(mouse) {
                            if (startedTabDrag) {
                                var fromIdx = root.draggingIndex
                                var toIdx = root.dropTargetIndex
                                var tearOff = root.tearOffPending
                                startedTabDrag = false
                                root.draggingIndex = -1
                                root.dropTargetIndex = -1
                                root.dragOffsetX = 0
                                root.tearOffPending = false
                                if (tearOff) {
                                    Tabs.detachTab(fromIdx)
                                } else if (toIdx >= 0 && toIdx !== fromIdx) {
                                    Tabs.moveTab(fromIdx, toIdx)
                                    Tabs.activeIndex = toIdx
                                }
                                return
                            }
                            if (mouse.button === Qt.MiddleButton) {
                                Tabs.closeTab(index)
                            } else if (mouse.button === Qt.LeftButton) {
                                Tabs.activeIndex = index
                            }
                        }

                        onCanceled: {
                            startedTabDrag = false
                            root.draggingIndex = -1
                            root.dropTargetIndex = -1
                            root.dragOffsetX = 0
                            root.tearOffPending = false
                        }
                    }
                }
            }
            }
        }

        // New Tab '+' button (always pinned visible outside the scrollable strip)
        Item {
            Layout.preferredWidth: 32
            Layout.fillHeight: true

            FluentButton {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: 2
                width: 28; height: 28
                iconName: "plus"
                iconSize: 13
                onClicked: Tabs.openTab("winex://thispc", true)
            }
        }

        // Draggable empty titlebar spacer (for frameless/CSD mode)
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            MouseArea {
                anchors.fill: parent
                onDoubleClicked: {
                    if (!windowRef) return
                    if (windowRef.visibility === Window.Maximized) windowRef.showNormal()
                    else windowRef.showMaximized()
                }
                onPressed: {
                    if (windowRef) windowRef.startSystemMove()
                }
            }
        }

        // Quick Theme / Mica toggle in titlebar right
        FluentButton {
            iconName: "sun"
            iconSize: 14
            width: 30; height: 28
            Layout.alignment: Qt.AlignVCenter
            onClicked: Settings.theme = (Settings.theme === "dark" ? "light" : "dark")
        }

        // Windows 11 style window buttons (also convenient on Hyprland)
        Row {
            Layout.fillHeight: true
            spacing: 0

            Rectangle {
                width: 44; height: root.height
                color: minMa.containsMouse ? Theme.subtleHover : "transparent"
                FluentIcons { anchors.centerIn: parent; name: "minimize"; width: 12; height: 12 }
                MouseArea {
                    id: minMa; anchors.fill: parent; hoverEnabled: true
                    onClicked: if (windowRef) windowRef.showMinimized()
                }
            }
            Rectangle {
                width: 44; height: root.height
                color: maxMa.containsMouse ? Theme.subtleHover : "transparent"
                FluentIcons { anchors.centerIn: parent; name: "maximize"; width: 11; height: 11 }
                MouseArea {
                    id: maxMa; anchors.fill: parent; hoverEnabled: true
                    onClicked: {
                        if (!windowRef) return
                        if (windowRef.visibility === Window.Maximized) windowRef.showNormal()
                        else windowRef.showMaximized()
                    }
                }
            }
            Rectangle {
                width: 44; height: root.height
                color: exitMa.containsMouse ? "#C42B1C" : "transparent"
                FluentIcons {
                    anchors.centerIn: parent; name: "close"; width: 11; height: 11
                    color: exitMa.containsMouse ? "#FFFFFF" : Theme.textPrimary
                }
                MouseArea {
                    id: exitMa; anchors.fill: parent; hoverEnabled: true
                    onClicked: if (windowRef) windowRef.close()
                }
            }
        }
    }
}
