import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1180
    height: 780
    minimumWidth: 940
    minimumHeight: 600
    visible: true
    title: "Kook"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color panel: theme.colors.lighter_background || theme.background
    readonly property color muted: theme.colors.muted || theme.foreground
    readonly property color divider: theme.colors.selection
    readonly property color good: theme.colors.green || "#9ece6a"
    readonly property color warn: theme.colors.yellow || "#e0af68"
    readonly property color bad: theme.colors.red || "#f7768e"
    readonly property var alignments: [1, 2, 4, 8]
    readonly property var valueTypes: [
        qsTr("Byte"), qsTr("2 Bytes"), qsTr("4 Bytes"), qsTr("8 Bytes"), qsTr("Float"), qsTr("Double")
    ]
    readonly property var scopes: [
        qsTr("Writable, private"), qsTr("Writable"), qsTr("Readable"), qsTr("Loaded images")
    ]
    readonly property var comparisons: [
        qsTr("Exact value"), qsTr("Changed value"), qsTr("Unchanged value"), qsTr("Increased value"),
        qsTr("Decreased value"), qsTr("Increased by"), qsTr("Decreased by")
    ]
    readonly property var moduleModel: [qsTr("All memory")].concat(backend.modules)
    readonly property var shortcutRows: [
        { keys: "?", action: qsTr("Show or hide the shortcuts") },
        { keys: "Q", action: qsTr("Quit") },
        { keys: "1 2 3", action: qsTr("Switch between scan, table and memory") },
        { keys: "F5", action: qsTr("Refresh the process list") },
        { keys: "Ctrl+F", action: qsTr("Filter the process list") },
        { keys: "L", action: qsTr("Launch a program") },
        { keys: "Space", action: qsTr("First scan") },
        { keys: "A", action: qsTr("Add the selected result to the table") },
        { keys: "M", action: qsTr("Show the selected result in memory") },
        { keys: "F", action: qsTr("Freeze or unfreeze the selected entry") },
        { keys: "E", action: qsTr("Edit the selected entry") },
        { keys: "Delete", action: qsTr("Remove the selected entry") },
        { keys: "Esc", action: qsTr("Leave the field or dialog") }
    ]

    property bool typing: false
    property int tabIndex: 0
    property bool quitting: false
    readonly property int colAddress: 156
    readonly property int colValue: 140

    onClosing: function(close) {
        if (backend.tableDirty && !win.quitting) {
            close.accepted = false
            quitDialog.open()
        }
    }

    readonly property bool dialogOpen: help.opened || accessDialog.opened || launchDialog.opened
                                       || addDialog.opened || editDialog.opened || saveDialog.opened
                                       || openDialog.opened || quitDialog.opened || discardDialog.opened

    function typeName(type) {
        switch (type) {
        case 0: return qsTr("Byte")
        case 1: return qsTr("2 Bytes")
        case 2: return qsTr("4 Bytes")
        case 3: return qsTr("8 Bytes")
        case 4: return qsTr("Float")
        case 5: return qsTr("Double")
        }
        return ""
    }

    function comparisonNeedsValue(comparison) {
        return comparison === 0 || comparison === 5 || comparison === 6
    }

    function moduleIndex() {
        if (backend.module === "")
            return 0
        const found = backend.modules.indexOf(backend.module)
        return found < 0 ? 0 : found + 1
    }

    function requestQuit() {
        if (backend.tableDirty)
            quitDialog.open()
        else
            Qt.quit()
    }

    function requestNewTable() {
        if (backend.tableDirty) {
            discardDialog.pending = "new"
            discardDialog.open()
        } else {
            backend.newTable()
        }
    }

    function requestOpenTable() {
        if (backend.tableDirty) {
            discardDialog.pending = "open"
            discardDialog.open()
        } else {
            openDialog.open()
        }
    }

    function addSelectedResult() {
        if (scanResults.currentIndex < 0)
            return
        if (backend.addResult(scanResults.currentIndex))
            win.tabIndex = 1
    }

    function viewSelectedInMemory() {
        if (scanResults.currentIndex < 0)
            return
        if (backend.viewResultInMemory(scanResults.currentIndex))
            win.tabIndex = 2
    }

    function openEntry(row) {
        const info = backend.entryInfo(row)
        if (Object.keys(info).length === 0)
            return
        editDialog.row = row
        editDialog.info = info
        editDialog.open()
    }

    function prepareSaveDialog(forQuit) {
        saveDialog.afterSaveQuit = forQuit
        saveName.text = backend.tableName.length > 0 ? backend.tableName : "table"
        saveDialog.open()
        saveName.forceActiveFocus()
        saveName.selectAll()
    }

    Shortcut { sequence: "F1"; enabled: !win.dialogOpen; onActivated: help.open() }
    Shortcut { sequence: "?"; enabled: !win.typing && !win.dialogOpen; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing && !win.dialogOpen; onActivated: win.requestQuit() }
    Shortcut { sequences: [StandardKey.Quit]; enabled: !win.dialogOpen; onActivated: win.requestQuit() }
    Shortcut { sequences: [StandardKey.Find]; enabled: !win.dialogOpen; onActivated: { win.typing = false; processSearch.forceActiveFocus() } }
    Shortcut { sequence: "F5"; enabled: !win.dialogOpen; onActivated: backend.refreshProcesses() }
    Shortcut { sequence: "L"; enabled: !win.typing && !win.dialogOpen; onActivated: launchDialog.open() }
    Shortcut { sequence: "1"; enabled: !win.typing && !win.dialogOpen && backend.attachedPid > 0; onActivated: win.tabIndex = 0 }
    Shortcut { sequence: "2"; enabled: !win.typing && !win.dialogOpen && backend.attachedPid > 0; onActivated: win.tabIndex = 1 }
    Shortcut { sequence: "3"; enabled: !win.typing && !win.dialogOpen && backend.attachedPid > 0; onActivated: win.tabIndex = 2 }
    Shortcut {
        sequence: "Space"
        enabled: !win.typing && !win.dialogOpen && backend.attachedPid > 0 && win.tabIndex === 0 && !backend.scanning
        onActivated: backend.firstScan(scanValue.text, false)
    }
    Shortcut {
        sequence: "A"
        enabled: !win.typing && !win.dialogOpen && backend.attachedPid > 0 && win.tabIndex === 0
        onActivated: win.addSelectedResult()
    }
    Shortcut {
        sequence: "M"
        enabled: !win.typing && !win.dialogOpen && backend.attachedPid > 0 && win.tabIndex === 0
        onActivated: win.viewSelectedInMemory()
    }
    Shortcut {
        sequence: "F"
        enabled: !win.typing && !win.dialogOpen && win.tabIndex === 1 && tableList.currentIndex >= 0
        onActivated: backend.toggleFrozen(tableList.currentIndex)
    }
    Shortcut {
        sequence: "E"
        enabled: !win.typing && !win.dialogOpen && win.tabIndex === 1 && tableList.currentIndex >= 0
        onActivated: win.openEntry(tableList.currentIndex)
    }
    Shortcut {
        sequence: "Delete"
        enabled: !win.typing && !win.dialogOpen && win.tabIndex === 1 && tableList.currentIndex >= 0
        onActivated: backend.removeEntry(tableList.currentIndex)
    }
    Shortcut {
        sequence: "Escape"
        enabled: !win.dialogOpen
        onActivated: { processList.forceActiveFocus(); win.typing = false }
    }

    component PrimaryButton: Button {
        id: primary
        highlighted: true
        topInset: 0
        bottomInset: 0
        leftPadding: 16
        rightPadding: 16
        topPadding: 9
        bottomPadding: 9
        // Material's own button background is a layer effect, which the
        // offscreen renderer draws as nothing. A plain rectangle keeps the
        // caption readable on the accent everywhere.
        background: Rectangle {
            implicitWidth: 80
            implicitHeight: 38
            radius: Math.min(4, theme.radius)
            color: primary.enabled ? theme.accent : (theme.light ? "#d8d8d8" : "#3a3a3a")
        }
        contentItem: Label {
            text: primary.text
            font: primary.font
            color: primary.enabled ? theme.accentForeground : win.muted
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // The bar: what Kook is, and whether it can read other processes.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 54
                color: win.panel

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 14
                    spacing: 12

                    Image {
                        source: "qrc:/kook.svg"
                        sourceSize.width: 24
                        sourceSize.height: 24
                        Layout.preferredWidth: 24
                        Layout.preferredHeight: 24
                    }
                    Label {
                        text: "Kook"
                        font.pixelSize: 18
                        font.weight: Font.DemiBold
                    }
                    Label {
                        text: qsTr("game memory trainer")
                        color: win.muted
                        font.pixelSize: 11
                        visible: win.width >= 1060
                    }
                    Item { Layout.fillWidth: true }

                    Rectangle {
                        id: accessChip
                        implicitWidth: accessRow.implicitWidth + 20
                        implicitHeight: 28
                        radius: Math.min(4, theme.radius)
                        color: "transparent"
                        border.width: 1
                        border.color: win.divider

                        RowLayout {
                            id: accessRow
                            anchors.centerIn: parent
                            spacing: 7
                            Rectangle {
                                Layout.preferredWidth: 7
                                Layout.preferredHeight: 7
                                radius: 4
                                color: backend.helperReady ? win.good : backend.helperChecked ? win.warn : win.muted
                            }
                            Label {
                                text: backend.accessLabel
                                font.pixelSize: 11
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: accessDialog.open()
                        }
                    }

                    ToolButton {
                        text: "?"
                        font.pixelSize: 15
                        onClicked: help.opened ? help.close() : help.open()
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Show or hide the shortcuts")
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: win.divider
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // Processes: pick one, or start one here so it can be read.
                Rectangle {
                    Layout.preferredWidth: 286
                    Layout.fillHeight: true
                    color: win.panel

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 8

                        RowLayout {
                            spacing: 4
                            Label {
                                text: qsTr("Processes")
                                font.weight: Font.DemiBold
                            }
                            Item { Layout.fillWidth: true }
                            ToolButton {
                                text: qsTr("Refresh")
                                font.pixelSize: 10
                                onClicked: backend.refreshProcesses()
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Refresh the process list")
                            }
                            ToolButton {
                                text: "+"
                                font.pixelSize: 18
                                onClicked: launchDialog.open()
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Launch a program")
                            }
                        }

                        RowLayout {
                            spacing: 2
                            TextField {
                                id: processSearch
                                objectName: "processSearch"
                                Layout.fillWidth: true
                                placeholderText: qsTr("Filter processes")
                                font.pixelSize: 12
                                Material.roundedScale: theme.radius
                                onTextChanged: backend.processFilter = text
                                onActiveFocusChanged: win.typing = activeFocus
                                onAccepted: processList.forceActiveFocus()
                            }
                            ToolButton {
                                text: "×"
                                visible: processSearch.text.length > 0
                                onClicked: processSearch.clear()
                            }
                        }

                        ListView {
                            id: processList
                            objectName: "processList"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            focus: true
                            model: backend.processes
                            currentIndex: -1
                            spacing: 1
                            ScrollBar.vertical: ScrollBar {}

                            // qmllint disable missing-property
                            Keys.onReturnPressed: if (currentItem) backend.attach(currentItem["pid"])
                            // qmllint enable missing-property

                            delegate: Rectangle {
                                id: processRow
                                required property int index
                                required property int pid
                                required property string name
                                required property bool attached

                                width: ListView.view.width
                                height: 46
                                radius: Math.min(4, theme.radius)
                                color: attached ? win.divider
                                       : rowMouse.containsMouse ? Qt.rgba(win.divider.r, win.divider.g, win.divider.b, 0.55)
                                                                : "transparent"

                                Rectangle {
                                    visible: processRow.attached
                                    width: 2
                                    height: parent.height - 10
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: theme.accent
                                }

                                ColumnLayout {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 10
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 1
                                    Label {
                                        Layout.fillWidth: true
                                        text: processRow.name
                                        elide: Text.ElideRight
                                        font.pixelSize: 13
                                    }
                                    RowLayout {
                                        spacing: 6
                                        Label {
                                            text: qsTr("PID %1").arg(processRow.pid)
                                            color: win.muted
                                            font.pixelSize: 10
                                        }
                                        Label {
                                            visible: processRow.attached
                                            text: qsTr("attached")
                                            color: theme.accent
                                            font.pixelSize: 10
                                        }
                                    }
                                }

                                MouseArea {
                                    id: rowMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    enabled: !backend.attaching
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        win.typing = false
                                        processSearch.focus = false
                                        processList.currentIndex = processRow.index
                                        processList.forceActiveFocus()
                                        backend.attach(processRow.pid)
                                    }
                                }
                            }

                            Label {
                                anchors.centerIn: parent
                                width: parent.width - 24
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.Wrap
                                text: qsTr("No processes match.")
                                color: win.muted
                                visible: processList.count === 0
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 1
                            color: win.divider
                        }

                        Label {
                            Layout.fillWidth: true
                            text: backend.attaching ? qsTr("Attaching…") : backend.accessDetail
                            wrapMode: Text.Wrap
                            color: win.muted
                            font.pixelSize: 10
                            maximumLineCount: 3
                            elide: Text.ElideRight
                        }
                        Button {
                            visible: !backend.helperReady
                            text: qsTr("Set up access")
                            flat: true
                            font.pixelSize: 11
                            Material.roundedScale: theme.radius
                            onClicked: accessDialog.open()
                        }
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    color: win.divider
                }

                // The work: a process, then scanning, a table of addresses, or memory.
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 18
                        spacing: 12

                        RowLayout {
                            visible: backend.attachedPid > 0
                            spacing: 10
                            Label {
                                text: backend.attachedName
                                font.pixelSize: 20
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                            Label {
                                text: qsTr("PID %1").arg(backend.attachedPid)
                                color: win.muted
                                font.pixelSize: 11
                            }
                            Button {
                                text: qsTr("Detach")
                                flat: true
                                Material.roundedScale: theme.radius
                                onClicked: backend.detach()
                            }
                        }

                        StackLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            currentIndex: backend.attachedPid > 0 ? 1 : 0

                            // Nothing chosen yet.
                            Item {
                                ColumnLayout {
                                    anchors.centerIn: parent
                                    width: Math.min(parent.width - 60, 560)
                                    spacing: 12

                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Choose a process to begin")
                                        font.pixelSize: 24
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Kook reads and writes another program's memory. Pick a process on the left, or launch a game from here.")
                                        color: win.muted
                                        wrapMode: Text.Wrap
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        visible: backend.attachmentError.length > 0
                                        implicitHeight: errorColumn.implicitHeight + 24
                                        radius: Math.min(4, theme.radius)
                                        color: Qt.rgba(win.bad.r, win.bad.g, win.bad.b, 0.12)
                                        border.color: win.bad

                                        ColumnLayout {
                                            id: errorColumn
                                            anchors.fill: parent
                                            anchors.margins: 12
                                            spacing: 8
                                            Label {
                                                Layout.fillWidth: true
                                                text: backend.attachmentError
                                                color: win.bad
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 12
                                            }
                                            Button {
                                                visible: backend.attachmentNeedsHelper
                                                text: qsTr("Set up access")
                                                flat: true
                                                Material.roundedScale: theme.radius
                                                onClicked: accessDialog.open()
                                            }
                                        }
                                    }

                                    RowLayout {
                                        Layout.alignment: Qt.AlignHCenter
                                        spacing: 10
                                        PrimaryButton {
                                            text: qsTr("Launch a program")
                                            onClicked: launchDialog.open()
                                        }
                                        Button {
                                            text: qsTr("How access works")
                                            flat: true
                                            Material.roundedScale: theme.radius
                                            onClicked: accessDialog.open()
                                        }
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("A game launched from Kook can be read without extra setup.")
                                        color: win.muted
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 11
                                    }
                                    BusyIndicator {
                                        Layout.alignment: Qt.AlignHCenter
                                        running: backend.attaching
                                        visible: backend.attaching
                                    }
                                }
                            }

                            // Attached: the three tools.
                            ColumnLayout {
                                spacing: 8

                                TabBar {
                                    id: tabs
                                    objectName: "tabs"
                                    Layout.fillWidth: true
                                    currentIndex: win.tabIndex
                                    onCurrentIndexChanged: win.tabIndex = currentIndex
                                    background: Rectangle { color: "transparent" }

                                    TabButton {
                                        text: qsTr("Scan")
                                        width: implicitWidth
                                        Material.roundedScale: theme.radius
                                    }
                                    TabButton {
                                        text: qsTr("Table")
                                        Material.roundedScale: theme.radius
                                        width: implicitWidth
                                    }
                                    TabButton {
                                        text: qsTr("Memory")
                                        Material.roundedScale: theme.radius
                                        width: implicitWidth
                                    }
                                }

                                StackLayout {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    currentIndex: win.tabIndex

                                    Item {
                                        ColumnLayout {
                                            anchors.fill: parent
                                            spacing: 10

                                            RowLayout {
                                                spacing: 10
                                                ColumnLayout {
                                                    spacing: 1
                                                    Label { text: qsTr("Value type"); color: win.muted; font.pixelSize: 10 }
                                                    ComboBox {
                                                        id: typeCombo
                                                        implicitWidth: 132
                                                        model: win.valueTypes
                                                        currentIndex: backend.valueType
                                                        onActivated: backend.valueType = index
                                                        Material.roundedScale: theme.radius
                                                    }
                                                }
                                                ColumnLayout {
                                                    spacing: 1
                                                    Label { text: qsTr("Scope"); color: win.muted; font.pixelSize: 10 }
                                                    ComboBox {
                                                        implicitWidth: 200
                                                        model: win.scopes
                                                        currentIndex: backend.scope
                                                        onActivated: backend.scope = index
                                                        Material.roundedScale: theme.radius
                                                    }
                                                }
                                                ColumnLayout {
                                                    spacing: 1
                                                    Label { text: qsTr("Module"); color: win.muted; font.pixelSize: 10 }
                                                    ComboBox {
                                                        implicitWidth: 180
                                                        model: win.moduleModel
                                                        currentIndex: win.moduleIndex()
                                                        onActivated: backend.module = index === 0 ? "" : backend.modules[index - 1]
                                                        enabled: backend.modules.length > 0
                                                        Material.roundedScale: theme.radius
                                                    }
                                                }
                                                ColumnLayout {
                                                    spacing: 1
                                                    Label { text: qsTr("Alignment"); color: win.muted; font.pixelSize: 10 }
                                                    ComboBox {
                                                        implicitWidth: 80
                                                        model: ["1", "2", "4", "8"]
                                                        currentIndex: Math.max(0, win.alignments.indexOf(backend.alignment))
                                                        onActivated: backend.alignment = win.alignments[index]
                                                        Material.roundedScale: theme.radius
                                                    }
                                                }
                                                Item { Layout.fillWidth: true }
                                            }

                                            Rectangle {
                                                Layout.fillWidth: true
                                                Layout.preferredHeight: 56
                                                radius: Math.min(4, theme.radius)
                                                color: win.panel
                                                border.color: win.divider

                                                RowLayout {
                                                    anchors.fill: parent
                                                    anchors.margins: 8
                                                    spacing: 8
                                                    TextField {
                                                        id: scanValue
                                                        objectName: "scanValue"
                                                        Layout.preferredWidth: 170
                                                        placeholderText: qsTr("Value")
                                                        font.pixelSize: 13
                                                        Material.roundedScale: theme.radius
                                                        onAccepted: backend.firstScan(text, false)
                                                        onActiveFocusChanged: win.typing = activeFocus
                                                    }
                                                    PrimaryButton {
                                                        text: qsTr("First scan")
                                                        enabled: !backend.scanning
                                                        onClicked: backend.firstScan(scanValue.text, false)
                                                    }
                                                    Button {
                                                        text: qsTr("Unknown value")
                                                        flat: true
                                                        Material.roundedScale: theme.radius
                                                        enabled: !backend.scanning
                                                        onClicked: backend.firstScan("", true)
                                                        ToolTip.visible: hovered
                                                        ToolTip.text: qsTr("Find every address, then narrow it with Changed or Unchanged.")
                                                    }
                                                    Item { Layout.fillWidth: true }
                                                }
                                            }

                                            Rectangle {
                                                Layout.fillWidth: true
                                                Layout.preferredHeight: 56
                                                radius: Math.min(4, theme.radius)
                                                color: win.panel
                                                border.color: win.divider

                                                RowLayout {
                                                    anchors.fill: parent
                                                    anchors.margins: 8
                                                    spacing: 8
                                                    ComboBox {
                                                        id: comparisonCombo
                                                        implicitWidth: 150
                                                        model: win.comparisons
                                                        currentIndex: 0
                                                        Material.roundedScale: theme.radius
                                                    }
                                                    TextField {
                                                        id: nextValue
                                                        Layout.preferredWidth: 140
                                                        enabled: win.comparisonNeedsValue(comparisonCombo.currentIndex)
                                                        placeholderText: qsTr("Value")
                                                        font.pixelSize: 13
                                                        Material.roundedScale: theme.radius
                                                        onAccepted: backend.nextScan(comparisonCombo.currentIndex, text)
                                                        onActiveFocusChanged: win.typing = activeFocus
                                                    }
                                                    PrimaryButton {
                                                        text: qsTr("Next scan")
                                                        enabled: !backend.scanning && backend.resultCount > 0
                                                        onClicked: backend.nextScan(comparisonCombo.currentIndex, nextValue.text)
                                                    }
                                                    Button {
                                                        text: qsTr("Cancel")
                                                        visible: backend.scanning
                                                        flat: true
                                                        Material.roundedScale: theme.radius
                                                        onClicked: backend.cancelScan()
                                                    }
                                                    Item { Layout.fillWidth: true }
                                                    Label {
                                                        text: backend.scanning ? qsTr("Scanning…") : ""
                                                        color: win.muted
                                                        font.pixelSize: 11
                                                    }
                                                }
                                            }

                                            ProgressBar {
                                                Layout.fillWidth: true
                                                visible: backend.scanning
                                                from: 0
                                                to: 1
                                                value: backend.scanProgress
                                            }

                                            Rectangle {
                                                Layout.fillWidth: true
                                                visible: backend.scanError.length > 0
                                                implicitHeight: scanErrorLabel.implicitHeight + 20
                                                radius: Math.min(4, theme.radius)
                                                color: Qt.rgba(win.bad.r, win.bad.g, win.bad.b, 0.12)
                                                border.color: win.bad
                                                Label {
                                                    id: scanErrorLabel
                                                    anchors.left: parent.left
                                                    anchors.right: parent.right
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    anchors.margins: 10
                                                    text: backend.scanError
                                                    color: win.bad
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }

                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: backend.resultsInfo
                                                    color: win.muted
                                                    elide: Text.ElideRight
                                                    font.pixelSize: 11
                                                }
                                                Button {
                                                    text: qsTr("Add to table")
                                                    flat: true
                                                    enabled: scanResults.currentIndex >= 0
                                                    Material.roundedScale: theme.radius
                                                    onClicked: win.addSelectedResult()
                                                }
                                                Button {
                                                    text: qsTr("View in memory")
                                                    flat: true
                                                    enabled: scanResults.currentIndex >= 0
                                                    Material.roundedScale: theme.radius
                                                    onClicked: win.viewSelectedInMemory()
                                                }
                                                Button {
                                                    text: qsTr("Refresh values")
                                                    flat: true
                                                    enabled: !backend.scanning && backend.resultCount > 0 && backend.resultCount <= 5000
                                                    Material.roundedScale: theme.radius
                                                    onClicked: backend.refreshResults()
                                                }
                                            }


                                            Rectangle {
                                                Layout.fillWidth: true
                                                Layout.fillHeight: true
                                                radius: Math.min(4, theme.radius)
                                                color: win.panel
                                                border.color: win.divider
                                                clip: true

                                                ColumnLayout {
                                                    anchors.fill: parent
                                                    anchors.margins: 1
                                                    spacing: 0

                                                    Rectangle {
                                                        Layout.fillWidth: true
                                                        Layout.preferredHeight: 30
                                                        color: "transparent"
                                                        RowLayout {
                                                            anchors.fill: parent
                                                            anchors.leftMargin: 10
                                                            anchors.rightMargin: 10
                                                            spacing: 0
                                                            Label {
                                                                Layout.preferredWidth: win.colAddress
                                                                text: qsTr("Address")
                                                                color: win.muted
                                                                font.pixelSize: 10
                                                            }
                                                            Label {
                                                                Layout.preferredWidth: win.colValue
                                                                text: qsTr("Value")
                                                                color: win.muted
                                                                font.pixelSize: 10
                                                            }
                                                            Label {
                                                                Layout.preferredWidth: win.colValue
                                                                text: qsTr("Previous")
                                                                color: win.muted
                                                                font.pixelSize: 10
                                                            }
                                                            Label {
                                                                Layout.preferredWidth: 100
                                                                text: qsTr("Type")
                                                                color: win.muted
                                                                font.pixelSize: 10
                                                            }
                                                            Item { Layout.fillWidth: true }
                                                        }
                                                    }
                                                    Rectangle {
                                                        Layout.fillWidth: true
                                                        Layout.preferredHeight: 1
                                                        color: win.divider
                                                    }

                                                    ListView {
                                                        id: scanResults
                                                        objectName: "scanResults"
                                                        Layout.fillWidth: true
                                                        Layout.fillHeight: true
                                                        clip: true
                                                        model: backend.results
                                                        currentIndex: -1
                                                        spacing: 1
                                                        ScrollBar.vertical: ScrollBar {}

                                                        Keys.onReturnPressed: win.addSelectedResult()

                                                        delegate: Rectangle {
                                                            id: resultRow
                                                            required property int index
                                                            required property string address
                                                            required property string value
                                                            required property string previous
                                                            required property int type

                                                            width: ListView.view.width
                                                            height: 30
                                                            color: ListView.isCurrentItem ? win.divider
                                                                   : resultMouse.containsMouse ? Qt.rgba(win.divider.r, win.divider.g, win.divider.b, 0.55)
                                                                                               : "transparent"

                                                            RowLayout {
                                                                anchors.fill: parent
                                                                anchors.leftMargin: 10
                                                                anchors.rightMargin: 10
                                                                spacing: 0
                                                                Label {
                                                                    Layout.preferredWidth: win.colAddress
                                                                    text: resultRow.address
                                                                    font.family: "monospace"
                                                                    font.pixelSize: 12
                                                                    elide: Text.ElideRight
                                                                }
                                                                Label {
                                                                    Layout.preferredWidth: win.colValue
                                                                    text: resultRow.value
                                                                    font.family: "monospace"
                                                                    font.pixelSize: 12
                                                                    elide: Text.ElideRight
                                                                }
                                                                Label {
                                                                    Layout.preferredWidth: win.colValue
                                                                    text: resultRow.previous
                                                                    color: win.muted
                                                                    font.family: "monospace"
                                                                    font.pixelSize: 12
                                                                    elide: Text.ElideRight
                                                                }
                                                                Label {
                                                                    Layout.preferredWidth: 100
                                                                    text: win.typeName(resultRow.type)
                                                                    color: win.muted
                                                                    font.pixelSize: 11
                                                                    elide: Text.ElideRight
                                                                }
                                                                Item { Layout.fillWidth: true }
                                                            }
                                                            MouseArea {
                                                                id: resultMouse
                                                                anchors.fill: parent
                                                                hoverEnabled: true
                                                                onClicked: {
                                                                    scanResults.currentIndex = resultRow.index
                                                                    scanResults.forceActiveFocus()
                                                                }
                                                                onDoubleClicked: {
                                                                    scanResults.currentIndex = resultRow.index
                                                                    win.addSelectedResult()
                                                                }
                                                            }
                                                        }

                                                        Label {
                                                            anchors.centerIn: parent
                                                            width: parent.width - 30
                                                            horizontalAlignment: Text.AlignHCenter
                                                            wrapMode: Text.Wrap
                                                            text: qsTr("No matches yet. Start a scan.")
                                                            color: win.muted
                                                            visible: scanResults.count === 0
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    Item {
                                        ColumnLayout {
                                            anchors.fill: parent
                                            spacing: 10

                                            RowLayout {
                                                spacing: 8
                                                Label {
                                                    text: qsTr("Cheat table")
                                                    font.pixelSize: 15
                                                    font.weight: Font.DemiBold
                                                }
                                                Label {
                                                    text: backend.tableName.length > 0 ? backend.tableName : qsTr("untitled")
                                                    color: win.muted
                                                    font.pixelSize: 11
                                                }
                                                Label {
                                                    text: "•"
                                                    color: theme.accent
                                                    visible: backend.tableDirty
                                                    font.pixelSize: 16
                                                }
                                                Item { Layout.fillWidth: true }
                                                Button {
                                                    text: qsTr("New")
                                                    flat: true
                                                    Material.roundedScale: theme.radius
                                                    onClicked: win.requestNewTable()
                                                }
                                                Button {
                                                    text: qsTr("Open")
                                                    flat: true
                                                    Material.roundedScale: theme.radius
                                                    onClicked: win.requestOpenTable()
                                                }
                                                Button {
                                                    text: qsTr("Save")
                                                    flat: true
                                                    Material.roundedScale: theme.radius
                                                    onClicked: win.prepareSaveDialog(false)
                                                }
                                                PrimaryButton {
                                                    text: qsTr("Add address")
                                                    onClicked: addDialog.open()
                                                }
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                visible: backend.tableNotice.length > 0
                                                text: backend.tableNotice
                                                color: win.muted
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 11
                                            }

                                            Rectangle {
                                                Layout.fillWidth: true
                                                Layout.fillHeight: true
                                                radius: Math.min(4, theme.radius)
                                                color: win.panel
                                                border.color: win.divider
                                                clip: true

                                                ColumnLayout {
                                                    anchors.fill: parent
                                                    anchors.margins: 1
                                                    spacing: 0

                                                    Rectangle {
                                                        Layout.fillWidth: true
                                                        Layout.preferredHeight: 30
                                                        color: "transparent"
                                                        RowLayout {
                                                            anchors.fill: parent
                                                            anchors.margins: 10
                                                            spacing: 0
                                                            Label { Layout.preferredWidth: 60; text: qsTr("Freeze"); color: win.muted; font.pixelSize: 10 }
                                                            Label { Layout.preferredWidth: win.colAddress; text: qsTr("Address"); color: win.muted; font.pixelSize: 10 }
                                                            Label { Layout.preferredWidth: 100; text: qsTr("Type"); color: win.muted; font.pixelSize: 10 }
                                                            Label { Layout.preferredWidth: win.colValue; text: qsTr("Value"); color: win.muted; font.pixelSize: 10 }
                                                            Label { Layout.fillWidth: true; text: qsTr("Description"); color: win.muted; font.pixelSize: 10 }
                                                        }
                                                    }
                                                    Rectangle {
                                                        Layout.fillWidth: true
                                                        Layout.preferredHeight: 1
                                                        color: win.divider
                                                    }

                                                    ListView {
                                                        id: tableList
                                                        objectName: "tableList"
                                                        Layout.fillWidth: true
                                                        Layout.fillHeight: true
                                                        clip: true
                                                        model: backend.table
                                                        currentIndex: -1
                                                        spacing: 1
                                                        ScrollBar.vertical: ScrollBar {}

                                                        Keys.onReturnPressed: win.openEntry(currentIndex)

                                                        delegate: Rectangle {
                                                            id: tableRow
                                                            required property int index
                                                            required property string address
                                                            required property string value
                                                            required property string description
                                                            required property bool frozen
                                                            required property int type

                                                            width: ListView.view.width
                                                            height: 36
                                                            color: ListView.isCurrentItem ? win.divider
                                                                   : tableMouse.containsMouse ? Qt.rgba(win.divider.r, win.divider.g, win.divider.b, 0.55)
                                                                                              : "transparent"

                                                            MouseArea {
                                                                id: tableMouse
                                                                anchors.fill: parent
                                                                hoverEnabled: true
                                                                onClicked: {
                                                                    tableList.currentIndex = tableRow.index
                                                                    tableList.forceActiveFocus()
                                                                }
                                                                onDoubleClicked: {
                                                                    tableList.currentIndex = tableRow.index
                                                                    win.openEntry(tableRow.index)
                                                                }
                                                            }

                                                            RowLayout {
                                                                anchors.fill: parent
                                                                anchors.margins: 10
                                                                spacing: 0
                                                                CheckBox {
                                                                    Layout.preferredWidth: 60
                                                                    checked: tableRow.frozen
                                                                    Material.roundedScale: theme.radius
                                                                    onToggled: backend.setEntryFrozen(tableRow.index, checked)
                                                                }
                                                                Label {
                                                                    Layout.preferredWidth: win.colAddress
                                                                    text: tableRow.address
                                                                    font.family: "monospace"
                                                                    font.pixelSize: 12
                                                                    elide: Text.ElideRight
                                                                }
                                                                Label {
                                                                    Layout.preferredWidth: 100
                                                                    text: win.typeName(tableRow.type)
                                                                    color: win.muted
                                                                    font.pixelSize: 11
                                                                }
                                                                Label {
                                                                    Layout.preferredWidth: win.colValue
                                                                    text: tableRow.value
                                                                    font.family: "monospace"
                                                                    font.pixelSize: 12
                                                                    elide: Text.ElideRight
                                                                }
                                                                Label {
                                                                    Layout.fillWidth: true
                                                                    text: tableRow.description
                                                                    elide: Text.ElideRight
                                                                    font.pixelSize: 12
                                                                }
                                                            }
                                                        }

                                                        Label {
                                                            anchors.centerIn: parent
                                                            width: parent.width - 30
                                                            horizontalAlignment: Text.AlignHCenter
                                                            wrapMode: Text.Wrap
                                                            text: qsTr("The table is empty. Add a scan result, or an address you know.")
                                                            color: win.muted
                                                            visible: tableList.count === 0
                                                        }
                                                    }
                                                }
                                            }

                                            RowLayout {
                                                spacing: 8
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Freezing writes the value in 60 ms steps. Addresses are absolute; they can move when a game restarts.")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 10
                                                }
                                                Button {
                                                    text: qsTr("Edit selected")
                                                    flat: true
                                                    enabled: tableList.currentIndex >= 0
                                                    Material.roundedScale: theme.radius
                                                    onClicked: win.openEntry(tableList.currentIndex)
                                                }
                                                Button {
                                                    text: qsTr("Remove selected")
                                                    flat: true
                                                    enabled: tableList.currentIndex >= 0
                                                    Material.roundedScale: theme.radius
                                                    onClicked: backend.removeEntry(tableList.currentIndex)
                                                }
                                            }
                                        }
                                    }

                                    Item {
                                        ColumnLayout {
                                            anchors.fill: parent
                                            spacing: 10

                                            RowLayout {
                                                spacing: 8
                                                TextField {
                                                    id: memoryAddress
                                                    Layout.preferredWidth: 250
                                                    placeholderText: qsTr("Address, like 0x55d0c0a0")
                                                    font.pixelSize: 12
                                                    Material.roundedScale: theme.radius
                                                    onAccepted: backend.readMemory(text, parseInt(memorySize.currentText))
                                                    onActiveFocusChanged: win.typing = activeFocus
                                                }
                                                ComboBox {
                                                    id: memorySize
                                                    implicitWidth: 90
                                                    model: ["256", "1024", "4096"]
                                                    currentIndex: 1
                                                    Material.roundedScale: theme.radius
                                                }
                                                Button {
                                                    text: qsTr("Go")
                                                    flat: true
                                                    Material.roundedScale: theme.radius
                                                    onClicked: backend.readMemory(memoryAddress.text, parseInt(memorySize.currentText))
                                                }
                                                Label {
                                                    text: backend.memoryBase.length > 0 && backend.memoryBase !== "0x0" ? qsTr("Showing %1").arg(backend.memoryBase) : ""
                                                    color: win.muted
                                                    font.pixelSize: 10
                                                    visible: text.length > 0
                                                }
                                                Item { Layout.fillWidth: true }
                                                Label {
                                                    text: backend.memoryStatus
                                                    color: win.muted
                                                    font.pixelSize: 11
                                                }
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                visible: backend.memoryError.length > 0
                                                text: backend.memoryError
                                                color: win.bad
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 11
                                            }

                                            Rectangle {
                                                Layout.fillWidth: true
                                                Layout.fillHeight: true
                                                radius: Math.min(4, theme.radius)
                                                color: win.panel
                                                border.color: win.divider
                                                clip: true

                                                ScrollView {
                                                    anchors.fill: parent
                                                    anchors.margins: 8
                                                    clip: true

                                                    TextArea {
                                                        id: memoryDump
                                                        // A hex dump reads left to right in every language.
                                                        LayoutMirroring.enabled: false
                                                        text: backend.memoryText
                                                        readOnly: true
                                                        font.family: "monospace"
                                                        font.pixelSize: 12
                                                        wrapMode: Text.NoWrap
                                                        color: theme.foreground
                                                        placeholderText: qsTr("Enter an address above and press Go.")
                                                        background: Rectangle { color: "transparent" }
                                                        onActiveFocusChanged: win.typing = activeFocus
                                                    }
                                                }
                                            }

                                            RowLayout {
                                                spacing: 8
                                                TextField {
                                                    id: writeAddress
                                                    Layout.preferredWidth: 220
                                                    placeholderText: qsTr("Address to write")
                                                    font.pixelSize: 12
                                                    Material.roundedScale: theme.radius
                                                    onActiveFocusChanged: win.typing = activeFocus
                                                }
                                                TextField {
                                                    id: writeBytes
                                                    Layout.fillWidth: true
                                                    Layout.minimumWidth: 200
                                                    placeholderText: qsTr("Bytes, like 01 ff 2a")
                                                    font.pixelSize: 12
                                                    Material.roundedScale: theme.radius
                                                    onActiveFocusChanged: win.typing = activeFocus
                                                    onAccepted: backend.writeMemory(writeAddress.text, text)
                                                }
                                                Button {
                                                    text: qsTr("Use shown address")
                                                    flat: true
                                                    font.pixelSize: 11
                                                    Material.roundedScale: theme.radius
                                                    enabled: backend.memoryBase.length > 0
                                                    onClicked: writeAddress.text = backend.memoryBase
                                                }
                                                PrimaryButton {
                                                    text: qsTr("Write")
                                                    enabled: backend.attachedPid > 0
                                                    onClicked: backend.writeMemory(writeAddress.text, writeBytes.text)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // A short, self-dismissing note: attached, saved, frozen, failed.
        Rectangle {
            id: noticePanel
            visible: backend.notice.length > 0
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 18
            width: Math.min(660, win.width - 80)
            height: noticeLabel.implicitHeight + 22
            radius: Math.min(4, theme.radius)
            color: win.panel
            border.color: theme.accent
            opacity: 0.97

            Label {
                id: noticeLabel
                anchors.fill: parent
                anchors.margins: 11
                text: backend.notice
                wrapMode: Text.Wrap
                font.pixelSize: 12
                verticalAlignment: Text.AlignVCenter
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle {
            color: win.panel
            border.color: win.divider
            radius: Math.min(4, theme.radius)
        }

        ColumnLayout {
            spacing: 10
            implicitWidth: 460
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                text: qsTr("Shortcuts")
                font.pixelSize: 18
                font.weight: Font.DemiBold
            }
            Repeater {
                model: win.shortcutRows
                delegate: RowLayout {
                    required property var modelData
                    spacing: 18
                    Label {
                        Layout.preferredWidth: 110
                        text: modelData.keys
                        color: theme.accent
                        font.family: "monospace"
                        font.bold: true
                    }
                    Label {
                        Layout.fillWidth: true
                        text: modelData.action
                        wrapMode: Text.Wrap
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("While a field has the keyboard, the single-key shortcuts wait, so nothing you type is taken as a command.")
                color: win.muted
                wrapMode: Text.Wrap
                font.pixelSize: 11
            }
        }
    }

    Dialog {
        id: accessDialog
        objectName: "accessDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        title: backend.helperReady ? qsTr("Full access") : qsTr("Access to other processes")
        padding: 24
        background: Rectangle {
            color: win.panel
            border.color: win.divider
            radius: Math.min(4, theme.radius)
        }

        ColumnLayout {
            spacing: 12
            implicitWidth: 540
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                text: backend.accessDetail
                wrapMode: Text.Wrap
                font.pixelSize: 13
            }
            Label {
                Layout.fillWidth: true
                visible: backend.helperError.length > 0
                text: backend.helperError
                color: win.muted
                wrapMode: Text.Wrap
                font.pixelSize: 11
            }
            Label {
                Layout.fillWidth: true
                visible: backend.helperPath.length === 0
                text: qsTr("kook-helper was not found beside kook. Install Kook again so the helper and the app stay together.")
                color: win.bad
                wrapMode: Text.Wrap
                font.pixelSize: 11
            }

            Rectangle {
                Layout.fillWidth: true
                visible: backend.setupCommand.length > 0 && !backend.helperReady
                implicitHeight: setupLabel.implicitHeight + 20
                color: win.background
                border.color: win.divider
                radius: Math.min(4, theme.radius)
                Label {
                    id: setupLabel
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: 10
                    text: backend.setupCommand
                    font.family: "monospace"
                    font.pixelSize: 11
                    wrapMode: Text.WrapAnywhere
                }
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("Or launch a game from Kook: a process Kook starts can be read without the capability. The helper only touches processes of your own user.")
                color: win.muted
                wrapMode: Text.Wrap
                font.pixelSize: 11
            }

            RowLayout {
                spacing: 8
                Button {
                    visible: backend.setupCommand.length > 0 && !backend.helperReady
                    text: qsTr("Copy command")
                    flat: true
                    Material.roundedScale: theme.radius
                    onClicked: backend.copyText(backend.setupCommand)
                }
                Button {
                    visible: backend.setupCommand.length > 0 && !backend.helperReady && backend.canRunSetup
                    text: qsTr("Run in a terminal")
                    flat: true
                    Material.roundedScale: theme.radius
                    onClicked: backend.runSetup()
                }
                Button {
                    text: qsTr("Check again")
                    enabled: backend.attachedPid <= 0
                    Material.roundedScale: theme.radius
                    onClicked: backend.checkAccess()
                }
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Close")
                    flat: true
                    Material.roundedScale: theme.radius
                    onClicked: accessDialog.close()
                }
            }
        }
    }

    Dialog {
        id: launchDialog
        objectName: "launchDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        title: qsTr("Launch a program")
        padding: 24
        onOpened: commandField.forceActiveFocus()
        onClosed: win.typing = false
        background: Rectangle {
            color: win.panel
            border.color: win.divider
            radius: Math.min(4, theme.radius)
        }

        ColumnLayout {
            spacing: 12
            implicitWidth: 500
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                text: qsTr("Kook starts the program itself, so the game it starts can be read without extra setup.")
                wrapMode: Text.Wrap
                font.pixelSize: 12
            }
            TextField {
                id: commandField
                Layout.fillWidth: true
                placeholderText: qsTr("For example: steam -applaunch 730")
                font.pixelSize: 12
                Material.roundedScale: theme.radius
                onActiveFocusChanged: win.typing = activeFocus
                onAccepted: { backend.launchProgram(text); launchDialog.close() }
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("The program keeps running when Kook closes. Pick it, or a game it starts, from the process list.")
                color: win.muted
                wrapMode: Text.Wrap
                font.pixelSize: 11
            }
            RowLayout {
                spacing: 8
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Cancel")
                    flat: true
                    Material.roundedScale: theme.radius
                    onClicked: launchDialog.close()
                }
                PrimaryButton {
                    text: qsTr("Launch")
                    onClicked: { backend.launchProgram(commandField.text); launchDialog.close() }
                }
            }
        }
    }

    Dialog {
        id: addDialog
        objectName: "addDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        title: qsTr("Add an address")
        padding: 24
        onOpened: { addAddress.forceActiveFocus(); addNote.text = "" }
        onClosed: win.typing = false
        background: Rectangle {
            color: win.panel
            border.color: win.divider
            radius: Math.min(4, theme.radius)
        }

        ColumnLayout {
            spacing: 10
            implicitWidth: 480
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label { text: qsTr("Address"); color: win.muted; font.pixelSize: 10 }
            TextField {
                id: addAddress
                Layout.fillWidth: true
                placeholderText: "0x"
                font.family: "monospace"
                font.pixelSize: 12
                Material.roundedScale: theme.radius
                onActiveFocusChanged: win.typing = activeFocus
            }
            RowLayout {
                spacing: 10
                ColumnLayout {
                    spacing: 1
                    Label { text: qsTr("Value type"); color: win.muted; font.pixelSize: 10 }
                    ComboBox {
                        id: addType
                        Layout.preferredWidth: 160
                        model: win.valueTypes
                        currentIndex: backend.valueType
                        Material.roundedScale: theme.radius
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Label { text: qsTr("Value"); color: win.muted; font.pixelSize: 10 }
                    TextField {
                        id: addValue
                        Layout.fillWidth: true
                        font.pixelSize: 12
                        Material.roundedScale: theme.radius
                        onActiveFocusChanged: win.typing = activeFocus
                    }
                }
            }
            Label { text: qsTr("Description"); color: win.muted; font.pixelSize: 10 }
            TextField {
                id: addDescription
                Layout.fillWidth: true
                placeholderText: qsTr("What is it?")
                font.pixelSize: 12
                Material.roundedScale: theme.radius
                onActiveFocusChanged: win.typing = activeFocus
                onAccepted: addButton.clicked()
            }
            Label {
                id: addNote
                Layout.fillWidth: true
                visible: text.length > 0
                color: win.bad
                wrapMode: Text.Wrap
                font.pixelSize: 11
            }
            RowLayout {
                spacing: 8
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Cancel")
                    flat: true
                    Material.roundedScale: theme.radius
                    onClicked: addDialog.close()
                }
                PrimaryButton {
                    id: addButton
                    text: qsTr("Add")
                    onClicked: {
                        if (backend.addEntry(addAddress.text, addType.currentIndex, addValue.text, addDescription.text))
                            addDialog.close()
                        else
                            addNote.text = backend.tableNotice
                    }
                }
            }
        }
    }

    Dialog {
        id: editDialog
        objectName: "editDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        property int row: -1
        property var info: ({})
        title: qsTr("Edit the entry")
        padding: 24
        onOpened: { editNote.text = ""; editValue.forceActiveFocus() }
        onClosed: win.typing = false
        background: Rectangle {
            color: win.panel
            border.color: win.divider
            radius: Math.min(4, theme.radius)
        }

        ColumnLayout {
            spacing: 10
            implicitWidth: 460
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                text: editDialog.info.address || ""
                font.family: "monospace"
                font.pixelSize: 13
            }
            Label {
                text: win.typeName(editDialog.info.type !== undefined ? editDialog.info.type : 2)
                color: win.muted
                font.pixelSize: 11
            }
            Label { text: qsTr("Value"); color: win.muted; font.pixelSize: 10 }
            TextField {
                id: editValue
                Layout.fillWidth: true
                text: editDialog.info.value || ""
                font.family: "monospace"
                font.pixelSize: 12
                Material.roundedScale: theme.radius
                onActiveFocusChanged: win.typing = activeFocus
                onAccepted: editSave.clicked()
            }
            Label { text: qsTr("Description"); color: win.muted; font.pixelSize: 10 }
            TextField {
                id: editDescription
                Layout.fillWidth: true
                text: editDialog.info.description || ""
                font.pixelSize: 12
                Material.roundedScale: theme.radius
                onActiveFocusChanged: win.typing = activeFocus
            }
            Label {
                id: editNote
                Layout.fillWidth: true
                visible: text.length > 0
                color: win.bad
                wrapMode: Text.Wrap
                font.pixelSize: 11
            }
            RowLayout {
                spacing: 8
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Cancel")
                    flat: true
                    Material.roundedScale: theme.radius
                    onClicked: editDialog.close()
                }
                PrimaryButton {
                    id: editSave
                    text: qsTr("Save")
                    onClicked: {
                        if (backend.updateEntry(editDialog.row, editDescription.text, editValue.text))
                            editDialog.close()
                        else
                            editNote.text = backend.tableNotice
                    }
                }
            }
        }
    }

    Dialog {
        id: saveDialog
        objectName: "saveDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        property bool afterSaveQuit: false
        title: qsTr("Save the table")
        padding: 24
        onOpened: { saveName.forceActiveFocus(); saveName.selectAll() }
        onClosed: win.typing = false
        background: Rectangle {
            color: win.panel
            border.color: win.divider
            radius: Math.min(4, theme.radius)
        }

        ColumnLayout {
            spacing: 10
            implicitWidth: 460
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                text: qsTr("Tables live in Kook's own folder. A table keeps addresses, values and descriptions.")
                color: win.muted
                wrapMode: Text.Wrap
                font.pixelSize: 11
            }
            TextField {
                id: saveName
                Layout.fillWidth: true
                placeholderText: qsTr("Table name")
                font.pixelSize: 13
                Material.roundedScale: theme.radius
                onActiveFocusChanged: win.typing = activeFocus
                onAccepted: saveButton.clicked()
            }
            Label {
                id: saveNote
                Layout.fillWidth: true
                visible: text.length > 0
                color: win.bad
                wrapMode: Text.Wrap
                font.pixelSize: 11
            }
            RowLayout {
                spacing: 8
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Cancel")
                    flat: true
                    Material.roundedScale: theme.radius
                    onClicked: saveDialog.close()
                }
                PrimaryButton {
                    id: saveButton
                    text: qsTr("Save")
                    onClicked: {
                        if (backend.saveTable(saveName.text)) {
                            const quitAfter = saveDialog.afterSaveQuit
                            saveDialog.close()
                            if (quitAfter) {
                                win.quitting = true
                                Qt.quit()
                            }
                        } else {
                            saveNote.text = backend.tableNotice
                        }
                    }
                }
            }
        }
    }

    Dialog {
        id: openDialog
        objectName: "openDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        title: qsTr("Open a table")
        padding: 24
        onOpened: { tableChoices.currentIndex = -1; tableChoices.forceActiveFocus() }
        onClosed: win.typing = false
        background: Rectangle {
            color: win.panel
            border.color: win.divider
            radius: Math.min(4, theme.radius)
        }

        ColumnLayout {
            spacing: 10
            implicitWidth: 440
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            ListView {
                id: tableChoices
                Layout.fillWidth: true
                Layout.preferredHeight: 220
                clip: true
                model: backend.tableNames
                spacing: 2
                ScrollBar.vertical: ScrollBar {}
                Keys.onReturnPressed: {
                    if (currentIndex >= 0 && backend.loadTable(backend.tableNames[currentIndex]))
                        openDialog.close()
                }

                delegate: Rectangle {
                    required property int index
                    required property string modelData
                    width: ListView.view.width
                    height: 38
                    radius: Math.min(4, theme.radius)
                    color: ListView.isCurrentItem ? win.divider
                           : choiceMouse.containsMouse ? Qt.rgba(win.divider.r, win.divider.g, win.divider.b, 0.55)
                                                       : "transparent"
                    Label {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: parent.modelData
                        elide: Text.ElideRight
                        font.pixelSize: 12
                    }
                    MouseArea {
                        id: choiceMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: tableChoices.currentIndex = parent.index
                        onDoubleClicked: {
                            if (backend.loadTable(backend.tableNames[parent.index])) {
                                tableChoices.currentIndex = parent.index
                                openDialog.close()
                            }
                        }
                    }
                }
                Label {
                    anchors.centerIn: parent
                    width: parent.width - 30
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("No saved tables yet.")
                    color: win.muted
                    visible: tableChoices.count === 0
                }
            }
            Label {
                Layout.fillWidth: true
                text: backend.tableNotice
                color: win.muted
                wrapMode: Text.Wrap
                font.pixelSize: 11
                visible: backend.tableNotice.length > 0
            }
            RowLayout {
                spacing: 8
                Button {
                    text: qsTr("Delete")
                    flat: true
                    enabled: tableChoices.currentIndex >= 0
                    Material.roundedScale: theme.radius
                    onClicked: {
                        if (tableChoices.currentIndex >= 0) {
                            backend.deleteTable(backend.tableNames[tableChoices.currentIndex])
                            tableChoices.currentIndex = -1
                        }
                    }
                }
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Cancel")
                    flat: true
                    Material.roundedScale: theme.radius
                    onClicked: openDialog.close()
                }
                PrimaryButton {
                    text: qsTr("Open")
                    enabled: tableChoices.currentIndex >= 0
                    onClicked: {
                        if (backend.loadTable(backend.tableNames[tableChoices.currentIndex]))
                            openDialog.close()
                    }
                }
            }
        }
    }

    Dialog {
        id: quitDialog
        objectName: "quitDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        title: qsTr("Save the table first?")
        padding: 24
        background: Rectangle {
            color: win.panel
            border.color: win.divider
            radius: Math.min(4, theme.radius)
        }

        ColumnLayout {
            spacing: 14
            implicitWidth: 440
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Label {
                Layout.fillWidth: true
                text: qsTr("The table has changes that are not saved.")
                wrapMode: Text.Wrap
                font.pixelSize: 13
            }
            RowLayout {
                spacing: 8
                Button {
                    text: qsTr("Discard and quit")
                    flat: true
                    Material.roundedScale: theme.radius
                    onClicked: { win.quitting = true; Qt.quit() }
                }
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Cancel")
                    flat: true
                    Material.roundedScale: theme.radius
                    onClicked: quitDialog.close()
                }
                PrimaryButton {
                    text: qsTr("Save and quit")
                    onClicked: {
                        quitDialog.close()
                        if (backend.tableName.length > 0) {
                            if (backend.saveTable(backend.tableName)) {
                                win.quitting = true
                                Qt.quit()
                            }
                        } else {
                            win.prepareSaveDialog(true)
                        }
                    }
                }
            }
        }
    }

    Dialog {
        id: discardDialog
        objectName: "discardDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        property string pending: ""
        title: qsTr("Discard the unsaved table?")
        padding: 24
        background: Rectangle {
            color: win.panel
            border.color: win.divider
            radius: Math.min(4, theme.radius)
        }

        ColumnLayout {
            spacing: 14
            implicitWidth: 440
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Label {
                Layout.fillWidth: true
                text: qsTr("This table has changes that are not saved.")
                wrapMode: Text.Wrap
                font.pixelSize: 13
            }
            RowLayout {
                spacing: 8
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Cancel")
                    flat: true
                    Material.roundedScale: theme.radius
                    onClicked: discardDialog.close()
                }
                PrimaryButton {
                    text: qsTr("Discard")
                    onClicked: {
                        const what = discardDialog.pending
                        discardDialog.close()
                        if (what === "new")
                            backend.newTable()
                        else if (what === "open")
                            openDialog.open()
                    }
                }
            }
        }
    }
}
