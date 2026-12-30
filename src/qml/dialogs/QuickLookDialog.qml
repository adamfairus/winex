import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root
    modal: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(960, Overlay.overlay ? Overlay.overlay.width - 80 : 900)
    height: Math.min(680, Overlay.overlay ? Overlay.overlay.height - 80 : 620)
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property var preview: ({})
    property var modelItem: ({})
    property var archiveEntries: []
    property bool zoomActual: false

    signal openExternalRequested(string path)
    signal openWithRequested(string path)
    signal extractArchiveRequested(string path)
    signal stepRequested(int delta)

    function openForPath(path, itemMeta) {
        if (!path) return
        zoomActual = false
        modelItem = itemMeta || ({})
        preview = Platform.readFilePreview(path)
        if (preview.kind === "archive") {
            archiveEntries = Archives.listArchiveEntries(path, 80)
        } else {
            archiveEntries = []
        }
        if (!visible) open()
        keyTrap.forceActiveFocus()
    }

    background: Rectangle {
        color: Theme.dialogBg
        radius: Theme.radiusLarge
        border.width: 1
        border.color: Theme.strongBorder
    }

    FocusScope {
        id: keyTrap
        anchors.fill: parent
        focus: true

        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_Space || event.key === Qt.Key_Escape) {
                root.close()
                event.accepted = true
            } else if (event.key === Qt.Key_Right || event.key === Qt.Key_Down) {
                root.stepRequested(1)
                event.accepted = true
            } else if (event.key === Qt.Key_Left || event.key === Qt.Key_Up) {
                root.stepRequested(-1)
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                if (root.preview.path) {
                    root.close()
                    root.openExternalRequested(root.preview.path)
                }
                event.accepted = true
            }
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Top Preview Header
            Rectangle {
                Layout.fillWidth: true
                height: 48
                color: Theme.tabBarBg
                radius: Theme.radiusLarge
                Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 8; color: Theme.tabBarBg }
                Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 1; color: Theme.divider }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 10
                    spacing: 8

                    FileIcon {
                        iconKind: root.preview.iconKind || "file"
                        extension: root.preview.extension || ""
                        width: 20; height: 20
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text {
                            Layout.fillWidth: true
                            text: root.preview.name || ""
                            color: Theme.textPrimary
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            elide: Text.ElideMiddle
                        }
                        Text {
                            Layout.fillWidth: true
                            text: {
                                var parts = []
                                if (root.preview.typeDescription) parts.push(root.preview.typeDescription)
                                if (root.preview.sizeText) parts.push(root.preview.sizeText)
                                if (root.preview.width > 0 && root.preview.height > 0) parts.push(root.preview.width + " x " + root.preview.height)
                                else if (root.modelItem.dimensions) parts.push(root.modelItem.dimensions)
                                if (root.modelItem.durationText) parts.push(root.modelItem.durationText)
                                return parts.join("  •  ")
                            }
                            color: Theme.textSecondary
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }
                    }

                    FluentButton {
                        visible: root.preview.kind === "image"
                        text: root.zoomActual ? "Fit" : "100%"
                        onClicked: root.zoomActual = !root.zoomActual
                    }
                    FluentButton {
                        visible: root.preview.kind === "text"
                        iconName: "copy"
                        text: "Copy"
                        onClicked: Platform.copyTextToClipboard(root.preview.textContent || "")
                    }
                    FluentButton {
                        visible: root.preview.kind === "archive"
                        iconName: "archive"
                        text: "Extract All..."
                        primary: true
                        onClicked: {
                            var p = root.preview.path
                            root.close()
                            root.extractArchiveRequested(p)
                        }
                    }
                    FluentButton {
                        visible: !root.preview.isDir
                        text: "Open with"
                        onClicked: {
                            var p = root.preview.path
                            root.close()
                            root.openWithRequested(p)
                        }
                    }
                    FluentButton {
                        text: "Open"
                        primary: root.preview.kind !== "archive"
                        onClicked: {
                            var p = root.preview.path
                            root.close()
                            root.openExternalRequested(p)
                        }
                    }
                    FluentButton { iconName: "close"; iconSize: 11; width: 28; height: 28; onClicked: root.close() }
                }
            }

            // Main Preview Content
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: Theme.canvasBg
                clip: true

                // 1. IMAGE PREVIEW
                Flickable {
                    id: imgFlick
                    visible: root.preview.kind === "image"
                    anchors.fill: parent
                    contentWidth: root.zoomActual ? Math.max(width, imgView.implicitWidth) : width
                    contentHeight: root.zoomActual ? Math.max(height, imgView.implicitHeight) : height
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    ScrollBar.vertical: FluentScrollBar {}
                    ScrollBar.horizontal: FluentScrollBar { orientation: Qt.Horizontal }

                    Image {
                        id: imgView
                        width: root.zoomActual ? implicitWidth : Math.max(1, imgFlick.width - 32)
                        height: root.zoomActual ? implicitHeight : Math.max(1, imgFlick.height - 32)
                        x: Math.max(0, (imgFlick.contentWidth - width) / 2)
                        y: Math.max(0, (imgFlick.contentHeight - height) / 2)
                        source: (root.visible && root.preview.kind === "image") ? (root.preview.fileUrl || "") : ""
                        fillMode: Image.PreserveAspectFit
                        autoTransform: true
                        asynchronous: true
                        smooth: true
                    }
                }

                // 2. VIDEO / AUDIO PREVIEW (High-res cover/frame + metadata summary)
                ColumnLayout {
                    visible: root.preview.kind === "video" || root.preview.kind === "audio"
                    anchors.fill: parent
                    anchors.margins: 24
                    spacing: 16

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        Image {
                            id: mediaCover
                            anchors.fill: parent
                            visible: status === Image.Ready && implicitWidth > 0
                            source: (root.visible && (root.preview.kind === "video" || root.preview.kind === "audio") && root.modelItem.thumbnailUrl)
                                ? (root.modelItem.thumbnailUrl + "&s=960")
                                : ""
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                            smooth: true
                        }

                        FileIcon {
                            anchors.centerIn: parent
                            visible: !mediaCover.visible
                            width: 112; height: 112
                            iconKind: root.preview.iconKind || "video"
                            extension: root.preview.extension || ""
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 54
                        radius: Theme.radiusMedium
                        color: Theme.cardBg
                        border.width: 1
                        border.color: Theme.border

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 16

                            Text {
                                Layout.fillWidth: true
                                text: {
                                    var meta = []
                                    if (root.modelItem.artists) meta.push("Artists: " + root.modelItem.artists)
                                    if (root.modelItem.tags) meta.push("Tags: " + root.modelItem.tags)
                                    if (root.modelItem.year) meta.push("Year: " + root.modelItem.year)
                                    if (root.modelItem.mediaCreatedText) meta.push("Media created: " + root.modelItem.mediaCreatedText)
                                    return meta.length > 0 ? meta.join("   |   ") : (root.preview.mimeType || "")
                                }
                                color: Theme.textSecondary
                                font.pixelSize: 12
                                elide: Text.ElideRight
                            }
                            FluentButton {
                                text: root.preview.kind === "video" ? "Play Video" : "Play Audio"
                                primary: true
                                onClicked: {
                                    var p = root.preview.path
                                    root.close()
                                    root.openExternalRequested(p)
                                }
                            }
                        }
                    }
                }

                // 3. TEXT / CODE PREVIEW
                ScrollView {
                    visible: root.preview.kind === "text"
                    anchors.fill: parent
                    anchors.margins: 16
                    clip: true
                    ScrollBar.vertical: FluentScrollBar {}

                    TextArea {
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextArea.WrapAnywhere
                        text: root.preview.textContent || ""
                        color: Theme.textPrimary
                        font.family: "JetBrains Mono, Cascadia Mono, monospace"
                        font.pixelSize: 12
                        Keys.onPressed: function(event) {
                            if (event.key === Qt.Key_Space || event.key === Qt.Key_Escape) {
                                root.close()
                                event.accepted = true
                            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                var p = root.currentPath
                                root.close()
                                root.openExternalRequested(p)
                                event.accepted = true
                            }
                        }
                        background: Rectangle {
                            color: Theme.inputBg
                            radius: Theme.radiusMedium
                            border.width: 1
                            border.color: Theme.border
                        }
                    }
                }

                // 4. ARCHIVE CONTENTS PREVIEW
                ColumnLayout {
                    visible: root.preview.kind === "archive"
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 8

                    Text {
                        text: "Archive contents (" + root.archiveEntries.length + (root.archiveEntries.length >= 80 ? "+" : "") + " entries shown)"
                        color: Theme.textSecondary
                        font.pixelSize: 12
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
                            anchors.fill: parent
                            anchors.margins: 8
                            model: root.archiveEntries
                            spacing: 2
                            ScrollBar.vertical: FluentScrollBar {}
                            delegate: Text {
                                width: ListView.view.width - 12
                                text: modelData
                                color: Theme.textPrimary
                                font.family: "JetBrains Mono, monospace"
                                font.pixelSize: 12
                                elide: Text.ElideMiddle
                            }
                        }
                    }
                }

                // 5. GENERIC / FOLDER FALLBACK
                Column {
                    visible: root.preview.kind !== "image" && root.preview.kind !== "video" &&
                             root.preview.kind !== "audio" && root.preview.kind !== "text" &&
                             root.preview.kind !== "archive"
                    anchors.centerIn: parent
                    spacing: 12

                    FileIcon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 96; height: 96
                        iconKind: root.preview.iconKind || "file"
                        extension: root.preview.extension || ""
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: root.preview.name || ""
                        color: Theme.textPrimary
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: (root.preview.mimeType || "") + (root.preview.sizeText ? ("  •  " + root.preview.sizeText) : "")
                        color: Theme.textSecondary
                        font.pixelSize: 12
                    }
                }
            }

            // Bottom Hint Bar
            Rectangle {
                Layout.fillWidth: true
                height: 30
                color: Theme.tabBarBg
                Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 1; color: Theme.divider }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    Text {
                        text: {
                            var s = "← / → Prev/Next item   •   Enter Open   •   Space / Esc Close"
                            if (root.preview.kind === "text" && root.preview.lineCount > 0) {
                                s = root.preview.lineCount + " lines" + (root.preview.truncated ? " (truncated at 128 KB)" : "") + "   •   " + s
                            }
                            return s
                        }
                        color: Theme.textTertiary
                        font.pixelSize: 11
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        visible: (root.modelItem.tags || "").length > 0
                        text: "Tags: " + (root.modelItem.tags || "")
                        color: Theme.accent
                        font.pixelSize: 11
                    }
                }
            }
        }
    }
}
