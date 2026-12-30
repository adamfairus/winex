import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Authentic Windows 11 "Choose Details" dialog (opened via Sort by -> More..., Group by -> More..., or Header -> More...)
Popup {
    id: root
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 440
    height: 550
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property var allItems: []
    property int selectedIdx: 0
    property string searchFilter: ""

    function openDialog() {
        allItems = Tabs.fileModel.chooseDetailsItems()
        selectedIdx = 0
        searchFilter = ""
        filterField.text = ""
        syncWidthInput()
        open()
    }

    function filteredIndices() {
        var out = []
        var q = searchFilter.trim().toLowerCase()
        for (var i = 0; i < allItems.length; ++i) {
            if (q.length === 0 || allItems[i].label.toLowerCase().indexOf(q) >= 0) {
                out.push(i)
            }
        }
        return out
    }

    function syncWidthInput() {
        if (selectedIdx >= 0 && selectedIdx < allItems.length) {
            widthField.text = String(allItems[selectedIdx].width || 120)
        } else {
            widthField.text = "0"
        }
    }

    function setChecked(realIdx, checked) {
        if (realIdx < 0 || realIdx >= allItems.length) return
        if (allItems[realIdx].locked) return
        var prevY = detailsList.contentY
        var copy = allItems.slice()
        copy[realIdx] = Object.assign({}, copy[realIdx], { checked: checked })
        allItems = copy
        Qt.callLater(function() { detailsList.contentY = Math.min(prevY, Math.max(0, detailsList.contentHeight - detailsList.height)) })
    }

    function moveSelected(delta) {
        if (searchFilter.trim().length > 0) return // disable reorder while filtered
        var target = selectedIdx + delta
        if (selectedIdx < 0 || target < 0 || target >= allItems.length) return
        var prevY = detailsList.contentY
        var copy = allItems.slice()
        var tmp = copy[selectedIdx]
        copy[selectedIdx] = copy[target]
        copy[target] = tmp
        allItems = copy
        selectedIdx = target
        syncWidthInput()
        Qt.callLater(function() {
            detailsList.contentY = Math.min(prevY, Math.max(0, detailsList.contentHeight - detailsList.height))
            detailsList.positionViewAtIndex(target, ListView.Contain)
        })
    }

    function updateSelectedWidth(valStr) {
        var w = parseInt(valStr)
        if (isNaN(w) || w < 40 || w > 900) return
        if (selectedIdx < 0 || selectedIdx >= allItems.length) return
        var prevY = detailsList.contentY
        var copy = allItems.slice()
        copy[selectedIdx] = Object.assign({}, copy[selectedIdx], { width: w })
        allItems = copy
        Qt.callLater(function() { detailsList.contentY = Math.min(prevY, Math.max(0, detailsList.contentHeight - detailsList.height)) })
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

        // Title bar
        Rectangle {
            Layout.fillWidth: true
            height: 40
            color: Theme.tabBarBg
            radius: Theme.radiusLarge
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 8; color: Theme.tabBarBg }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 6
                Text {
                    Layout.fillWidth: true
                    text: "Choose Details"
                    color: Theme.textPrimary
                    font.pixelSize: 13
                    font.weight: Font.Medium
                }
                FluentButton { iconName: "close"; iconSize: 11; width: 28; height: 28; onClicked: root.close() }
            }
        }

        // Body
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 16
            spacing: 10

            Text {
                Layout.fillWidth: true
                text: "Select the details you want to display for the items in this folder. Checked details also appear in Sort by and Group by."
                color: Theme.textSecondary
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }

            // Quick filter input
            FluentTextField {
                id: filterField
                Layout.fillWidth: true
                Layout.preferredHeight: 30
                placeholderText: "Filter details (e.g. Media created, Tags, Year, Bit rate)..."
                onTextChanged: root.searchFilter = text
            }

            Text {
                text: "Details:"
                color: Theme.textPrimary
                font.pixelSize: 12
            }

            // List + Side Action Buttons (Move Up / Move Down / Show / Hide)
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 12

                Rectangle {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 260
                    Layout.fillHeight: true
                    color: Theme.inputBg
                    radius: Theme.radiusSmall
                    border.width: 1
                    border.color: Theme.border
                    clip: true

                    ListView {
                        id: detailsList
                        anchors.fill: parent
                        anchors.margins: 4
                        model: root.filteredIndices()
                        clip: true
                        spacing: 1
                        ScrollBar.vertical: FluentScrollBar {}

                        delegate: Rectangle {
                            readonly property int realIdx: modelData
                            readonly property var entry: root.allItems[realIdx] || ({})
                            readonly property bool isSelected: root.selectedIdx === realIdx
                            width: detailsList.width - 8
                            height: 28
                            radius: 3
                            color: isSelected
                                ? Theme.selectedBg
                                : (rowMa.containsMouse ? Theme.subtleHover : "transparent")
                            border.width: isSelected ? 1 : 0
                            border.color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.5)

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 8

                                // Fluent checkbox
                                Rectangle {
                                    width: 16; height: 16; radius: 3
                                    color: entry.checked ? Theme.accent : "transparent"
                                    border.width: 1
                                    border.color: entry.checked ? Theme.accent : Theme.strongBorder
                                    opacity: entry.locked ? 0.65 : 1.0

                                    FluentIcons {
                                        anchors.centerIn: parent
                                        visible: !!entry.checked
                                        name: "check"
                                        width: 11; height: 11
                                        color: Theme.isDark ? "#000000" : "#FFFFFF"
                                        strokeWidth: 2.0
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            root.selectedIdx = realIdx
                                            root.setChecked(realIdx, !entry.checked)
                                            root.syncWidthInput()
                                        }
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: entry.label || ""
                                    color: Theme.textPrimary
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }
                            }

                            MouseArea {
                                id: rowMa
                                anchors.fill: parent
                                anchors.leftMargin: 28
                                hoverEnabled: true
                                onClicked: {
                                    root.selectedIdx = realIdx
                                    root.syncWidthInput()
                                }
                                onDoubleClicked: {
                                    root.selectedIdx = realIdx
                                    root.setChecked(realIdx, !entry.checked)
                                    root.syncWidthInput()
                                }
                            }
                        }
                    }
                }

                // Windows Explorer right-side action buttons
                Column {
                    Layout.preferredWidth: 104
                    Layout.maximumWidth: 104
                    Layout.alignment: Qt.AlignTop
                    spacing: 8

                    FluentButton {
                        width: 104; height: 30; active: enabledState
                        text: "Move Up"
                        enabledState: root.searchFilter.trim().length === 0 && root.selectedIdx > 0
                        onClicked: root.moveSelected(-1)
                    }
                    FluentButton {
                        width: 104; height: 30; active: enabledState
                        text: "Move Down"
                        enabledState: root.searchFilter.trim().length === 0 && root.selectedIdx >= 0 && root.selectedIdx < root.allItems.length - 1
                        onClicked: root.moveSelected(1)
                    }
                    FluentButton {
                        width: 104; height: 30; active: enabledState
                        text: "Show"
                        enabledState: root.selectedIdx >= 0 && root.selectedIdx < root.allItems.length && !root.allItems[root.selectedIdx].checked
                        onClicked: root.setChecked(root.selectedIdx, true)
                    }
                    FluentButton {
                        width: 104; height: 30; active: enabledState
                        text: "Hide"
                        enabledState: root.selectedIdx >= 0 && root.selectedIdx < root.allItems.length && !!root.allItems[root.selectedIdx].checked && !root.allItems[root.selectedIdx].locked
                        onClicked: root.setChecked(root.selectedIdx, false)
                    }
                }
            }

            // Width of selected column (in pixels)
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Text {
                    Layout.fillWidth: true
                    text: "Width of selected column (in pixels):"
                    color: Theme.textPrimary
                    font.pixelSize: 12
                }

                FluentTextField {
                    id: widthField
                    Layout.preferredWidth: 82
                    Layout.preferredHeight: 28
                    onTextEdited: root.updateSelectedWidth(text)
                }
            }
        }

        // Bottom OK | Cancel bar
        Rectangle {
            Layout.fillWidth: true
            height: 52
            color: Theme.tabBarBg
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 1; color: Theme.divider }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 8

                Item { Layout.fillWidth: true }

                FluentButton {
                    text: "OK"
                    primary: true
                    width: 88
                    onClicked: {
                        Tabs.fileModel.applyChooseDetails(root.allItems)
                        root.close()
                    }
                }
                FluentButton {
                    text: "Cancel"
                    width: 88
                    onClicked: root.close()
                }
            }
        }
    }
}
