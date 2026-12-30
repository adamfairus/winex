import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    color: Theme.canvasBg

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

    ScrollView {
        id: pcScroll
        anchors.fill: parent
        anchors.margins: 22
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical: FluentScrollBar {}

        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: function(event) {
                var flick = pcScroll.contentItem
                if (!flick) return
                var isTouchpad = (event.device && event.device.type === PointerDevice.TouchPad && event.pixelDelta.y !== 0)
                var dy = isTouchpad
                    ? (event.pixelDelta.y * 1.8)
                    : (event.angleDelta.y !== 0 ? (event.angleDelta.y * 1.3) : (event.pixelDelta.y * 2.2))
                if (dy !== 0) {
                    var maxY = Math.max(0, flick.contentHeight - flick.height)
                    flick.contentY = Math.max(0, Math.min(maxY, flick.contentY - dy))
                }
                event.accepted = true
            }
        }

        Column {
            width: root.width - 44
            spacing: 22

            // Section: Devices and drives (authentic Windows 11 storage bar cards + USB Mount/Eject)
            Column {
                width: parent.width
                spacing: 12

                RowLayout {
                    width: parent.width
                    spacing: 8
                    Text {
                        text: "Devices and drives (" + Drives.drives.length + ")"
                        color: Theme.textPrimary
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                    }
                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.divider }
                    FluentButton {
                        iconName: "refresh"
                        text: "Refresh"
                        onClicked: Drives.refresh()
                    }
                }

                Flow {
                    width: parent.width
                    spacing: 12

                    Repeater {
                        model: Drives.drives

                        Rectangle {
                            id: driveCard
                            width: 278
                            height: 80
                            radius: Theme.radiusMedium
                            color: cardMa.containsMouse ? Theme.subtleHover : "transparent"
                            border.width: 1
                            border.color: cardMa.containsMouse ? Theme.strongBorder : Theme.border

                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 12

                                // Windows 11 Drive graphic
                                Rectangle {
                                    width: 44; height: 44
                                    radius: Theme.radiusMedium
                                    color: Theme.cardBg
                                    border.width: 1
                                    border.color: Theme.border

                                    FluentIcons {
                                        anchors.centerIn: parent
                                        name: "drive"
                                        width: 24; height: 24
                                        color: !modelData.isMounted
                                            ? Theme.textTertiary
                                            : (modelData.isLowSpace ? Theme.driveLowSpace : Theme.accent)
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 4

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData.name
                                            color: Theme.textPrimary
                                            font.pixelSize: 13
                                            font.weight: Font.Medium
                                            elide: Text.ElideRight
                                        }
                                        FluentButton {
                                            visible: !!modelData.isMounted && !!modelData.canEject
                                            iconName: "eject"
                                            iconSize: 11
                                            width: 24; height: 22
                                            z: 2
                                            onClicked: Drives.ejectDevice(modelData.device, modelData.mountPath)
                                        }
                                    }

                                    // Authentic Windows 11 drive capacity bar (or unmounted placeholder)
                                    Rectangle {
                                        visible: !!modelData.isMounted && !modelData.isMtp
                                        Layout.fillWidth: true
                                        height: 12
                                        radius: 3
                                        color: Theme.isDark ? "#333333" : "#E5E5E5"
                                        border.width: 1
                                        border.color: Theme.border
                                        clip: true

                                        Rectangle {
                                            width: Math.max(4, parent.width * Math.min(1.0, modelData.usedRatio))
                                            height: parent.height
                                            radius: 2
                                            color: modelData.isLowSpace ? Theme.driveLowSpace : Theme.accent
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.summaryText
                                        color: Theme.textSecondary
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }
                                }
                            }

                            MouseArea {
                                id: cardMa
                                anchors.fill: parent
                                z: -1
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                cursorShape: Qt.PointingHandCursor
                                onClicked: function(mouse) {
                                    if (mouse.button === Qt.RightButton) {
                                        root.activeDriveCtx = modelData
                                        var pt = mapToItem(root, mouse.x, mouse.y)
                                        driveCtxMenu.x = Math.min(pt.x, root.width - 220)
                                        driveCtxMenu.y = Math.min(pt.y, root.height - 180)
                                        driveCtxMenu.open()
                                        return
                                    }
                                    if (!modelData.isMounted) Drives.mountDevice(modelData.device)
                                    else Tabs.navigate(modelData.mountPath)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
