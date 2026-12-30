import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    color: Theme.sidebarBg
    property var dragController: null

    property var activeDriveCtx: ({})

    FluentMenu {
        id: driveCtxMenu
        Column {
            spacing: 2
            FluentMenuItem {
                visible: !!root.activeDriveCtx.isMounted
                text: "Open"
                onTriggered: { driveCtxMenu.close(); Tabs.navigate(root.activeDriveCtx.mountPath) }
            }
            FluentMenuItem {
                visible: !!root.activeDriveCtx.isMounted
                text: "Open in new tab"
                onTriggered: { driveCtxMenu.close(); Tabs.openTab(root.activeDriveCtx.mountPath, false) }
            }
            FluentMenuItem {
                visible: !root.activeDriveCtx.isMounted && (root.activeDriveCtx.device || "").length > 0
                text: "Mount"
                iconName: "drive"
                onTriggered: { driveCtxMenu.close(); Drives.mountDevice(root.activeDriveCtx.device) }
            }
            FluentMenuItem {
                visible: !!root.activeDriveCtx.isMounted && !!root.activeDriveCtx.canEject
                text: "Eject (Safely Remove)"
                iconName: "eject"
                onTriggered: { driveCtxMenu.close(); Drives.ejectDevice(root.activeDriveCtx.device, root.activeDriveCtx.mountPath) }
            }
            FluentMenuItem {
                visible: !!root.activeDriveCtx.isMounted && !!root.activeDriveCtx.canEject
                text: "Unmount"
                onTriggered: { driveCtxMenu.close(); Drives.unmountDevice(root.activeDriveCtx.device) }
            }
            Rectangle { width: 200; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }
            FluentMenuItem {
                text: "Refresh drives"
                iconName: "refresh"
                onTriggered: { driveCtxMenu.close(); Drives.refresh() }
            }
        }
    }

    Rectangle {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        width: 1
        color: Theme.divider
    }

    ScrollView {
        id: navScroll
        anchors.fill: parent
        anchors.margins: 6
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical: FluentScrollBar {}

        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: function(event) {
                var flick = navScroll.contentItem
                if (!flick) return
                var isTouchpad = (event.device && event.device.type === PointerDevice.TouchPad && event.pixelDelta.y !== 0)
                var dy = isTouchpad
                    ? (event.pixelDelta.y * 1.6)
                    : (event.angleDelta.y !== 0 ? (event.angleDelta.y * 1.1) : (event.pixelDelta.y * 2.0))
                if (dy !== 0) {
                    var maxY = Math.max(0, flick.contentHeight - flick.height)
                    flick.contentY = Math.max(0, Math.min(maxY, flick.contentY - dy))
                }
                event.accepted = true
            }
        }

        Column {
            width: root.width - 12
            spacing: 2

            // Reusable Sidebar Item
            component NavItem: Rectangle {
                id: nav
                property string label: ""
                property string targetPath: ""
                property string iconName: ""
                property bool useFolderIcon: false
                property bool showPin: false
                property bool isDrive: false
                property var driveObj: ({})
                property bool active: targetPath.length > 0 && Tabs.currentPath === targetPath
                readonly property bool isMountedDrive: !isDrive || !!driveObj.isMounted
                readonly property bool acceptsDrop: targetPath.length > 0 && (!targetPath.startsWith("winex://") || targetPath === "winex://trash")
                readonly property bool isDropHover: root.dragController && root.dragController.dragActive &&
                                                    root.dragController.hoverDropPath === targetPath && acceptsDrop

                width: parent.width
                height: 28
                radius: Theme.radiusSmall
                color: isDropHover
                    ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.28)
                    : (active
                        ? (navMa.containsMouse ? Theme.selectedHoverBg : Theme.selectedBg)
                        : (navMa.containsMouse ? Theme.subtleHover : "transparent"))
                border.width: isDropHover ? 1 : 0
                border.color: Theme.accent

                DropArea {
                    anchors.fill: parent
                    enabled: nav.acceptsDrop
                    onDropped: function(drop) {
                        if (drop.hasUrls) {
                            var paths = []
                            for (var i = 0; i < drop.urls.length; ++i) {
                                var u = drop.urls[i].toString()
                                if (u.startsWith("file://")) paths.push(decodeURIComponent(u.slice(7)))
                            }
                            if (paths.length > 0) {
                                if (nav.targetPath === "winex://trash") FileOps.trashItems(paths)
                                else FileOps.moveItems(paths, nav.targetPath)
                            }
                        }
                    }
                }

                Connections {
                    target: root.dragController
                    function onDragMoved(gx, gy) {
                        if (!nav.acceptsDrop) return
                        var p = nav.mapFromItem(null, gx, gy)
                        if (p.x >= 0 && p.x <= nav.width && p.y >= 0 && p.y <= nav.height) {
                            root.dragController.setHoverDropTarget(nav.targetPath, nav.label)
                        }
                    }
                }

                // Windows 11 left accent pill
                Rectangle {
                    visible: nav.active
                    width: 3
                    height: 14
                    radius: 1.5
                    color: Theme.accent
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 6
                    spacing: 8

                    FluentIcons {
                        visible: !nav.useFolderIcon && nav.iconName.length > 0
                        name: nav.iconName
                        width: 14; height: 14
                        color: nav.active ? Theme.accent : (nav.isMountedDrive ? Theme.textPrimary : Theme.textTertiary)
                    }

                    FileIcon {
                        visible: nav.useFolderIcon
                        iconKind: "folder"
                        width: 15; height: 15
                    }

                    Text {
                        Layout.fillWidth: true
                        text: nav.label
                        color: nav.isMountedDrive ? Theme.textPrimary : Theme.textSecondary
                        font.pixelSize: 12
                        font.weight: nav.active ? Font.Medium : Font.Normal
                        elide: Text.ElideRight
                    }

                    FluentIcons {
                        visible: nav.showPin
                        name: "pin"
                        width: 10; height: 10
                        color: Theme.textTertiary
                    }

                    // Inline Eject button for removable mounted USB drives
                    FluentButton {
                        visible: nav.isDrive && !!nav.driveObj.isMounted && !!nav.driveObj.canEject
                        iconName: "eject"
                        iconSize: 11
                        width: 24; height: 24
                        z: 2
                        onClicked: Drives.ejectDevice(nav.driveObj.device, nav.driveObj.mountPath)
                    }
                }

                MouseArea {
                    id: navMa
                    anchors.fill: parent
                    z: -1
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
                    onClicked: function(mouse) {
                        if (mouse.button === Qt.RightButton) {
                            if (nav.isDrive) {
                                root.activeDriveCtx = nav.driveObj
                                var pt = mapToItem(root, mouse.x, mouse.y)
                                driveCtxMenu.x = Math.min(pt.x, root.width - 40)
                                driveCtxMenu.y = Math.min(pt.y, root.height - 160)
                                driveCtxMenu.open()
                            }
                            return
                        }
                        if (nav.isDrive && !nav.driveObj.isMounted) {
                            Drives.mountDevice(nav.driveObj.device)
                            return
                        }
                        if (mouse.button === Qt.MiddleButton && nav.targetPath.length > 0) {
                            Tabs.openTab(nav.targetPath, false)
                        } else if (mouse.button === Qt.LeftButton && nav.targetPath.length > 0) {
                            Tabs.navigate(nav.targetPath)
                        }
                    }
                }
            }

            // Quick Access / Pinned Folders + Recycle Bin at bottom
            Text {
                text: "Quick access"
                color: Theme.textTertiary
                font.pixelSize: 10
                font.weight: Font.Medium
                leftPadding: 10
                topPadding: 4
                bottomPadding: 2
            }

            Repeater {
                model: Settings.pinnedFolders

                NavItem {
                    label: {
                        var parts = modelData.split("/")
                        var last = parts[parts.length - 1]
                        return last.length > 0 ? last : modelData
                    }
                    targetPath: modelData
                    useFolderIcon: true
                    showPin: true
                }
            }

            NavItem { label: "Recycle Bin"; targetPath: "winex://trash"; iconName: "delete" }

            Rectangle { width: parent.width - 12; height: 1; color: Theme.divider; anchors.horizontalCenter: parent.horizontalCenter }

            // This PC & Mounted / Removable Drives
            Text {
                text: "This PC"
                color: Theme.textTertiary
                font.pixelSize: 10
                font.weight: Font.Medium
                leftPadding: 10
                topPadding: 6
                bottomPadding: 2
            }

            NavItem { label: "This PC"; targetPath: "winex://thispc"; iconName: "pc" }

            Repeater {
                model: Drives.drives

                NavItem {
                    label: modelData.name
                    targetPath: modelData.mountPath || ""
                    iconName: "drive"
                    isDrive: true
                    driveObj: modelData
                }
            }
        }
    }
}
