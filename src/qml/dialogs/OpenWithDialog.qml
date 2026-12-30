import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 440
    height: 520
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property string filePath: ""
    property bool defaultOnlyMode: false // true when opened from Properties -> Change...
    property string mimeType: ""
    property var allApps: []
    property var filteredApps: []
    property string selectedDesktopId: ""

    signal appLaunched(string appName)
    signal defaultChanged(string filePath, string appName)

    function openForFile(path, changeDefaultOnly) {
        if (!path) return
        filePath = path
        defaultOnlyMode = !!changeDefaultOnly
        mimeType = Platform.mimeTypeForFile(path)
        allApps = Platform.listApplicationsForFile(path)
        searchInput.text = ""
        selectedDesktopId = ""
        for (var i = 0; i < allApps.length; ++i) {
            if (allApps[i].isDefault) {
                selectedDesktopId = allApps[i].desktopId
                break
            }
        }
        if (!selectedDesktopId && allApps.length > 0) {
            selectedDesktopId = allApps[0].desktopId
        }
        applyFilter()
        open()
        searchInput.forceActiveFocus()
    }

    function applyFilter() {
        var q = searchInput.text.trim().toLowerCase()
        var out = []
        for (var i = 0; i < allApps.length; ++i) {
            var a = allApps[i]
            if (q.length === 0 ||
                a.name.toLowerCase().indexOf(q) >= 0 ||
                (a.comment && a.comment.toLowerCase().indexOf(q) >= 0) ||
                a.desktopId.toLowerCase().indexOf(q) >= 0) {
                out.push(a)
            }
        }
        filteredApps = out
    }

    function selectedAppObj() {
        for (var i = 0; i < allApps.length; ++i) {
            if (allApps[i].desktopId === selectedDesktopId) return allApps[i]
        }
        return null
    }

    function runChoice(setAsDefault) {
        var app = selectedAppObj()
        if (!app) return
        if (setAsDefault) {
            if (Platform.setDefaultApplicationForFile(filePath, app.desktopId)) {
                defaultChanged(filePath, app.name)
            }
        }
        if (!defaultOnlyMode) {
            Platform.openWithApplication(filePath, app.desktopId)
            appLaunched(app.name)
        }
        close()
    }

    background: Rectangle {
        color: Theme.dialogBg
        radius: Theme.radiusLarge
        border.width: 1
        border.color: Theme.strongBorder
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Header
        Rectangle {
            Layout.fillWidth: true
            height: 64
            color: Theme.tabBarBg
            radius: Theme.radiusLarge
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 8; color: Theme.tabBarBg }
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 1; color: Theme.divider }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 10
                spacing: 10

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        text: root.defaultOnlyMode ? "Select a default app" : "Select an app to open this file"
                        color: Theme.textPrimary
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }
                    Text {
                        Layout.fillWidth: true
                        text: root.mimeType
                        color: Theme.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                }
                FluentButton { iconName: "close"; iconSize: 11; width: 28; height: 28; onClicked: root.close() }
            }
        }

        // Body
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 14
            spacing: 10

            FluentTextField {
                id: searchInput
                Layout.fillWidth: true
                Layout.preferredHeight: 32
                placeholderText: "Filter installed applications..."
                onTextChanged: root.applyFilter()
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: Theme.inputBg
                radius: Theme.radiusMedium
                border.width: 1
                border.color: Theme.border
                clip: true

                ListView {
                    id: appList
                    anchors.fill: parent
                    anchors.margins: 4
                    clip: true
                    spacing: 2
                    model: root.filteredApps
                    ScrollBar.vertical: FluentScrollBar {}

                    delegate: Rectangle {
                        readonly property bool isSel: modelData.desktopId === root.selectedDesktopId
                        width: appList.width - 8
                        height: 46
                        radius: Theme.radiusSmall
                        color: isSel ? Theme.selectedBg : (appMa.containsMouse ? Theme.subtleHover : "transparent")
                        border.width: isSel ? 1 : 0
                        border.color: Theme.accent

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 10

                            Rectangle {
                                width: 30; height: 30; radius: Theme.radiusSmall
                                color: Theme.cardBg
                                border.width: 1; border.color: Theme.border
                                Text {
                                    anchors.centerIn: parent
                                    text: (modelData.name || "?").slice(0, 1).toUpperCase()
                                    color: Theme.accent
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Text {
                                        text: modelData.name
                                        color: Theme.textPrimary
                                        font.pixelSize: 13
                                        font.weight: isSel ? Font.DemiBold : Font.Normal
                                        elide: Text.ElideRight
                                    }
                                    Rectangle {
                                        visible: !!modelData.isDefault || !!modelData.isRecommended
                                        height: 16
                                        width: badgeTxt.implicitWidth + 10
                                        radius: 8
                                        color: modelData.isDefault
                                            ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.22)
                                            : Theme.cardBg
                                        Text {
                                            id: badgeTxt
                                            anchors.centerIn: parent
                                            text: modelData.isDefault ? "Default" : "Recommended"
                                            color: modelData.isDefault ? Theme.accent : Theme.textSecondary
                                            font.pixelSize: 10
                                        }
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.comment && modelData.comment.length > 0 ? modelData.comment : modelData.desktopId
                                    color: Theme.textTertiary
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        MouseArea {
                            id: appMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.selectedDesktopId = modelData.desktopId
                            onDoubleClicked: {
                                root.selectedDesktopId = modelData.desktopId
                                root.runChoice(root.defaultOnlyMode)
                            }
                        }
                    }
                }

                Text {
                    anchors.centerIn: parent
                    visible: root.filteredApps.length === 0
                    text: "No matching applications found."
                    color: Theme.textTertiary
                    font.pixelSize: 12
                }
            }
        }

        // Bottom Action Bar
        Rectangle {
            Layout.fillWidth: true
            height: 54
            color: Theme.tabBarBg
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 1; color: Theme.divider }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                spacing: 8

                Item { Layout.fillWidth: true }

                FluentButton {
                    visible: root.defaultOnlyMode
                    text: "Set default"
                    primary: true
                    width: 110
                    enabledState: root.selectedDesktopId.length > 0
                    onClicked: root.runChoice(true)
                }
                FluentButton {
                    visible: !root.defaultOnlyMode
                    text: "Always"
                    primary: true
                    width: 96
                    enabledState: root.selectedDesktopId.length > 0
                    onClicked: root.runChoice(true)
                }
                FluentButton {
                    visible: !root.defaultOnlyMode
                    text: "Just once"
                    width: 96
                    enabledState: root.selectedDesktopId.length > 0
                    onClicked: root.runChoice(false)
                }
                FluentButton {
                    text: "Cancel"
                    width: 82
                    onClicked: root.close()
                }
            }
        }
    }
}
