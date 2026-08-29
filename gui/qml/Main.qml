// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window

ApplicationWindow {
    id: window
    width: 1180
    height: 760
    minimumWidth: 560
    minimumHeight: 420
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
    readonly property color danger: filesTheme.urgent
    readonly property string layoutMode: width < 760 ? "compact" : (width < 1120 ? "regular" : "wide")
    readonly property bool compactLayout: layoutMode === "compact"
    readonly property bool wideLayout: layoutMode === "wide"
    readonly property bool persistentPlaces: !compactLayout
    readonly property bool persistentPreview: wideLayout

    function translated(messageId, argument) {
        if (!messageId || messageId.length === 0)
            return ""
        const value = qsTrId(messageId)
        return argument && argument.length > 0 ? value.arg(argument) : value
    }

    function kindText(kind) {
        if (!kind || kind.length === 0)
            return ""
        return qsTrId("synapse.files.kind." + kind)
    }

    function iconSource(name, size) {
        return "image://synapseicons/" + (name || "file-document") + "/" + size
    }

    component ToolbarButton: ToolButton {
        id: control
        property string iconId: "action-more"
        property string labelId: ""
        implicitWidth: window.compactLayout ? 34 : 40
        implicitHeight: window.compactLayout ? 34 : 38
        hoverEnabled: true
        Accessible.name: labelId.length > 0 ? qsTrId(labelId) : ""
        ToolTip.visible: hovered && labelId.length > 0
        ToolTip.text: labelId.length > 0 ? qsTrId(labelId) : ""
        contentItem: Image {
            source: window.iconSource(control.iconId, window.compactLayout ? 36 : 44)
            sourceSize: Qt.size(window.compactLayout ? 36 : 44,
                                window.compactLayout ? 36 : 44)
            fillMode: Image.PreserveAspectFit
            opacity: control.enabled ? 1 : 0.36
            smooth: true
        }
        background: Rectangle {
            radius: 10
            color: control.down ? window.accentSoft : (control.hovered ? window.panelHover : "transparent")
            border.width: control.activeFocus ? 2 : 0
            border.color: window.accent
        }
    }

    component ActionButton: Button {
        id: control
        property string labelId: ""
        property bool destructive: false
        text: labelId.length > 0 ? qsTrId(labelId) : ""
        hoverEnabled: true
        leftPadding: 16
        rightPadding: 16
        topPadding: 10
        bottomPadding: 10
        contentItem: Text {
            text: control.text
            color: control.destructive ? filesTheme.onUrgent : filesTheme.onAccent
            font.pixelSize: 14
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 10
            color: control.destructive
                ? (control.down ? Qt.darker(window.danger, 1.22)
                    : (control.hovered ? Qt.lighter(window.danger, 1.12) : window.danger))
                : (control.down ? Qt.darker(window.accent, 1.22)
                    : (control.hovered ? Qt.lighter(window.accent, 1.12) : window.accent))
            opacity: control.enabled ? 1 : 0.38
            border.width: control.activeFocus ? 2 : 0
            border.color: control.destructive ? filesTheme.onUrgent : filesTheme.onAccent
        }
    }

    Shortcut { sequences: [StandardKey.Refresh]; onActivated: filesBackend.refresh() }
    Shortcut { sequences: [StandardKey.Copy]; enabled: filesBackend.selectedCount > 0; onActivated: filesBackend.copySelected() }
    Shortcut { sequences: [StandardKey.Cut]; enabled: filesBackend.selectedCount > 0; onActivated: filesBackend.cutSelected() }
    Shortcut { sequences: [StandardKey.Paste]; enabled: filesBackend.canPaste; onActivated: filesBackend.pasteClipboard() }
    Shortcut { sequences: [StandardKey.Open]; enabled: filesBackend.selectedCount === 1; onActivated: filesBackend.openSelected() }
    Shortcut { sequences: [StandardKey.Find]; onActivated: searchField.forceActiveFocus() }
    Shortcut {
        sequence: "Ctrl+L"
        enabled: !filesBackend.mutationBusy && !filesBackend.planVisible
            && !filesBackend.batchRenameVisible
        onActivated: goToPopup.show()
    }
    Shortcut {
        sequence: "Ctrl+Shift+P"
        enabled: !filesBackend.mutationBusy && !filesBackend.planVisible
            && !filesBackend.batchRenameVisible
        onActivated: commandPalette.show()
    }
    Shortcut { sequence: "F2"; enabled: !filesBackend.mutationBusy && filesBackend.selectedCount === 1; onActivated: { nameDialog.mode = "rename"; nameDialog.open() } }
    Shortcut { sequence: "Alt+Left"; enabled: filesBackend.canGoBack; onActivated: filesBackend.goBack() }
    Shortcut { sequence: "Alt+Right"; enabled: filesBackend.canGoForward; onActivated: filesBackend.goForward() }
    Shortcut { sequence: "Alt+Up"; enabled: filesBackend.canGoUp; onActivated: filesBackend.goUp() }
    Shortcut { sequence: "Ctrl+Shift+N"; onActivated: { nameDialog.mode = "folder"; nameDialog.open() } }
    Shortcut { sequence: "Delete"; enabled: filesBackend.selectedCount > 0; onActivated: filesBackend.requestTrash() }
    Shortcut {
        sequence: "Ctrl+Shift+R"
        enabled: !filesBackend.mutationBusy && filesBackend.selectedCount > 0
        onActivated: batchRenameRuleDialog.open()
    }

    header: Rectangle {
        height: window.compactLayout ? 62 : 74
        color: window.panel
        border.color: window.border
        border.width: 1

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: window.compactLayout ? 8 : 18
            anchors.rightMargin: window.compactLayout ? 8 : 18
            spacing: window.compactLayout ? 5 : 10

            Rectangle {
                visible: !window.compactLayout
                Layout.preferredWidth: 40
                Layout.preferredHeight: 40
                radius: 13
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.lighter(window.accent, 1.16) }
                    GradientStop { position: 1; color: window.accent }
                }
                Text {
                    anchors.centerIn: parent
                    text: "S"
                    color: filesTheme.onAccent
                    font.pixelSize: 20
                    font.weight: Font.Bold
                }
            }

            ToolbarButton { iconId: "action-back"; labelId: "synapse.files.action.back"; enabled: filesBackend.canGoBack; onClicked: filesBackend.goBack() }
            ToolbarButton { iconId: "action-forward"; labelId: "synapse.files.action.forward"; enabled: filesBackend.canGoForward; onClicked: filesBackend.goForward() }
            ToolbarButton { iconId: "action-up"; labelId: "synapse.files.action.up"; enabled: filesBackend.canGoUp; onClicked: filesBackend.goUp() }
            ToolbarButton { iconId: "action-refresh"; labelId: "synapse.files.action.refresh"; onClicked: filesBackend.refresh() }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 42
                Layout.minimumWidth: window.compactLayout ? 72 : 220
                radius: 13
                color: window.panel
                border.color: window.border
                border.width: 1
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 10
                    Image {
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 22
                        source: window.iconSource("file-home", 44)
                        sourceSize: Qt.size(44, 44)
                        fillMode: Image.PreserveAspectFit
                    }
                    Text {
                        Layout.fillWidth: true
                        text: filesBackend.currentPath
                        color: window.textPrimary
                        elide: Text.ElideMiddle
                        font.pixelSize: 14
                    }
                }
            }

            TextField {
                id: searchField
                Layout.preferredWidth: window.compactLayout ? 108 : 230
                Layout.preferredHeight: 42
                placeholderText: qsTrId("synapse.files.search.placeholder")
                text: filesBackend.searchQuery
                color: window.textPrimary
                placeholderTextColor: window.textSecondary
                selectByMouse: true
                leftPadding: 14
                rightPadding: 14
                onTextEdited: filesBackend.setSearchQuery(text)
                background: Rectangle {
                    radius: 13
                    color: window.panel
                    border.color: searchField.activeFocus ? window.accent : window.border
                    border.width: searchField.activeFocus ? 2 : 1
                }
            }

            ToolbarButton {
                iconId: filesBackend.viewMode === "grid" ? "action-list-view" : "action-grid-view"
                labelId: filesBackend.viewMode === "grid"
                    ? "synapse.files.action.list-view" : "synapse.files.action.grid-view"
                onClicked: filesBackend.setViewMode(
                    filesBackend.viewMode === "grid" ? "list" : "grid")
            }
            ToolbarButton {
                visible: window.wideLayout
                iconId: "action-go-to"
                labelId: "synapse.files.action.goto"
                enabled: !filesBackend.mutationBusy && !filesBackend.planVisible
                    && !filesBackend.batchRenameVisible
                onClicked: goToPopup.show()
            }
            ToolbarButton {
                visible: window.wideLayout
                iconId: "action-command-palette"
                labelId: "synapse.files.action.command-palette"
                enabled: !filesBackend.mutationBusy && !filesBackend.planVisible
                    && !filesBackend.batchRenameVisible
                onClicked: commandPalette.show()
            }
            ToolbarButton {
                id: languageButton
                visible: window.wideLayout
                iconId: "action-language"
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
            ToolbarButton {
                visible: !window.persistentPlaces
                iconId: "action-sidebar"
                labelId: "synapse.files.sidebar.places"
                onClicked: placesPopup.open()
            }
            ToolbarButton {
                visible: !window.persistentPreview
                iconId: "action-preview"
                labelId: "synapse.files.preview.title"
                onClicked: previewPopup.open()
            }
            ToolbarButton {
                id: headerMoreButton
                visible: !window.wideLayout
                iconId: "action-more"
                labelId: "synapse.files.action.more"
                onClicked: headerMoreMenu.open()
                Menu {
                    id: headerMoreMenu
                    y: headerMoreButton.height + 5
                    MenuItem {
                        text: qsTrId("synapse.files.action.goto")
                        enabled: !filesBackend.mutationBusy && !filesBackend.planVisible
                            && !filesBackend.batchRenameVisible
                        onTriggered: goToPopup.show()
                    }
                    MenuItem {
                        text: qsTrId("synapse.files.action.command-palette")
                        enabled: !filesBackend.mutationBusy && !filesBackend.planVisible
                            && !filesBackend.batchRenameVisible
                        onTriggered: commandPalette.show()
                    }
                    MenuSeparator {}
                    Menu {
                        title: qsTrId("synapse.files.action.language")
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
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 56
            color: window.panel
            border.color: window.border
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: window.compactLayout ? 8 : 18
                anchors.rightMargin: window.compactLayout ? 8 : 18
                spacing: 5

                ToolbarButton { iconId: "action-new-folder"; labelId: "synapse.files.action.new-folder"; enabled: !filesBackend.mutationBusy; onClicked: { nameDialog.mode = "folder"; nameDialog.open() } }
                ToolbarButton { iconId: "action-new-file"; labelId: "synapse.files.action.new-file"; enabled: !filesBackend.mutationBusy; onClicked: { nameDialog.mode = "file"; nameDialog.open() } }
                Rectangle { visible: !window.compactLayout; Layout.preferredWidth: 1; Layout.preferredHeight: 28; color: window.border; Layout.leftMargin: 5; Layout.rightMargin: 5 }
                ToolbarButton { iconId: "action-rename"; labelId: "synapse.files.action.rename"; enabled: !filesBackend.mutationBusy && filesBackend.selectedCount === 1; onClicked: { nameDialog.mode = "rename"; nameDialog.open() } }
                ToolbarButton { visible: !window.compactLayout; iconId: "action-copy"; labelId: "synapse.files.action.copy"; enabled: filesBackend.selectedCount > 0; onClicked: filesBackend.copySelected() }
                ToolbarButton { visible: !window.compactLayout; iconId: "action-cut"; labelId: "synapse.files.action.cut"; enabled: filesBackend.selectedCount > 0; onClicked: filesBackend.cutSelected() }
                ToolbarButton { visible: !window.compactLayout; iconId: "action-paste"; labelId: "synapse.files.action.paste"; enabled: !filesBackend.mutationBusy && filesBackend.canPaste; onClicked: filesBackend.pasteClipboard() }
                ToolbarButton { iconId: "action-trash"; labelId: "synapse.files.action.trash"; enabled: !filesBackend.mutationBusy && filesBackend.selectedCount > 0; onClicked: filesBackend.requestTrash() }
                ToolbarButton {
                    visible: !window.compactLayout
                    iconId: "action-batch-rename"
                    labelId: "synapse.files.action.batch-rename"
                    enabled: !filesBackend.mutationBusy && filesBackend.selectedCount > 0
                    onClicked: batchRenameRuleDialog.open()
                }
                Item { Layout.fillWidth: true }
                ToolButton {
                    id: hiddenButton
                    property string labelText: filesBackend.showHidden
                        ? qsTrId("synapse.files.action.hide-hidden")
                        : qsTrId("synapse.files.action.show-hidden")
                    implicitWidth: window.compactLayout ? 38 : 158
                    implicitHeight: 38
                    Accessible.name: labelText
                    ToolTip.visible: hovered && window.compactLayout
                    ToolTip.text: labelText
                    onClicked: filesBackend.toggleHidden()
                    contentItem: RowLayout {
                        spacing: 7
                        Image {
                            Layout.preferredWidth: 28
                            Layout.preferredHeight: 28
                            source: window.iconSource(filesBackend.showHidden
                                ? "action-hidden-hide" : "action-hidden-show", 44)
                            sourceSize: Qt.size(44, 44)
                            fillMode: Image.PreserveAspectFit
                        }
                        Text {
                            visible: !window.compactLayout
                            Layout.fillWidth: true
                            text: hiddenButton.labelText
                            color: window.textSecondary
                            font.pixelSize: 13
                            elide: Text.ElideRight
                        }
                    }
                    background: Rectangle {
                        radius: 10
                        color: hiddenButton.hovered ? window.panelHover : "transparent"
                        border.color: filesBackend.showHidden ? window.accent : window.border
                        border.width: 1
                    }
                }
                ToolbarButton {
                    id: actionMoreButton
                    visible: window.compactLayout
                    iconId: "action-more"
                    labelId: "synapse.files.action.more"
                    onClicked: actionMoreMenu.open()
                    Menu {
                        id: actionMoreMenu
                        y: actionMoreButton.height + 4
                        MenuItem {
                            text: qsTrId("synapse.files.action.copy")
                            enabled: filesBackend.selectedCount > 0
                            onTriggered: filesBackend.copySelected()
                        }
                        MenuItem {
                            text: qsTrId("synapse.files.action.cut")
                            enabled: filesBackend.selectedCount > 0
                            onTriggered: filesBackend.cutSelected()
                        }
                        MenuItem {
                            text: qsTrId("synapse.files.action.paste")
                            enabled: !filesBackend.mutationBusy && filesBackend.canPaste
                            onTriggered: filesBackend.pasteClipboard()
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: qsTrId("synapse.files.action.batch-rename")
                            enabled: !filesBackend.mutationBusy && filesBackend.selectedCount > 0
                            onTriggered: batchRenameRuleDialog.open()
                        }
                    }
                }
            }
        }

        SplitView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: Qt.Horizontal
            handle: Rectangle {
                implicitWidth: 1
                color: window.border
            }

            Rectangle {
                visible: window.persistentPlaces
                SplitView.preferredWidth: 210
                SplitView.minimumWidth: 170
                SplitView.maximumWidth: 270
                color: window.panel

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8
                    Text {
                        text: qsTrId("synapse.files.sidebar.places")
                        color: window.textSecondary
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        font.letterSpacing: 1.2
                        leftPadding: 8
                    }
                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 4
                        model: filesBackend.places
                        delegate: ItemDelegate {
                            id: placeDelegate
                            required property int index
                            required property string labelId
                            required property string iconName
                            required property bool available
                            required property bool active
                            width: ListView.view.width
                            height: available ? 45 : 0
                            visible: available
                            enabled: available
                            leftPadding: 10
                            rightPadding: 10
                            onClicked: filesBackend.navigatePlace(index)
                            contentItem: RowLayout {
                                spacing: 11
                                Image {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22
                                    source: window.iconSource(placeDelegate.iconName, 44)
                                    sourceSize: Qt.size(44, 44)
                                    fillMode: Image.PreserveAspectFit
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: qsTrId(placeDelegate.labelId)
                                    color: placeDelegate.active ? window.textPrimary : window.textSecondary
                                    font.pixelSize: 14
                                    font.weight: placeDelegate.active ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }
                            }
                            background: Rectangle {
                                radius: 11
                                color: placeDelegate.active ? window.accentSoft
                                    : (placeDelegate.hovered ? window.panelHover : "transparent")
                                border.width: placeDelegate.activeFocus ? 2 : 0
                                border.color: window.accent
                            }
                        }
                    }
                }
            }

            Rectangle {
                SplitView.fillWidth: true
                SplitView.minimumWidth: window.compactLayout ? 0 : 430
                color: window.canvas

                StackLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    currentIndex: filesBackend.viewMode === "grid" ? 0 : 1

                    GridView {
                        id: gridView
                        property bool pointerSelection: false
                        clip: true
                        focus: filesBackend.viewMode === "grid"
                        activeFocusOnTab: true
                        keyNavigationEnabled: true
                        keyNavigationWraps: false
                        Keys.onReturnPressed: if (currentIndex >= 0) filesBackend.activateItem(currentIndex)
                        Keys.onEnterPressed: if (currentIndex >= 0) filesBackend.activateItem(currentIndex)
                        Keys.onSpacePressed: if (currentIndex >= 0) filesBackend.selectItem(currentIndex, true)
                        onCurrentIndexChanged: if (activeFocus && !pointerSelection && currentIndex >= 0) filesBackend.selectItem(currentIndex, false)
                        cellWidth: window.compactLayout ? 112 : 142
                        cellHeight: window.compactLayout ? 110 : 132
                        model: filesBackend.items
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar {}
                        delegate: Rectangle {
                            id: tile
                            required property int index
                            required property string name
                            required property string iconName
                            required property string size
                            required property bool navigable
                            required property bool selected
                            width: gridView.cellWidth - 10
                            height: gridView.cellHeight - 10
                            radius: 15
                            color: selected ? window.accentSoft : (tileMouse.containsMouse ? window.panelRaised : "transparent")
                            border.color: selected ? window.accent : "transparent"
                            border.width: selected ? 1 : 0

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 11
                                spacing: 7
                                Image {
                                    Layout.alignment: Qt.AlignHCenter
                                    Layout.preferredWidth: 58
                                    Layout.preferredHeight: 58
                                    source: window.iconSource(tile.iconName, 96)
                                    sourceSize: Qt.size(96, 96)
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
                                    font.pixelSize: 13
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: tile.navigable ? qsTrId("synapse.files.kind.folder") : tile.size
                                    color: window.textSecondary
                                    horizontalAlignment: Text.AlignHCenter
                                    elide: Text.ElideRight
                                    font.pixelSize: 11
                                }
                            }
                            MouseArea {
                                id: tileMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton
                                onClicked: function(mouse) {
                                    gridView.pointerSelection = true
                                    gridView.currentIndex = tile.index
                                    gridView.forceActiveFocus()
                                    gridView.pointerSelection = false
                                    filesBackend.selectItem(tile.index, (mouse.modifiers & Qt.ControlModifier) !== 0)
                                }
                                onDoubleClicked: filesBackend.activateItem(tile.index)
                            }
                        }
                    }

                    ListView {
                        id: listView
                        property bool pointerSelection: false
                        clip: true
                        focus: filesBackend.viewMode !== "grid"
                        activeFocusOnTab: true
                        keyNavigationEnabled: true
                        keyNavigationWraps: false
                        Keys.onReturnPressed: if (currentIndex >= 0) filesBackend.activateItem(currentIndex)
                        Keys.onEnterPressed: if (currentIndex >= 0) filesBackend.activateItem(currentIndex)
                        Keys.onSpacePressed: if (currentIndex >= 0) filesBackend.selectItem(currentIndex, true)
                        onCurrentIndexChanged: if (activeFocus && !pointerSelection && currentIndex >= 0) filesBackend.selectItem(currentIndex, false)
                        spacing: 4
                        model: filesBackend.items
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar {}
                        delegate: Rectangle {
                            id: rowDelegate
                            required property int index
                            required property string name
                            required property string kind
                            required property string iconName
                            required property string size
                            required property double modifiedEpoch
                            required property bool navigable
                            required property bool selected
                            width: ListView.view.width
                            height: 54
                            radius: 11
                            color: selected ? window.accentSoft : (rowMouse.containsMouse ? window.panelRaised : "transparent")
                            border.color: selected ? window.accent : "transparent"
                            border.width: selected ? 1 : 0
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                spacing: 12
                                Image {
                                    Layout.preferredWidth: 32
                                    Layout.preferredHeight: 32
                                    source: window.iconSource(rowDelegate.iconName, 64)
                                    sourceSize: Qt.size(64, 64)
                                    fillMode: Image.PreserveAspectFit
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: rowDelegate.name
                                    color: window.textPrimary
                                    elide: Text.ElideMiddle
                                    font.pixelSize: 14
                                }
                                Text {
                                    Layout.preferredWidth: 105
                                    text: rowDelegate.navigable ? qsTrId("synapse.files.kind.folder") : rowDelegate.size
                                    color: window.textSecondary
                                    horizontalAlignment: Text.AlignRight
                                    font.pixelSize: 12
                                }
                                Text {
                                    Layout.preferredWidth: 150
                                    text: new Date(rowDelegate.modifiedEpoch * 1000).toLocaleString(Qt.locale(localization.currentLocale), Locale.ShortFormat)
                                    color: window.textSecondary
                                    horizontalAlignment: Text.AlignRight
                                    elide: Text.ElideRight
                                    font.pixelSize: 12
                                }
                            }
                            MouseArea {
                                id: rowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton
                                onClicked: function(mouse) {
                                    listView.pointerSelection = true
                                    listView.currentIndex = rowDelegate.index
                                    listView.forceActiveFocus()
                                    listView.pointerSelection = false
                                    filesBackend.selectItem(rowDelegate.index, (mouse.modifiers & Qt.ControlModifier) !== 0)
                                }
                                onDoubleClicked: filesBackend.activateItem(rowDelegate.index)
                            }
                        }
                    }
                }

                Column {
                    anchors.centerIn: parent
                    spacing: 12
                    visible: !filesBackend.busy
                        && (filesBackend.viewMode === "grid" ? gridView.count : listView.count) === 0
                    Image {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 72
                        height: 72
                        source: window.iconSource(filesBackend.searchQuery.length > 0
                            ? "action-search" : "file-folder-open", 96)
                        sourceSize: Qt.size(96, 96)
                        fillMode: Image.PreserveAspectFit
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: filesBackend.searchQuery.length > 0
                            ? qsTrId("synapse.files.empty.search") : qsTrId("synapse.files.empty.folder")
                        color: window.textSecondary
                        font.pixelSize: 15
                    }
                }
            }

            Rectangle {
                visible: window.persistentPreview
                SplitView.preferredWidth: 310
                SplitView.minimumWidth: 250
                SplitView.maximumWidth: 420
                color: window.panel

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 12
                    Text {
                        text: qsTrId("synapse.files.preview.title")
                        color: window.textSecondary
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        font.letterSpacing: 1.2
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        ColumnLayout {
                            anchors.fill: parent
                            visible: filesBackend.previewName.length > 0
                            spacing: 12
                            Item {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 190
                                Image {
                                    anchors.fill: parent
                                    anchors.margins: 4
                                    visible: filesBackend.previewUrl.toString().length > 0
                                    source: filesBackend.previewUrl
                                    fillMode: Image.PreserveAspectFit
                                    asynchronous: true
                                    cache: false
                                }
                                Image {
                                    anchors.centerIn: parent
                                    width: 92
                                    height: 92
                                    visible: filesBackend.previewUrl.toString().length === 0
                                    source: window.iconSource(filesBackend.previewIconName, 144)
                                    sourceSize: Qt.size(144, 144)
                                    fillMode: Image.PreserveAspectFit
                                }
                            }
                            Text {
                                Layout.fillWidth: true
                                text: filesBackend.previewName
                                color: window.textPrimary
                                font.pixelSize: 18
                                font.weight: Font.DemiBold
                                wrapMode: Text.Wrap
                                horizontalAlignment: Text.AlignHCenter
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: qsTrId("synapse.files.preview.type"); color: window.textSecondary; font.pixelSize: 12 }
                                Item { Layout.fillWidth: true }
                                Text { text: window.kindText(filesBackend.previewKind); color: window.textPrimary; font.pixelSize: 12 }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: qsTrId("synapse.files.preview.size"); color: window.textSecondary; font.pixelSize: 12 }
                                Item { Layout.fillWidth: true }
                                Text { text: filesBackend.previewSize; color: window.textPrimary; font.pixelSize: 12 }
                            }
                            ScrollView {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                visible: filesBackend.previewText.length > 0
                                clip: true
                                TextArea {
                                    text: filesBackend.previewText
                                    readOnly: true
                                    selectByMouse: true
                                    wrapMode: TextEdit.WrapAnywhere
                                    color: window.textSecondary
                                    font.family: "monospace"
                                    font.pixelSize: 12
                                    background: Rectangle { color: window.panel; radius: 10; border.color: window.border }
                                }
                            }
                            ActionButton {
                                Layout.alignment: Qt.AlignHCenter
                                labelId: "synapse.files.action.open"
                                enabled: filesBackend.selectedCount === 1
                                onClicked: filesBackend.openSelected()
                            }
                        }

                        Column {
                            anchors.centerIn: parent
                            visible: filesBackend.previewName.length === 0
                            spacing: 12
                            Image {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 72
                                height: 72
                                source: window.iconSource("action-preview", 96)
                                sourceSize: Qt.size(96, 96)
                                fillMode: Image.PreserveAspectFit
                                opacity: 0.78
                            }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 210
                                text: qsTrId("synapse.files.preview.empty")
                                color: window.textSecondary
                                wrapMode: Text.Wrap
                                horizontalAlignment: Text.AlignHCenter
                                font.pixelSize: 14
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            color: window.panel
            border.color: window.border
            border.width: 1
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 15
                anchors.rightMargin: 15
                spacing: 10
                BusyIndicator {
                    Layout.preferredWidth: 18
                    Layout.preferredHeight: 18
                    running: filesBackend.busy
                    visible: running
                }
                Text {
                    Layout.fillWidth: true
                    text: window.translated(filesBackend.statusMessageId, filesBackend.statusArgument)
                    color: window.textSecondary
                    elide: Text.ElideRight
                    font.pixelSize: 12
                }
                Text {
                    text: filesBackend.selectedCount > 0
                        ? qsTrId("synapse.files.status.selected").arg(filesBackend.selectedCount) : ""
                    color: window.textSecondary
                    font.pixelSize: 12
                }
            }
        }
    }

    Popup {
        id: placesPopup
        parent: window.contentItem
        width: Math.min(340, parent ? parent.width - 24 : 340)
        height: Math.min(520, parent ? parent.height - 24 : 520)
        x: 12
        y: 12
        padding: 12
        modal: false
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle { radius: 14; color: window.panel; border.color: window.border }
        contentItem: ColumnLayout {
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    text: qsTrId("synapse.files.sidebar.places")
                    color: window.textPrimary
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }
                ToolbarButton { iconId: "action-close"; labelId: "synapse.files.action.close"; onClicked: placesPopup.close() }
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 4
                model: filesBackend.places
                delegate: ItemDelegate {
                    id: popupPlace
                    required property int index
                    required property string labelId
                    required property string iconName
                    required property bool available
                    required property bool active
                    width: ListView.view.width
                    height: available ? 44 : 0
                    visible: available
                    enabled: available
                    onClicked: { filesBackend.navigatePlace(index); placesPopup.close() }
                    contentItem: RowLayout {
                        spacing: 9
                        Image {
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22
                            source: window.iconSource(popupPlace.iconName, 44)
                            sourceSize: Qt.size(44, 44)
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTrId(popupPlace.labelId)
                            color: popupPlace.active ? window.textPrimary : window.textSecondary
                            elide: Text.ElideRight
                        }
                    }
                    background: Rectangle {
                        radius: 9
                        color: popupPlace.active ? window.accentSoft
                            : (popupPlace.hovered ? window.panelHover : "transparent")
                    }
                }
            }
        }
    }

    Popup {
        id: previewPopup
        parent: window.contentItem
        width: Math.min(380, parent ? parent.width - 24 : 380)
        height: Math.min(560, parent ? parent.height - 24 : 560)
        x: parent ? Math.max(12, parent.width - width - 12) : 12
        y: 12
        padding: 14
        modal: false
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle { radius: 14; color: window.panel; border.color: window.border }
        contentItem: ColumnLayout {
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    text: qsTrId("synapse.files.preview.title")
                    color: window.textPrimary
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }
                ToolbarButton { iconId: "action-close"; labelId: "synapse.files.action.close"; onClicked: previewPopup.close() }
            }
            Image {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: Math.min(150, previewPopup.width - 40)
                Layout.preferredHeight: Math.min(150, previewPopup.width - 40)
                source: filesBackend.previewUrl.toString().length > 0
                    ? filesBackend.previewUrl : window.iconSource(filesBackend.previewIconName, 192)
                sourceSize: Qt.size(192, 192)
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                cache: false
            }
            Text {
                Layout.fillWidth: true
                text: filesBackend.previewName
                color: window.textPrimary
                font.pixelSize: 16
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
            }
            Text {
                Layout.fillWidth: true
                text: window.kindText(filesBackend.previewKind)
                color: window.textSecondary
                horizontalAlignment: Text.AlignHCenter
            }
            Text {
                Layout.fillWidth: true
                text: filesBackend.previewSize
                color: window.textSecondary
                horizontalAlignment: Text.AlignHCenter
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: filesBackend.previewText.length > 0
                clip: true
                TextArea {
                    text: filesBackend.previewText
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.WrapAnywhere
                    color: window.textSecondary
                    font.family: "monospace"
                    background: Rectangle { color: window.canvas; radius: 9; border.color: window.border }
                }
            }
            ActionButton {
                Layout.alignment: Qt.AlignHCenter
                labelId: "synapse.files.action.open"
                enabled: filesBackend.selectedCount === 1
                onClicked: filesBackend.openSelected()
            }
        }
    }

    GoTo {
        id: goToPopup
        parent: window.contentItem
        backend: filesBackend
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
        backend: filesBackend
        panelColor: window.panelRaised
        fieldColor: window.panel
        hoverColor: window.panelHover
        accentColor: window.accent
        textColor: window.textPrimary
        secondaryTextColor: window.textSecondary
        borderColor: window.border
    }

    Dialog {
        id: nameDialog
        property string mode: "folder"
        anchors.centerIn: parent
        modal: true
        width: Math.min(440, window.width - 24)
        title: mode === "folder" ? qsTrId("synapse.files.dialog.new-folder")
            : (mode === "file" ? qsTrId("synapse.files.dialog.new-file") : qsTrId("synapse.files.dialog.rename"))
        onOpened: {
            nameField.text = ""
            nameField.forceActiveFocus()
        }
        contentItem: ColumnLayout {
            spacing: 14
            Text {
                Layout.fillWidth: true
                text: nameDialog.mode === "rename" ? qsTrId("synapse.files.dialog.rename-description")
                    : qsTrId("synapse.files.dialog.name-description")
                color: window.textSecondary
                wrapMode: Text.Wrap
            }
            TextField {
                id: nameField
                Layout.fillWidth: true
                maximumLength: 255
                color: window.textPrimary
                selectByMouse: true
                placeholderText: qsTrId("synapse.files.dialog.name-placeholder")
                onAccepted: nameDialog.submit()
                background: Rectangle {
                    radius: 10
                    color: window.panel
                    border.color: nameField.activeFocus ? window.accent : window.border
                    border.width: nameField.activeFocus ? 2 : 1
                }
            }
        }
        footer: DialogButtonBox {
            Button { text: qsTrId("synapse.files.action.cancel"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
            Button {
                text: qsTrId("synapse.files.action.continue")
                enabled: nameField.text.length > 0
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            onAccepted: nameDialog.submit()
            onRejected: nameDialog.close()
        }
        function submit() {
            if (nameField.text.length === 0)
                return
            if (mode === "folder") filesBackend.requestCreateFolder(nameField.text)
            else if (mode === "file") filesBackend.requestCreateFile(nameField.text)
            else filesBackend.requestRename(nameField.text)
            close()
        }
        background: Rectangle { color: window.panelRaised; radius: 18; border.color: window.border }
    }

    Dialog {
        id: batchRenameRuleDialog
        anchors.centerIn: parent
        modal: true
        width: Math.min(500, window.width - 24)
        title: qsTrId("synapse.files.batch-rename.title")
        onOpened: {
            batchRule.currentIndex = 0
            batchText.text = ""
            batchMatch.text = ""
            batchReplacement.text = ""
            batchText.forceActiveFocus()
        }
        contentItem: ColumnLayout {
            spacing: 13
            Text {
                Layout.fillWidth: true
                text: qsTrId("synapse.files.batch-rename.description").arg(filesBackend.selectedCount)
                color: window.textSecondary
                wrapMode: Text.Wrap
            }
            ComboBox {
                id: batchRule
                Layout.fillWidth: true
                model: ["prefix", "suffix", "replace"]
                delegate: ItemDelegate {
                    required property int index
                    required property string modelData
                    width: ListView.view.width
                    text: qsTrId("synapse.files.batch-rename.rule." + modelData)
                    highlighted: batchRule.highlightedIndex === index
                }
                contentItem: Text {
                    leftPadding: 12
                    text: qsTrId("synapse.files.batch-rename.rule." + batchRule.currentText)
                    color: window.textPrimary
                    verticalAlignment: Text.AlignVCenter
                }
            }
            TextField {
                id: batchText
                Layout.fillWidth: true
                visible: batchRule.currentText !== "replace"
                maximumLength: 128
                placeholderText: batchRule.currentText === "suffix"
                    ? qsTrId("synapse.files.batch-rename.suffix-placeholder")
                    : qsTrId("synapse.files.batch-rename.prefix-placeholder")
                color: window.textPrimary
                selectByMouse: true
                background: Rectangle {
                    radius: 10
                    color: window.panel
                    border.color: batchText.activeFocus ? window.accent : window.border
                    border.width: batchText.activeFocus ? 2 : 1
                }
            }
            TextField {
                id: batchMatch
                Layout.fillWidth: true
                visible: batchRule.currentText === "replace"
                maximumLength: 128
                placeholderText: qsTrId("synapse.files.batch-rename.match-placeholder")
                color: window.textPrimary
                selectByMouse: true
                background: Rectangle {
                    radius: 10
                    color: window.panel
                    border.color: batchMatch.activeFocus ? window.accent : window.border
                    border.width: batchMatch.activeFocus ? 2 : 1
                }
            }
            TextField {
                id: batchReplacement
                Layout.fillWidth: true
                visible: batchRule.currentText === "replace"
                maximumLength: 128
                placeholderText: qsTrId("synapse.files.batch-rename.replacement-placeholder")
                color: window.textPrimary
                selectByMouse: true
                background: Rectangle {
                    radius: 10
                    color: window.panel
                    border.color: batchReplacement.activeFocus ? window.accent : window.border
                    border.width: batchReplacement.activeFocus ? 2 : 1
                }
            }
        }
        footer: DialogButtonBox {
            Button { text: qsTrId("synapse.files.action.cancel"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
            Button {
                text: qsTrId("synapse.files.action.continue")
                enabled: batchRule.currentText === "replace"
                    ? batchMatch.text.length > 0 : batchText.text.length > 0
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            onRejected: batchRenameRuleDialog.close()
            onAccepted: {
                const rule = batchRule.currentText
                filesBackend.requestBatchRename(rule,
                    rule === "replace" ? "" : batchText.text,
                    rule === "replace" ? batchMatch.text : "",
                    rule === "replace" ? batchReplacement.text : "")
                batchRenameRuleDialog.close()
            }
        }
        background: Rectangle { color: window.panelRaised; radius: 18; border.color: window.border }
    }

    Dialog {
        id: batchRenamePreviewDialog
        anchors.centerIn: parent
        modal: true
        width: Math.min(620, window.width - 24)
        height: Math.min(600, window.height - 24)
        visible: filesBackend.batchRenameVisible
        closePolicy: Popup.NoAutoClose
        title: qsTrId("synapse.files.batch-rename.preview-title")
        onVisibleChanged: if (visible) batchConfirmationField.text = ""
        contentItem: ColumnLayout {
            spacing: 12
            Text {
                Layout.fillWidth: true
                text: qsTrId("synapse.files.batch-rename.preview-description")
                    .arg(filesBackend.batchRenameCount)
                color: window.textPrimary
                wrapMode: Text.Wrap
            }
            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(260, contentHeight)
                Layout.minimumHeight: 54
                clip: true
                spacing: 4
                model: filesBackend.batchRenameRows
                ScrollBar.vertical: ScrollBar {}
                delegate: Rectangle {
                    required property string sourceName
                    required property string destinationName
                    width: ListView.view.width
                    height: 48
                    radius: 9
                    color: window.panel
                    border.color: window.border
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 10
                        Text {
                            Layout.fillWidth: true
                            text: sourceName
                            color: window.textSecondary
                            elide: Text.ElideMiddle
                            font.pixelSize: 12
                        }
                        Image {
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22
                            source: window.iconSource("action-forward", 36)
                            sourceSize: Qt.size(36, 36)
                            fillMode: Image.PreserveAspectFit
                        }
                        Text {
                            Layout.fillWidth: true
                            text: destinationName
                            color: window.textPrimary
                            elide: Text.ElideMiddle
                            font.pixelSize: 12
                        }
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: batchConfirmColumn.implicitHeight + 24
                radius: 12
                color: Qt.rgba(window.danger.r, window.danger.g, window.danger.b, 0.18)
                border.color: window.danger
                ColumnLayout {
                    id: batchConfirmColumn
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8
                    Text {
                        Layout.fillWidth: true
                        text: qsTrId("synapse.files.plan.destructive")
                            .arg(filesBackend.batchRenameConfirmation)
                        color: window.textPrimary
                        wrapMode: Text.Wrap
                        font.pixelSize: 13
                    }
                    TextField {
                        id: batchConfirmationField
                        Layout.fillWidth: true
                        placeholderText: filesBackend.batchRenameConfirmation
                        color: window.textPrimary
                        background: Rectangle { color: window.panel; radius: 9; border.color: window.danger }
                    }
                }
            }
        }
        footer: DialogButtonBox {
            Button {
                text: qsTrId("synapse.files.action.cancel")
                enabled: !filesBackend.mutationBusy
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            Button {
                text: qsTrId("synapse.files.action.apply")
                enabled: !filesBackend.mutationBusy
                    && batchConfirmationField.text === filesBackend.batchRenameConfirmation
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            onRejected: filesBackend.cancelPendingBatchRename()
            onAccepted: filesBackend.applyPendingBatchRename(batchConfirmationField.text)
        }
        background: Rectangle { color: window.panelRaised; radius: 18; border.color: window.border }
    }

    Dialog {
        id: planDialog
        anchors.centerIn: parent
        modal: true
        width: Math.min(500, window.width - 24)
        visible: filesBackend.planVisible
        closePolicy: Popup.NoAutoClose
        title: filesBackend.planTitleId.length > 0 ? qsTrId(filesBackend.planTitleId) : ""
        onVisibleChanged: if (visible) confirmationField.text = ""
        contentItem: ColumnLayout {
            spacing: 14
            Text {
                Layout.fillWidth: true
                text: qsTrId("synapse.files.plan.summary").arg(filesBackend.planCount)
                color: window.textPrimary
                wrapMode: Text.Wrap
                font.pixelSize: 15
            }
            Text {
                Layout.fillWidth: true
                visible: filesBackend.planDestination.length > 0
                text: qsTrId("synapse.files.plan.destination").arg(filesBackend.planDestination)
                color: window.textSecondary
                wrapMode: Text.WrapAnywhere
                font.pixelSize: 12
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: destructiveColumn.implicitHeight + 24
                visible: filesBackend.planDestructive
                radius: 12
                color: Qt.rgba(window.danger.r, window.danger.g, window.danger.b, 0.18)
                border.color: window.danger
                ColumnLayout {
                    id: destructiveColumn
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8
                    Text {
                        Layout.fillWidth: true
                        text: qsTrId("synapse.files.plan.destructive").arg(filesBackend.planConfirmation)
                        color: window.textPrimary
                        wrapMode: Text.Wrap
                        font.pixelSize: 13
                    }
                    TextField {
                        id: confirmationField
                        Layout.fillWidth: true
                        placeholderText: filesBackend.planConfirmation
                        color: window.textPrimary
                        background: Rectangle { color: window.panel; radius: 9; border.color: window.danger }
                    }
                }
            }
        }
        footer: DialogButtonBox {
            Button {
                text: qsTrId("synapse.files.action.cancel")
                enabled: !filesBackend.mutationBusy
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            Button {
                text: qsTrId("synapse.files.action.apply")
                enabled: !filesBackend.mutationBusy
                    && (!filesBackend.planDestructive || confirmationField.text === filesBackend.planConfirmation)
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            onRejected: filesBackend.cancelPendingPlan()
            onAccepted: filesBackend.applyPendingPlan(confirmationField.text)
        }
        background: Rectangle { color: window.panelRaised; radius: 18; border.color: window.border }
    }
}
