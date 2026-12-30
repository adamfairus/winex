import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 468
    height: 585
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property bool isMulti: false
    property var targetPaths: []
    property string batchKey: ""
    property var info: ({})
    property string folderStatsText: ""
    property string multiSizeText: ""
    property string multiDiskText: ""
    property var detailSections: []
    property bool loadingDetails: false
    property int currentTab: 0 // 0=General, 1=Security (single only), 2=Details
    property var pendingDetailEdits: ({})
    property bool dirty: false
    property string statusNote: ""

    property bool uR: true; property bool uW: true; property bool uX: false
    property bool gR: true; property bool gW: false; property bool gX: false
    property bool oR: true; property bool oW: false; property bool oX: false

    signal changeDefaultAppRequested(string filePath)

    component FluentCheckBox: Item {
        id: fcb
        property string text: ""
        property bool checked: false
        property bool enabledState: true
        signal toggled(bool nowChecked)

        implicitWidth: cbRow.implicitWidth
        implicitHeight: 24
        opacity: enabledState ? 1.0 : 0.45

        Row {
            id: cbRow
            anchors.verticalCenter: parent.verticalCenter
            spacing: 7

            Rectangle {
                width: 16; height: 16; radius: 3
                anchors.verticalCenter: parent.verticalCenter
                color: fcb.checked ? Theme.accent : (cbMa.containsMouse ? Theme.subtleHover : "transparent")
                border.width: 1
                border.color: fcb.checked ? Theme.accent : Theme.strongBorder

                FluentIcons {
                    anchors.centerIn: parent
                    visible: fcb.checked
                    name: "check"
                    width: 11; height: 11
                    color: Theme.isDark ? "#000000" : "#FFFFFF"
                    strokeWidth: 2.0
                }
            }

            Text {
                visible: fcb.text.length > 0
                text: fcb.text
                color: Theme.textPrimary
                font.pixelSize: 12
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        MouseArea {
            id: cbMa
            anchors.fill: parent
            hoverEnabled: true
            enabled: fcb.enabledState
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                fcb.checked = !fcb.checked
                fcb.toggled(fcb.checked)
            }
        }
    }

    function syncPermBoxesFromOctal(mode, updateField) {
        uR = (mode & 0o400) !== 0; uW = (mode & 0o200) !== 0; uX = (mode & 0o100) !== 0
        gR = (mode & 0o040) !== 0; gW = (mode & 0o020) !== 0; gX = (mode & 0o010) !== 0
        oR = (mode & 0o004) !== 0; oW = (mode & 0o002) !== 0; oX = (mode & 0o001) !== 0
        if (updateField !== false) {
            octalField.text = mode.toString(8).padStart(3, "0")
        }
    }

    function currentOctalFromBoxes() {
        return (uR?0o400:0) | (uW?0o200:0) | (uX?0o100:0) |
               (gR?0o040:0) | (gW?0o020:0) | (gX?0o010:0) |
               (oR?0o004:0) | (oW?0o002:0) | (oX?0o001:0)
    }

    function openForPath(path) {
        openForPaths([path])
    }

    function openForPaths(paths) {
        if (!paths || paths.length === 0) return
        targetPaths = paths
        isMulti = paths.length > 1
        currentTab = 0
        pendingDetailEdits = ({})
        dirty = false
        statusNote = ""
        detailSections = []
        loadingDetails = true

        if (!isMulti) {
            var p = paths[0]
            batchKey = ""
            info = Platform.inspectProperties(p)
            nameField.text = info.name || ""
            readOnlyBox.checked = !!info.isReadOnly
            hiddenBox.checked = !!info.isHidden
            syncPermBoxesFromOctal(info.permissionsOctal || 0o644)
            folderStatsText = info.isDir ? "Calculating..." : ""
            open()
            if (info.isDir) Platform.calculateFolderSizeAsync(p)
            Platform.inspectMediaDetailsAsync(p)
        } else {
            info = Platform.inspectMultipleProperties(paths)
            batchKey = info.batchKey || ""
            multiSizeText = info.sizeText || ""
            multiDiskText = info.sizeOnDiskText || ""
            readOnlyBox.checked = !!info.isReadOnly
            hiddenBox.checked = !!info.isHidden
            open()
            if (info.hasFolders) Platform.calculateMultipleSizesAsync(paths)
            Platform.inspectMultipleMediaDetailsAsync(paths)
        }
    }

    function recordDetailEdit(key, value) {
        var copy = Object.assign({}, pendingDetailEdits)
        copy[key] = value
        pendingDetailEdits = copy
        dirty = true
    }

    function applyChanges(closeAfter) {
        var editKeys = Object.keys(pendingDetailEdits)
        if (!isMulti) {
            var targetPath = info.path
            if (!targetPath) return

            var desiredName = nameField.text.trim()
            if (desiredName.length > 0 && desiredName !== info.name) {
                if (!FileOps.renameItem(targetPath, desiredName)) {
                    statusNote = "Failed to rename item."
                    return
                }
                targetPath = (info.location === "/") ? ("/" + desiredName) : (info.location + "/" + desiredName)
                info = Platform.inspectProperties(targetPath)
            }

            var attrErr = ""
            var desiredMode = currentOctalFromBoxes()
            var modeChanged = (desiredMode !== (info.permissionsOctal & 0o777))
            var roChanged = (readOnlyBox.checked !== !!info.isReadOnly)
            if (modeChanged) {
                if (!Platform.setPermissionsOctal(targetPath, desiredMode)) {
                    attrErr = "Failed to update permissions."
                }
            }
            if (roChanged && !modeChanged) {
                if (!Platform.setReadOnly(targetPath, readOnlyBox.checked)) {
                    attrErr = "Failed to update Read-only attribute."
                }
            } else if (roChanged && modeChanged) {
                if (!Platform.setReadOnly(targetPath, readOnlyBox.checked)) {
                    attrErr = "Failed to update Read-only attribute."
                }
            }
            if (!!info.canToggleHidden && hiddenBox.checked !== !!info.isHidden) {
                if (!Platform.setHidden(targetPath, hiddenBox.checked)) {
                    attrErr = attrErr.length > 0 ? (attrErr + " Failed to update Hidden attribute.") : "Failed to update Hidden attribute."
                }
            }

            if (editKeys.length > 0) {
                var ok = Platform.saveMediaDetails(targetPath, pendingDetailEdits)
                if (!ok) return
                pendingDetailEdits = ({})
            }

            info = Platform.inspectProperties(targetPath)
            syncPermBoxesFromOctal(info.permissionsOctal || 0o644)
            readOnlyBox.checked = !!info.isReadOnly
            hiddenBox.checked = !!info.isHidden
            dirty = false
            if (attrErr.length > 0) {
                statusNote = attrErr
                return
            }
            statusNote = "Changes saved"
            Platform.inspectMediaDetailsAsync(targetPath)
        } else {
            var mErr = ""
            if (readOnlyBox.checked !== !!info.isReadOnly) {
                if (!Platform.setMultipleReadOnly(targetPaths, readOnlyBox.checked)) {
                    mErr = "Some files failed to update Read-only attribute."
                }
            }
            if (!!info.canToggleHidden && hiddenBox.checked !== !!info.isHidden) {
                if (!Platform.setMultipleHidden(targetPaths, hiddenBox.checked)) {
                    mErr = mErr.length > 0 ? (mErr + " Some files failed to update Hidden attribute.") : "Some files failed to update Hidden attribute."
                }
            }
            if (editKeys.length > 0) {
                var mok = Platform.saveMultipleMediaDetails(targetPaths, pendingDetailEdits)
                if (!mok) return
                pendingDetailEdits = ({})
            }
            info = Platform.inspectMultipleProperties(targetPaths)
            readOnlyBox.checked = !!info.isReadOnly
            hiddenBox.checked = !!info.isHidden
            dirty = false
            if (mErr.length > 0) {
                statusNote = mErr
                return
            }
            Platform.inspectMultipleMediaDetailsAsync(targetPaths)
        }

        if (closeAfter) root.close()
    }

    Connections {
        target: Platform
        function onFolderSizeCalculated(path, totalBytes, fileCount, folderCount) {
            if (!root.isMulti && root.info.path === path) {
                root.folderStatsText = Platform.formatSize(totalBytes) +
                    " (" + Platform.formatExactBytes(totalBytes) + " bytes) - " +
                    fileCount + " Files, " + folderCount + " Folders"
            }
        }
        function onMultipleSizesCalculated(key, totalBytes, totalDisk, fileCount, folderCount) {
            if (root.isMulti && root.batchKey === key) {
                root.multiSizeText = Platform.formatSize(totalBytes) + " (" + Platform.formatExactBytes(totalBytes) + " bytes)"
                root.multiDiskText = Platform.formatSize(totalDisk) + " (" + Platform.formatExactBytes(totalDisk) + " bytes)"
            }
        }
        function onMediaDetailsReady(path, sections) {
            if (!root.isMulti && root.info.path === path) {
                root.detailSections = sections
                root.loadingDetails = false
            }
        }
        function onMultipleMediaDetailsReady(key, sections) {
            if (root.isMulti && root.batchKey === key) {
                root.detailSections = sections
                root.loadingDetails = false
            }
        }
        function onMetadataSaved(path, ok, message) {
            if (!root.isMulti && root.info.path === path) {
                root.statusNote = message
                if (ok) Platform.inspectMediaDetailsAsync(path)
            }
        }
        function onMultipleMetadataSaved(paths, ok, message) {
            if (root.isMulti) {
                root.statusNote = message
                if (ok) Platform.inspectMultipleMediaDetailsAsync(root.targetPaths)
            }
        }
        function onDefaultAppChanged(path, mimeType, desktopId) {
            if (!root.isMulti && root.info.path === path) {
                root.info = Platform.inspectProperties(path)
                root.statusNote = "Default app updated"
            }
        }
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

        // Title Bar
        Rectangle {
            Layout.fillWidth: true
            height: 40
            color: Theme.tabBarBg
            radius: Theme.radiusLarge
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 8; color: Theme.tabBarBg }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 6
                spacing: 8

                Item {
                    width: 18; height: 18
                    Image {
                        id: propTitleIcon
                        anchors.fill: parent
                        visible: !root.isMulti && !!root.info.hasCustomIcon && status === Image.Ready && implicitWidth > 0
                        source: (!root.isMulti && !!root.info.hasCustomIcon) ? (root.info.thumbnailUrl + "&s=48") : ""
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        smooth: true
                        mipmap: true
                    }
                    FileIcon {
                        anchors.fill: parent
                        visible: !propTitleIcon.visible
                        iconKind: root.isMulti ? "folder" : (root.info.iconKind || "file")
                        extension: root.isMulti ? "" : (root.info.extension || "")
                    }
                }
                Text {
                    Layout.fillWidth: true
                    text: root.isMulti
                        ? ((root.info.count || 0) + " Items Properties")
                        : ((root.info.baseName || root.info.name || "") + " Properties")
                    color: Theme.textPrimary
                    font.pixelSize: 13
                    elide: Text.ElideRight
                }
                FluentButton { iconName: "close"; iconSize: 11; width: 28; height: 28; onClicked: root.close() }
            }
        }

        // Tab Strip: General | Security (single) | Details
        Rectangle {
            Layout.fillWidth: true
            height: 36
            color: Theme.tabBarBg
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 1; color: Theme.divider }

            Row {
                anchors.left: parent.left
                anchors.leftMargin: 14
                anchors.bottom: parent.bottom
                spacing: 2

                Repeater {
                    model: root.isMulti
                        ? [{ label: "General", idx: 0 }, { label: "Details", idx: 2 }]
                        : [{ label: "General", idx: 0 }, { label: "Security", idx: 1 }, { label: "Details", idx: 2 }]

                    Rectangle {
                        readonly property bool isSel: root.currentTab === modelData.idx
                        width: tabTxt.implicitWidth + 24
                        height: isSel ? 30 : 27
                        anchors.bottom: parent.bottom
                        radius: Theme.radiusSmall
                        color: isSel ? Theme.dialogBg : (tMa.containsMouse ? Theme.subtleHover : "transparent")
                        border.width: isSel ? 1 : 0
                        border.color: Theme.divider

                        Rectangle {
                            visible: isSel
                            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                            anchors.leftMargin: 1; anchors.rightMargin: 1; anchors.bottomMargin: -1
                            height: 4; color: Theme.dialogBg
                        }

                        Text {
                            id: tabTxt
                            anchors.centerIn: parent
                            text: modelData.label
                            color: isSel ? Theme.textPrimary : Theme.textSecondary
                            font.pixelSize: 12
                            font.weight: isSel ? Font.Medium : Font.Normal
                        }

                        MouseArea {
                            id: tMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: root.currentTab = modelData.idx
                        }
                    }
                }
            }
        }

        // Tab Body
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            // ============== TAB 0: GENERAL ==============
            ScrollView {
                anchors.fill: parent
                anchors.margins: 18
                visible: root.currentTab === 0
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical: FluentScrollBar {}

                ColumnLayout {
                    width: root.width - 36
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 14

                        Item {
                            width: 40; height: 40
                            Image {
                                id: propGeneralIcon
                                anchors.fill: parent
                                visible: !root.isMulti && !!root.info.hasCustomIcon && status === Image.Ready && implicitWidth > 0
                                source: (!root.isMulti && !!root.info.hasCustomIcon) ? (root.info.thumbnailUrl + "&s=96") : ""
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                                smooth: true
                                mipmap: true
                            }
                            FileIcon {
                                anchors.fill: parent
                                visible: !propGeneralIcon.visible
                                iconKind: root.isMulti ? "folder" : (root.info.iconKind || "file")
                                extension: root.isMulti ? "" : (root.info.extension || "")
                            }
                        }
                        FluentTextField {
                            id: nameField
                            visible: !root.isMulti
                            Layout.fillWidth: true
                            Layout.preferredHeight: 30
                            onTextEdited: root.dirty = true
                        }
                        Text {
                            visible: root.isMulti
                            Layout.fillWidth: true
                            text: root.info.summaryTitle || ""
                            color: Theme.textPrimary
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                        }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.divider }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2; columnSpacing: 16; rowSpacing: 8

                        Text { text: root.isMulti ? "Type:" : "Type of file:"; color: Theme.textSecondary; font.pixelSize: 12; Layout.preferredWidth: 96 }
                        Text { Layout.fillWidth: true; text: root.info.typeOfFile || ""; color: Theme.textPrimary; font.pixelSize: 12; wrapMode: Text.WrapAnywhere }

                        Text { visible: !root.isMulti && !root.info.isDir; text: "Opens with:"; color: Theme.textSecondary; font.pixelSize: 12; Layout.preferredWidth: 96 }
                        RowLayout {
                            visible: !root.isMulti && !root.info.isDir
                            Layout.fillWidth: true
                            spacing: 8
                            Text { Layout.fillWidth: true; text: root.info.opensWith || ""; color: Theme.textPrimary; font.pixelSize: 12; elide: Text.ElideRight }
                            FluentButton {
                                text: "Change..."
                                height: 26
                                onClicked: root.changeDefaultAppRequested(root.info.path)
                            }
                        }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.divider }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2; columnSpacing: 16; rowSpacing: 8

                        Text { text: "Location:"; color: Theme.textSecondary; font.pixelSize: 12; Layout.preferredWidth: 96 }
                        Text { Layout.fillWidth: true; text: root.info.location || ""; color: Theme.textPrimary; font.pixelSize: 12; wrapMode: Text.WrapAnywhere }

                        Text { text: "Size:"; color: Theme.textSecondary; font.pixelSize: 12; Layout.preferredWidth: 96 }
                        Text {
                            Layout.fillWidth: true
                            text: root.isMulti ? root.multiSizeText : (root.info.isDir ? root.folderStatsText : (root.info.sizeText || ""))
                            color: Theme.textPrimary; font.pixelSize: 12; wrapMode: Text.WrapAnywhere
                        }

                        Text { visible: root.isMulti || !root.info.isDir; text: "Size on disk:"; color: Theme.textSecondary; font.pixelSize: 12; Layout.preferredWidth: 96 }
                        Text {
                            visible: root.isMulti || !root.info.isDir
                            Layout.fillWidth: true
                            text: root.isMulti ? root.multiDiskText : (root.info.sizeOnDiskText || "")
                            color: Theme.textPrimary; font.pixelSize: 12; wrapMode: Text.WrapAnywhere
                        }
                    }

                    Rectangle { visible: !root.isMulti; Layout.fillWidth: true; height: 1; color: Theme.divider }

                    GridLayout {
                        visible: !root.isMulti
                        Layout.fillWidth: true
                        columns: 2; columnSpacing: 16; rowSpacing: 8

                        Text { text: "Created:"; color: Theme.textSecondary; font.pixelSize: 12; Layout.preferredWidth: 96 }
                        Text { Layout.fillWidth: true; text: root.info.createdText || ""; color: Theme.textPrimary; font.pixelSize: 12 }
                        Text { text: "Modified:"; color: Theme.textSecondary; font.pixelSize: 12; Layout.preferredWidth: 96 }
                        Text { Layout.fillWidth: true; text: root.info.modifiedText || ""; color: Theme.textPrimary; font.pixelSize: 12 }
                        Text { text: "Accessed:"; color: Theme.textSecondary; font.pixelSize: 12; Layout.preferredWidth: 96 }
                        Text { Layout.fillWidth: true; text: root.info.accessedText || ""; color: Theme.textPrimary; font.pixelSize: 12 }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.divider }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 14
                        Text { text: "Attributes:"; color: Theme.textSecondary; font.pixelSize: 12; Layout.preferredWidth: 96 }
                        FluentCheckBox { id: readOnlyBox; text: "Read-only"; onToggled: root.dirty = true }
                        FluentCheckBox {
                            id: hiddenBox
                            visible: !root.isMulti || !!root.info.canToggleHidden
                            text: "Hidden"
                            enabledState: !!root.info.canToggleHidden
                            onToggled: root.dirty = true
                        }
                    }
                }
            }

            // ============== TAB 1: SECURITY (Single file) ==============
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 18
                visible: !root.isMulti && root.currentTab === 1
                spacing: 14

                Text { text: "Object name: " + (root.info.path || ""); color: Theme.textSecondary; font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.divider }

                GridLayout {
                    columns: 2; columnSpacing: 16; rowSpacing: 8
                    Text { text: "Owner:"; color: Theme.textSecondary; font.pixelSize: 12; Layout.preferredWidth: 96 }
                    Text { text: root.info.owner || ""; color: Theme.textPrimary; font.pixelSize: 12 }
                    Text { text: "Group:"; color: Theme.textSecondary; font.pixelSize: 12; Layout.preferredWidth: 96 }
                    Text { text: root.info.group || ""; color: Theme.textPrimary; font.pixelSize: 12 }
                    Text { text: "Mode (octal):"; color: Theme.textSecondary; font.pixelSize: 12; Layout.preferredWidth: 96 }
                    RowLayout {
                        spacing: 8
                        FluentTextField {
                            id: octalField
                            Layout.preferredWidth: 72; Layout.preferredHeight: 28
                            onTextEdited: {
                                if (/^[0-7]{1,3}$/.test(text.trim())) {
                                    var m = parseInt(text.trim(), 8)
                                    if (!isNaN(m)) { root.syncPermBoxesFromOctal(m, false); root.dirty = true }
                                }
                            }
                        }
                        Text { text: root.info.permissionsText || ""; color: Theme.textTertiary; font.pixelSize: 12 }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true; Layout.preferredHeight: 156
                    radius: Theme.radiusMedium; color: Theme.inputBg; border.width: 1; border.color: Theme.border

                    GridLayout {
                        anchors.fill: parent; anchors.margins: 12; columns: 4; rowSpacing: 8
                        Text { text: "Principal"; color: Theme.textSecondary; font.pixelSize: 12; font.weight: Font.Medium; Layout.fillWidth: true }
                        Text { text: "Read"; color: Theme.textSecondary; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; Layout.preferredWidth: 64 }
                        Text { text: "Write"; color: Theme.textSecondary; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; Layout.preferredWidth: 64 }
                        Text { text: "Execute"; color: Theme.textSecondary; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; Layout.preferredWidth: 64 }

                        Text { text: "Owner (" + (root.info.owner || "") + ")"; color: Theme.textPrimary; font.pixelSize: 12 }
                        FluentCheckBox { checked: root.uR; onToggled: function(v) { root.uR = v; octalField.text = root.currentOctalFromBoxes().toString(8).padStart(3,"0"); root.dirty = true } Layout.alignment: Qt.AlignHCenter }
                        FluentCheckBox { checked: root.uW; onToggled: function(v) { root.uW = v; octalField.text = root.currentOctalFromBoxes().toString(8).padStart(3,"0"); root.dirty = true } Layout.alignment: Qt.AlignHCenter }
                        FluentCheckBox { checked: root.uX; onToggled: function(v) { root.uX = v; octalField.text = root.currentOctalFromBoxes().toString(8).padStart(3,"0"); root.dirty = true } Layout.alignment: Qt.AlignHCenter }

                        Text { text: "Group (" + (root.info.group || "") + ")"; color: Theme.textPrimary; font.pixelSize: 12 }
                        FluentCheckBox { checked: root.gR; onToggled: function(v) { root.gR = v; octalField.text = root.currentOctalFromBoxes().toString(8).padStart(3,"0"); root.dirty = true } Layout.alignment: Qt.AlignHCenter }
                        FluentCheckBox { checked: root.gW; onToggled: function(v) { root.gW = v; octalField.text = root.currentOctalFromBoxes().toString(8).padStart(3,"0"); root.dirty = true } Layout.alignment: Qt.AlignHCenter }
                        FluentCheckBox { checked: root.gX; onToggled: function(v) { root.gX = v; octalField.text = root.currentOctalFromBoxes().toString(8).padStart(3,"0"); root.dirty = true } Layout.alignment: Qt.AlignHCenter }

                        Text { text: "Others"; color: Theme.textPrimary; font.pixelSize: 12 }
                        FluentCheckBox { checked: root.oR; onToggled: function(v) { root.oR = v; octalField.text = root.currentOctalFromBoxes().toString(8).padStart(3,"0"); root.dirty = true } Layout.alignment: Qt.AlignHCenter }
                        FluentCheckBox { checked: root.oW; onToggled: function(v) { root.oW = v; octalField.text = root.currentOctalFromBoxes().toString(8).padStart(3,"0"); root.dirty = true } Layout.alignment: Qt.AlignHCenter }
                        FluentCheckBox { checked: root.oX; onToggled: function(v) { root.oX = v; octalField.text = root.currentOctalFromBoxes().toString(8).padStart(3,"0"); root.dirty = true } Layout.alignment: Qt.AlignHCenter }
                    }
                }
                Item { Layout.fillHeight: true }
            }

            // ============== TAB 2: DETAILS (Single & Multi-File Batch Metadata Editor!) ==============
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                visible: root.currentTab === 2
                spacing: 8

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: Theme.inputBg
                    radius: Theme.radiusSmall
                    border.width: 1
                    border.color: Theme.border
                    clip: true

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        Rectangle {
                            Layout.fillWidth: true; height: 28; color: Theme.cardBg
                            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 1; color: Theme.divider }

                            RowLayout {
                                anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10; spacing: 0
                                Text { Layout.preferredWidth: 152; text: "Property"; color: Theme.textSecondary; font.pixelSize: 12 }
                                Rectangle { width: 1; Layout.fillHeight: true; Layout.topMargin: 4; Layout.bottomMargin: 4; color: Theme.divider }
                                Text { Layout.fillWidth: true; leftPadding: 10; text: "Value"; color: Theme.textSecondary; font.pixelSize: 12 }
                            }
                        }

                        ScrollView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                            ScrollBar.vertical: FluentScrollBar {}

                            Column {
                                width: root.width - 42
                                padding: 8
                                spacing: 4

                                Text {
                                    visible: root.loadingDetails
                                    text: "Loading metadata..."
                                    color: Theme.textTertiary; font.pixelSize: 12; padding: 8
                                }
                                Text {
                                    visible: !root.loadingDetails && root.detailSections.length === 0
                                    text: "No editable media files in selection."
                                    color: Theme.textTertiary; font.pixelSize: 12; padding: 8
                                }

                                Repeater {
                                    model: root.detailSections

                                    Column {
                                        width: parent.width - 16
                                        spacing: 2
                                        bottomPadding: 8

                                        RowLayout {
                                            width: parent.width; height: 24; spacing: 8
                                            Text { text: modelData.title; color: Theme.accent; font.pixelSize: 12; font.weight: Font.Medium }
                                            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.divider }
                                        }

                                        Repeater {
                                            model: modelData.rows

                                            RowLayout {
                                                width: parent.width; height: 26; spacing: 8

                                                Text {
                                                    Layout.preferredWidth: 144
                                                    text: modelData.label
                                                    color: Theme.textSecondary
                                                    font.pixelSize: 12
                                                    elide: Text.ElideRight
                                                }

                                                Canvas {
                                                    visible: !!modelData.isRating
                                                    Layout.preferredWidth: 88; Layout.preferredHeight: 18
                                                    property int stars: parseInt(modelData.value || "0") || 0
                                                    onStarsChanged: requestPaint()
                                                    onVisibleChanged: if (visible) requestPaint()
                                                    onPaint: {
                                                        var ctx = getContext("2d")
                                                        ctx.reset()
                                                        for (var s = 0; s < 5; ++s) {
                                                            var cx = 9 + s * 17, cy = 9, outerR = 6.5, innerR = 2.8
                                                            ctx.beginPath()
                                                            for (var k = 0; k < 10; ++k) {
                                                                var r = (k % 2 === 0) ? outerR : innerR
                                                                var a = -Math.PI/2 + k * Math.PI / 5
                                                                var px = cx + Math.cos(a) * r, py = cy + Math.sin(a) * r
                                                                if (k === 0) ctx.moveTo(px, py); else ctx.lineTo(px, py)
                                                            }
                                                            ctx.closePath()
                                                            if (s < stars) { ctx.fillStyle = "#F5B82E"; ctx.fill() }
                                                            else { ctx.strokeStyle = Theme.textTertiary; ctx.lineWidth = 1.1; ctx.stroke() }
                                                        }
                                                    }
                                                }
                                                Item { visible: !!modelData.isRating; Layout.fillWidth: true }

                                                Item {
                                                    visible: !!modelData.editable && !modelData.isRating
                                                    Layout.fillWidth: true
                                                    height: 22

                                                    TextInput {
                                                        id: editVal
                                                        anchors.fill: parent
                                                        text: modelData.value || ""
                                                        color: Theme.textPrimary
                                                        selectionColor: Theme.accent
                                                        font.pixelSize: 12
                                                        clip: true
                                                        selectByMouse: true
                                                        verticalAlignment: TextInput.AlignVCenter

                                                        Text {
                                                            anchors.fill: parent
                                                            verticalAlignment: Text.AlignVCenter
                                                            text: modelData.placeholder || ""
                                                            color: Theme.textTertiary
                                                            font.pixelSize: 12
                                                            font.italic: true
                                                            visible: !editVal.text && !editVal.activeFocus && (modelData.placeholder || "").length > 0
                                                        }

                                                        Rectangle {
                                                            anchors.fill: parent; anchors.margins: -3; z: -1; radius: 3
                                                            color: editVal.activeFocus ? Theme.cardBg : "transparent"
                                                            border.width: editVal.activeFocus ? 1 : 0
                                                            border.color: Theme.accent
                                                        }

                                                        onTextEdited: root.recordDetailEdit(modelData.editKey, text)
                                                    }
                                                }

                                                Text {
                                                    visible: !modelData.editable && !modelData.isRating
                                                    Layout.fillWidth: true
                                                    text: modelData.value || ""
                                                    color: Theme.textPrimary
                                                    font.pixelSize: 12
                                                    elide: Text.ElideRight
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                Text {
                    visible: root.isMulti || !root.info.isDir
                    text: "Remove Properties and Personal Information"
                    color: Theme.accent
                    font.pixelSize: 12
                    font.underline: rmMa.containsMouse

                    MouseArea {
                        id: rmMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (root.isMulti) Platform.removeMultiplePersonalMetadata(root.targetPaths)
                            else Platform.removePersonalMetadata(root.info.path)
                        }
                    }
                }
            }
        }

        // Bottom OK | Cancel | Apply Bar
        Rectangle {
            Layout.fillWidth: true; height: 52; color: Theme.tabBarBg
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 1; color: Theme.divider }

            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14; spacing: 8
                Text { Layout.fillWidth: true; text: root.statusNote; color: Theme.accent; font.pixelSize: 11; elide: Text.ElideRight }
                FluentButton {
                    text: "OK"; primary: true; width: 82
                    onClicked: { if (root.dirty) root.applyChanges(true); else root.close() }
                }
                FluentButton { text: "Cancel"; width: 82; onClicked: root.close() }
                FluentButton { text: "Apply"; width: 82; enabledState: root.dirty; onClicked: root.applyChanges(false) }
            }
        }
    }
}
