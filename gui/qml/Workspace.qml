// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window

ApplicationWindow {
    id: window
    width: 1440
    height: 860
    minimumWidth: 1080
    minimumHeight: 680
    visible: true
    title: qsTrId("synapse.files.title")
    color: filesTheme.background

    readonly property color canvas: filesTheme.background
    readonly property color panel: filesTheme.surface
    readonly property color panelRaised: filesTheme.surface
    readonly property color panelHover: filesTheme.surfaceHover
    readonly property color accent: filesTheme.accent
    readonly property color accentSoft: filesTheme.accentSoft
    readonly property color textPrimary: filesTheme.text
    readonly property color textSecondary: filesTheme.muted
    readonly property color border: filesTheme.border
    readonly property var activePane: filesWorkspace.activePane

    function translated(messageId, argument) {
        if (!messageId || messageId.length === 0)
            return ""
        const value = qsTrId(messageId)
        return argument && argument.length > 0 ? value.arg(argument) : value
    }

    function kindText(kind) {
        return kind && kind.length > 0 ? qsTrId("synapse.files.kind." + kind) : ""
    }

    function iconSource(name, size) {
        return "image://synapseicons/" + (name || "text-x-generic") + "/" + size
            + "/" + filesTheme.revision
    }

    component ToolbarButton: ToolButton {
        id: control
        property string glyph: ""
        property string labelId: ""
        implicitWidth: 38
        implicitHeight: 36
        hoverEnabled: true
        Accessible.name: labelId.length > 0 ? qsTrId(labelId) : ""
        ToolTip.visible: hovered && labelId.length > 0
        ToolTip.text: labelId.length > 0 ? qsTrId(labelId) : ""
        contentItem: Text {
            text: control.glyph
            color: control.enabled ? window.textPrimary : window.textSecondary
            font.pixelSize: 17
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 9
            color: control.down ? window.accentSoft
                : (control.hovered ? window.panelHover : "transparent")
            border.width: control.activeFocus ? 2 : 0
            border.color: window.accent
        }
    }

    component PaneView: Rectangle {
        id: paneRoot
        property var pane: null
        property int slot: 0
        function focusFilter() { filterField.forceActiveFocus() }
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumWidth: 330
        radius: 13
        color: window.canvas
        border.width: filesWorkspace.activePane === pane ? 2 : 1
        border.color: filesWorkspace.activePane === pane ? window.accent : window.border

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 8
            spacing: 7

            RowLayout {
                Layout.fillWidth: true
                spacing: 5
                ToolbarButton {
                    glyph: "‹"
                    labelId: "synapse.files.action.back"
                    enabled: pane && pane.canGoBack
                    onClicked: { filesWorkspace.activatePane(paneRoot.slot); pane.goBack() }
                }
                ToolbarButton {
                    glyph: "›"
                    labelId: "synapse.files.action.forward"
                    enabled: pane && pane.canGoForward
                    onClicked: { filesWorkspace.activatePane(paneRoot.slot); pane.goForward() }
                }
                ToolbarButton {
                    glyph: "↑"
                    labelId: "synapse.files.action.up"
                    enabled: pane && pane.canGoUp
                    onClicked: { filesWorkspace.activatePane(paneRoot.slot); pane.goUp() }
                }
                ToolbarButton {
                    glyph: "↻"
                    labelId: "synapse.files.action.refresh"
                    enabled: pane
                    onClicked: { filesWorkspace.activatePane(paneRoot.slot); pane.refresh() }
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 36
                    Layout.minimumWidth: 100
                    radius: 9
                    color: window.panel
                    border.color: window.border
                    Text {
                        anchors.fill: parent
                        anchors.leftMargin: 11
                        anchors.rightMargin: 11
                        text: pane ? pane.currentPath : ""
                        color: window.textPrimary
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideMiddle
                        font.pixelSize: 12
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: filesWorkspace.activatePane(paneRoot.slot)
                    }
                }
                TextField {
                    id: filterField
                    Layout.preferredWidth: 150
                    Layout.preferredHeight: 36
                    placeholderText: qsTrId("synapse.files.search.placeholder")
                    text: pane ? pane.searchQuery : ""
                    color: window.textPrimary
                    placeholderTextColor: window.textSecondary
                    selectByMouse: true
                    leftPadding: 10
                    rightPadding: 10
                    onActiveFocusChanged: if (activeFocus) filesWorkspace.activatePane(paneRoot.slot)
                    onTextEdited: if (pane) pane.setSearchQuery(text)
                    background: Rectangle {
                        radius: 9
                        color: window.panel
                        border.color: filterField.activeFocus ? window.accent : window.border
                        border.width: filterField.activeFocus ? 2 : 1
                    }
                }
                ToolbarButton {
                    glyph: pane && pane.viewMode === "grid" ? "☷" : "▦"
                    labelId: pane && pane.viewMode === "grid"
                        ? "synapse.files.action.list-view" : "synapse.files.action.grid-view"
                    onClicked: {
                        filesWorkspace.activatePane(paneRoot.slot)
                        pane.setViewMode(pane.viewMode === "grid" ? "list" : "grid")
                    }
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                StackLayout {
                    anchors.fill: parent
                    currentIndex: pane && pane.viewMode === "list" ? 1 : 0

                    GridView {
                    id: gridView
                    property bool pointerSelection: false
                    clip: true
                    activeFocusOnTab: true
                    keyNavigationEnabled: true
                    keyNavigationWraps: false
                    model: pane ? pane.items : null
                    cellWidth: 132
                    cellHeight: 122
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    Keys.onReturnPressed: if (currentIndex >= 0) pane.activateItem(currentIndex)
                    Keys.onEnterPressed: if (currentIndex >= 0) pane.activateItem(currentIndex)
                    Keys.onSpacePressed: if (currentIndex >= 0) pane.selectItem(currentIndex, true)
                    onActiveFocusChanged: if (activeFocus) filesWorkspace.activatePane(paneRoot.slot)
                    onCurrentIndexChanged: if (activeFocus && !pointerSelection && currentIndex >= 0)
                        pane.selectItem(currentIndex, false)
                    delegate: Rectangle {
                        id: tile
                        required property int index
                        required property string name
                        required property string iconName
                        required property string size
                        required property bool navigable
                        required property bool selected
                        width: gridView.cellWidth - 8
                        height: gridView.cellHeight - 8
                        radius: 13
                        color: selected ? window.accentSoft
                            : (tileMouse.containsMouse ? window.panelRaised : "transparent")
                        border.color: selected ? window.accent : "transparent"
                        border.width: selected ? 1 : 0
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 9
                            spacing: 5
                            Image {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.preferredWidth: 52
                                Layout.preferredHeight: 52
                                source: window.iconSource(tile.iconName, 88)
                                sourceSize: Qt.size(88, 88)
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                            }
                            Text {
                                Layout.fillWidth: true
                                text: tile.name
                                color: window.textPrimary
                                horizontalAlignment: Text.AlignHCenter
                                elide: Text.ElideMiddle
                                maximumLineCount: 1
                                font.pixelSize: 12
                            }
                            Text {
                                Layout.fillWidth: true
                                text: tile.navigable ? qsTrId("synapse.files.kind.folder") : tile.size
                                color: window.textSecondary
                                horizontalAlignment: Text.AlignHCenter
                                elide: Text.ElideRight
                                font.pixelSize: 10
                            }
                        }
                        MouseArea {
                            id: tileMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton
                            onClicked: function(mouse) {
                                filesWorkspace.activatePane(paneRoot.slot)
                                gridView.pointerSelection = true
                                gridView.currentIndex = tile.index
                                gridView.forceActiveFocus()
                                gridView.pointerSelection = false
                                pane.selectItem(tile.index, (mouse.modifiers & Qt.ControlModifier) !== 0)
                            }
                            onDoubleClicked: pane.activateItem(tile.index)
                        }
                    }
                }

                ListView {
                    id: listView
                    property bool pointerSelection: false
                    clip: true
                    activeFocusOnTab: true
                    keyNavigationEnabled: true
                    keyNavigationWraps: false
                    spacing: 3
                    model: pane ? pane.items : null
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    Keys.onReturnPressed: if (currentIndex >= 0) pane.activateItem(currentIndex)
                    Keys.onEnterPressed: if (currentIndex >= 0) pane.activateItem(currentIndex)
                    Keys.onSpacePressed: if (currentIndex >= 0) pane.selectItem(currentIndex, true)
                    onActiveFocusChanged: if (activeFocus) filesWorkspace.activatePane(paneRoot.slot)
                    onCurrentIndexChanged: if (activeFocus && !pointerSelection && currentIndex >= 0)
                        pane.selectItem(currentIndex, false)
                    delegate: Rectangle {
                        id: rowDelegate
                        required property int index
                        required property string name
                        required property string iconName
                        required property string size
                        required property double modifiedEpoch
                        required property bool navigable
                        required property bool selected
                        width: ListView.view.width
                        height: 50
                        radius: 9
                        color: selected ? window.accentSoft
                            : (rowMouse.containsMouse ? window.panelRaised : "transparent")
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 10
                            Image {
                                Layout.preferredWidth: 29
                                Layout.preferredHeight: 29
                                source: window.iconSource(rowDelegate.iconName, 58)
                                sourceSize: Qt.size(58, 58)
                                fillMode: Image.PreserveAspectFit
                            }
                            Text {
                                Layout.fillWidth: true
                                text: rowDelegate.name
                                color: window.textPrimary
                                elide: Text.ElideMiddle
                                font.pixelSize: 13
                            }
                            Text {
                                Layout.preferredWidth: 92
                                text: rowDelegate.navigable
                                    ? qsTrId("synapse.files.kind.folder") : rowDelegate.size
                                color: window.textSecondary
                                horizontalAlignment: Text.AlignRight
                                font.pixelSize: 11
                            }
                            Text {
                                Layout.preferredWidth: 126
                                visible: paneRoot.width > 520
                                text: new Date(rowDelegate.modifiedEpoch * 1000).toLocaleString(
                                    Qt.locale(localization.currentLocale), Locale.ShortFormat)
                                color: window.textSecondary
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                                font.pixelSize: 11
                            }
                        }
                        MouseArea {
                            id: rowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton
                            onClicked: function(mouse) {
                                filesWorkspace.activatePane(paneRoot.slot)
                                listView.pointerSelection = true
                                listView.currentIndex = rowDelegate.index
                                listView.forceActiveFocus()
                                listView.pointerSelection = false
                                pane.selectItem(rowDelegate.index,
                                    (mouse.modifiers & Qt.ControlModifier) !== 0)
                            }
                            onDoubleClicked: pane.activateItem(rowDelegate.index)
                        }
                    }
                    }
                }

                Column {
                    anchors.centerIn: parent
                    visible: pane && !pane.busy
                        && (pane.viewMode === "grid" ? gridView.count : listView.count) === 0
                    spacing: 8
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "◇"
                        color: window.accent
                        font.pixelSize: 40
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: pane && pane.searchQuery.length > 0
                            ? qsTrId("synapse.files.empty.search") : qsTrId("synapse.files.empty.folder")
                        color: window.textSecondary
                        font.pixelSize: 13
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 24
                BusyIndicator {
                    Layout.preferredWidth: 16
                    Layout.preferredHeight: 16
                    running: pane && pane.busy
                    visible: running
                }
                Text {
                    Layout.fillWidth: true
                    text: pane ? window.translated(pane.statusMessageId, pane.statusArgument) : ""
                    color: window.textSecondary
                    elide: Text.ElideRight
                    font.pixelSize: 11
                }
                Text {
                    text: pane && pane.selectedCount > 0
                        ? qsTrId("synapse.files.status.selected").arg(pane.selectedCount) : ""
                    color: window.textSecondary
                    font.pixelSize: 11
                }
                ToolButton {
                    id: hiddenButton
                    text: pane && pane.showHidden ? "◉" : "○"
                    ToolTip.visible: hovered
                    ToolTip.text: pane && pane.showHidden
                        ? qsTrId("synapse.files.action.hide-hidden")
                        : qsTrId("synapse.files.action.show-hidden")
                    onClicked: {
                        filesWorkspace.activatePane(paneRoot.slot)
                        pane.toggleHidden()
                    }
                    contentItem: Text {
                        text: hiddenButton.text
                        color: window.textSecondary
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle { color: "transparent" }
                }
            }
        }
    }

    Shortcut { sequences: [StandardKey.Refresh]; enabled: activePane; onActivated: activePane.refresh() }
    Shortcut { sequences: [StandardKey.Find]; enabled: activePane; onActivated: paneFilterShortcut() }
    Shortcut { sequence: "Ctrl+L"; enabled: activePane; onActivated: goToPopup.show() }
    Shortcut { sequence: "Ctrl+Shift+P"; enabled: activePane; onActivated: commandPalette.show() }
    Shortcut { sequence: "Ctrl+T"; enabled: filesWorkspace.canAddTab; onActivated: filesWorkspace.addTab() }
    Shortcut { sequence: "Ctrl+W"; enabled: filesWorkspace.canCloseTab; onActivated: filesWorkspace.closeActiveTab() }
    Shortcut { sequence: "Alt+Left"; enabled: activePane && activePane.canGoBack; onActivated: activePane.goBack() }
    Shortcut { sequence: "Alt+Right"; enabled: activePane && activePane.canGoForward; onActivated: activePane.goForward() }
    Shortcut { sequence: "Alt+Up"; enabled: activePane && activePane.canGoUp; onActivated: activePane.goUp() }

    function paneFilterShortcut() {
        if (filesWorkspace.activePane === filesWorkspace.secondaryPane && filesWorkspace.split)
            secondaryPaneView.focusFilter()
        else
            primaryPaneView.focusFilter()
    }

    header: Rectangle {
        height: 66
        color: window.panel
        border.color: window.border
        border.width: 1
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            spacing: 9
            Rectangle {
                Layout.preferredWidth: 38
                Layout.preferredHeight: 38
                radius: 12
                color: window.accent
                Text {
                    anchors.centerIn: parent
                    text: "S"
                    color: filesTheme.onAccent
                    font.pixelSize: 19
                    font.weight: Font.Bold
                }
            }
            Text {
                text: qsTrId("synapse.files.title")
                color: window.textPrimary
                font.pixelSize: 17
                font.weight: Font.DemiBold
            }
            Rectangle {
                Layout.preferredWidth: readOnlyLabel.implicitWidth + 18
                Layout.preferredHeight: 27
                radius: 9
                color: window.accentSoft
                Text {
                    id: readOnlyLabel
                    anchors.centerIn: parent
                    text: qsTrId("synapse.files.workspace.read-only")
                    color: window.textPrimary
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                }
            }
            Item { Layout.fillWidth: true }
            Text {
                visible: filesWorkspace.layoutStatusMessageId.length > 0
                text: window.translated(filesWorkspace.layoutStatusMessageId, "")
                color: window.textSecondary
                font.pixelSize: 12
                elide: Text.ElideRight
                Layout.maximumWidth: 320
            }
            ToolbarButton {
                glyph: "⇆"
                labelId: "synapse.files.workspace.swap-panes"
                enabled: filesWorkspace.split
                onClicked: filesWorkspace.swapPanes()
            }
            ToolbarButton {
                glyph: filesWorkspace.split ? "▣" : "◫"
                labelId: filesWorkspace.split ? "synapse.files.workspace.unsplit"
                    : "synapse.files.workspace.split"
                onClicked: filesWorkspace.toggleSplit()
            }
            ToolbarButton {
                glyph: "✓"
                labelId: "synapse.files.workspace.save-layout"
                onClicked: filesWorkspace.saveLayout()
            }
            ToolbarButton {
                glyph: "⌁"
                labelId: "synapse.files.action.goto"
                enabled: window.activePane
                onClicked: goToPopup.show()
            }
            ToolbarButton {
                glyph: "⌘"
                labelId: "synapse.files.action.command-palette"
                enabled: window.activePane
                onClicked: commandPalette.show()
            }
            ToolbarButton {
                id: languageButton
                glyph: "文"
                labelId: "synapse.files.action.language"
                onClicked: languageMenu.open()
                Menu {
                    id: languageMenu
                    y: languageButton.height + 6
                    MenuItem {
                        text: qsTrId("synapse.files.language.italian")
                        checkable: true
                        checked: localization.currentLocale === "it_IT"
                        onTriggered: localization.setLocale("it_IT")
                    }
                    MenuItem {
                        text: qsTrId("synapse.files.language.english")
                        checkable: true
                        checked: localization.currentLocale === "en_US"
                        onTriggered: localization.setLocale("en_US")
                    }
                }
            }
        }
    }

    GoTo {
        id: goToPopup
        parent: window.contentItem
        backend: window.activePane
        panelColor: window.panelRaised
        fieldColor: window.panel
        hoverColor: window.panelHover
        accentColor: window.accent
        textColor: window.textPrimary
        secondaryTextColor: window.textSecondary
        borderColor: window.border
    }

    CommandPalette {
        id: commandPalette
        parent: window.contentItem
        backend: window.activePane
        panelColor: window.panelRaised
        fieldColor: window.panel
        hoverColor: window.panelHover
        accentColor: window.accent
        textColor: window.textPrimary
        secondaryTextColor: window.textSecondary
        borderColor: window.border
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            color: window.panel
            border.color: window.border
            border.width: 1
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 5
                ListView {
                    id: tabView
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    orientation: ListView.Horizontal
                    spacing: 5
                    clip: true
                    model: filesWorkspace.tabs
                    delegate: ToolButton {
                        id: tabButton
                        required property int index
                        required property string title
                        required property int paneCount
                        required property bool active
                        width: Math.max(112, Math.min(210, titleText.implicitWidth + 48))
                        height: 38
                        onClicked: filesWorkspace.activateTab(index)
                        contentItem: RowLayout {
                            spacing: 7
                            Text {
                                text: tabButton.paneCount === 2 ? "◫" : "□"
                                color: tabButton.active ? "white" : window.textSecondary
                            }
                            Text {
                                id: titleText
                                Layout.fillWidth: true
                                text: tabButton.title
                                color: tabButton.active ? "white" : window.textSecondary
                                elide: Text.ElideMiddle
                                font.pixelSize: 12
                                font.weight: tabButton.active ? Font.DemiBold : Font.Normal
                            }
                        }
                        background: Rectangle {
                            radius: 10
                            color: tabButton.active ? window.accentSoft
                                : (tabButton.hovered ? window.panelHover : "transparent")
                            border.color: tabButton.active ? window.accent : "transparent"
                            border.width: tabButton.active ? 1 : 0
                        }
                    }
                }
                ToolbarButton {
                    glyph: "←"
                    labelId: "synapse.files.workspace.move-tab-left"
                    enabled: filesWorkspace.activeTab > 0
                    onClicked: filesWorkspace.moveTab(filesWorkspace.activeTab,
                                                       filesWorkspace.activeTab - 1)
                }
                ToolbarButton {
                    glyph: "→"
                    labelId: "synapse.files.workspace.move-tab-right"
                    enabled: filesWorkspace.activeTab + 1 < filesWorkspace.tabCount
                    onClicked: filesWorkspace.moveTab(filesWorkspace.activeTab,
                                                       filesWorkspace.activeTab + 1)
                }
                ToolbarButton {
                    glyph: "+"
                    labelId: "synapse.files.workspace.new-tab"
                    enabled: filesWorkspace.canAddTab
                    onClicked: filesWorkspace.addTab()
                }
                ToolbarButton {
                    glyph: "×"
                    labelId: "synapse.files.workspace.close-tab"
                    enabled: filesWorkspace.canCloseTab
                    onClicked: filesWorkspace.closeActiveTab()
                }
            }
        }

        SplitView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: Qt.Horizontal
            handle: Rectangle { implicitWidth: 1; color: window.border }

            Rectangle {
                SplitView.preferredWidth: 190
                SplitView.minimumWidth: 165
                SplitView.maximumWidth: 245
                color: window.panel
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8
                    Text {
                        text: qsTrId("synapse.files.sidebar.places")
                        color: window.textSecondary
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        font.letterSpacing: 1.1
                        leftPadding: 7
                    }
                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 3
                        model: activePane ? activePane.places : null
                        delegate: ItemDelegate {
                            id: placeDelegate
                            required property int index
                            required property string labelId
                            required property string iconName
                            required property bool available
                            required property bool active
                            width: ListView.view.width
                            height: available ? 42 : 0
                            visible: available
                            enabled: available
                            onClicked: filesWorkspace.navigateActivePlace(index)
                            contentItem: RowLayout {
                                spacing: 9
                                Image {
                                    Layout.preferredWidth: 20
                                    Layout.preferredHeight: 20
                                    source: window.iconSource(placeDelegate.iconName, 40)
                                    sourceSize: Qt.size(40, 40)
                                    fillMode: Image.PreserveAspectFit
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: qsTrId(placeDelegate.labelId)
                                    color: placeDelegate.active ? window.textPrimary : window.textSecondary
                                    font.pixelSize: 13
                                    font.weight: placeDelegate.active ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }
                            }
                            background: Rectangle {
                                radius: 9
                                color: placeDelegate.active ? window.accentSoft
                                    : (placeDelegate.hovered ? window.panelHover : "transparent")
                            }
                        }
                    }
                }
            }

            Rectangle {
                SplitView.fillWidth: true
                SplitView.minimumWidth: 650
                color: window.canvas
                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8
                    PaneView {
                        id: primaryPaneView
                        pane: filesWorkspace.primaryPane
                        slot: 0
                    }
                    PaneView {
                        id: secondaryPaneView
                        visible: filesWorkspace.split
                        pane: filesWorkspace.secondaryPane
                        slot: 1
                    }
                }
            }

            Rectangle {
                SplitView.preferredWidth: 285
                SplitView.minimumWidth: 235
                SplitView.maximumWidth: 380
                color: window.panel
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 15
                    spacing: 11
                    Text {
                        text: qsTrId("synapse.files.preview.title")
                        color: window.textSecondary
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        font.letterSpacing: 1.1
                    }
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        ColumnLayout {
                            anchors.fill: parent
                            visible: activePane && activePane.previewName.length > 0
                            spacing: 10
                            Item {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 170
                                Image {
                                    anchors.fill: parent
                                    anchors.margins: 4
                                    visible: activePane && activePane.previewUrl.toString().length > 0
                                    source: activePane ? activePane.previewUrl : ""
                                    fillMode: Image.PreserveAspectFit
                                    asynchronous: true
                                    cache: false
                                }
                                Image {
                                    anchors.centerIn: parent
                                    width: 84
                                    height: 84
                                    visible: activePane && activePane.previewUrl.toString().length === 0
                                    source: window.iconSource(activePane ? activePane.previewIconName : "", 136)
                                    sourceSize: Qt.size(136, 136)
                                    fillMode: Image.PreserveAspectFit
                                }
                            }
                            Text {
                                Layout.fillWidth: true
                                text: activePane ? activePane.previewName : ""
                                color: window.textPrimary
                                font.pixelSize: 17
                                font.weight: Font.DemiBold
                                wrapMode: Text.Wrap
                                horizontalAlignment: Text.AlignHCenter
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: qsTrId("synapse.files.preview.type"); color: window.textSecondary; font.pixelSize: 11 }
                                Item { Layout.fillWidth: true }
                                Text { text: window.kindText(activePane ? activePane.previewKind : ""); color: window.textPrimary; font.pixelSize: 11 }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: qsTrId("synapse.files.preview.size"); color: window.textSecondary; font.pixelSize: 11 }
                                Item { Layout.fillWidth: true }
                                Text { text: activePane ? activePane.previewSize : ""; color: window.textPrimary; font.pixelSize: 11 }
                            }
                            ScrollView {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                visible: activePane && activePane.previewText.length > 0
                                clip: true
                                TextArea {
                                    text: activePane ? activePane.previewText : ""
                                    readOnly: true
                                    selectByMouse: true
                                    wrapMode: TextEdit.WrapAnywhere
                                    color: window.textSecondary
                                    font.family: "monospace"
                                    font.pixelSize: 11
                                    background: Rectangle {
                                        color: window.panel
                                        radius: 9
                                        border.color: window.border
                                    }
                                }
                            }
                            Button {
                                Layout.alignment: Qt.AlignHCenter
                                text: qsTrId("synapse.files.action.open")
                                enabled: activePane && activePane.selectedCount === 1
                                onClicked: activePane.openSelected()
                            }
                        }
                        Column {
                            anchors.centerIn: parent
                            visible: !activePane || activePane.previewName.length === 0
                            spacing: 10
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: "▧"
                                color: window.textSecondary
                                font.pixelSize: 44
                            }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 190
                                text: qsTrId("synapse.files.preview.empty")
                                color: window.textSecondary
                                wrapMode: Text.Wrap
                                horizontalAlignment: Text.AlignHCenter
                                font.pixelSize: 13
                            }
                        }
                    }
                }
            }
        }
    }
}
