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
    readonly property var activePane: filesWorkspace.activePane
    readonly property string layoutMode: width < 760 ? "compact" : (width < 1180 ? "regular" : "wide")
    readonly property bool compactLayout: layoutMode === "compact"
    readonly property bool wideLayout: layoutMode === "wide"
    readonly property bool persistentPlaces: !compactLayout
    readonly property bool persistentPreview: wideLayout
    readonly property bool verticalSplit: filesWorkspace.split && width < 980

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
        return "image://synapseicons/" + (name || "file-document") + "/" + size
    }

    component ToolbarButton: ToolButton {
        id: control
        property string iconId: "action-more"
        property string labelId: ""
        implicitWidth: window.compactLayout ? 34 : 38
        implicitHeight: window.compactLayout ? 34 : 36
        hoverEnabled: true
        Accessible.name: labelId.length > 0 ? qsTrId(labelId) : ""
        ToolTip.visible: hovered && labelId.length > 0
        ToolTip.text: labelId.length > 0 ? qsTrId(labelId) : ""
        contentItem: Image {
            source: window.iconSource(control.iconId, window.compactLayout ? 34 : 42)
            sourceSize: Qt.size(window.compactLayout ? 34 : 42,
                                window.compactLayout ? 34 : 42)
            fillMode: Image.PreserveAspectFit
            opacity: control.enabled ? 1 : 0.36
            smooth: true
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
        Layout.minimumWidth: window.verticalSplit || window.compactLayout ? 0 : 330
        Layout.minimumHeight: filesWorkspace.split && window.verticalSplit ? 120 : 0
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
                    iconId: "action-back"
                    labelId: "synapse.files.action.back"
                    enabled: pane && pane.canGoBack
                    onClicked: { filesWorkspace.activatePane(paneRoot.slot); pane.goBack() }
                }
                ToolbarButton {
                    iconId: "action-forward"
                    labelId: "synapse.files.action.forward"
                    enabled: pane && pane.canGoForward
                    onClicked: { filesWorkspace.activatePane(paneRoot.slot); pane.goForward() }
                }
                ToolbarButton {
                    iconId: "action-up"
                    labelId: "synapse.files.action.up"
                    enabled: pane && pane.canGoUp
                    onClicked: { filesWorkspace.activatePane(paneRoot.slot); pane.goUp() }
                }
                ToolbarButton {
                    iconId: "action-refresh"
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
                    Layout.preferredWidth: window.compactLayout ? 112 : 150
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
                    iconId: pane && pane.viewMode === "grid"
                        ? "action-list-view" : "action-grid-view"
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
                    cellWidth: window.compactLayout ? 112 : 132
                    cellHeight: window.compactLayout && window.verticalSplit ? 66
                        : (window.compactLayout ? 108 : 122)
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
                            anchors.margins: window.compactLayout && window.verticalSplit ? 4 : 9
                            spacing: window.compactLayout && window.verticalSplit ? 2 : 5
                            Image {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.preferredWidth: window.compactLayout && window.verticalSplit ? 34 : 52
                                Layout.preferredHeight: window.compactLayout && window.verticalSplit ? 34 : 52
                                source: window.iconSource(tile.iconName,
                                    window.compactLayout && window.verticalSplit ? 64 : 88)
                                sourceSize: Qt.size(window.compactLayout && window.verticalSplit ? 64 : 88,
                                                    window.compactLayout && window.verticalSplit ? 64 : 88)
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
                                visible: !(window.compactLayout && window.verticalSplit)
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
                    Image {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 58
                        height: 58
                        source: window.iconSource(pane && pane.searchQuery.length > 0
                            ? "action-search" : "file-folder-open", 88)
                        sourceSize: Qt.size(88, 88)
                        fillMode: Image.PreserveAspectFit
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
                    ToolTip.visible: hovered
                    ToolTip.text: pane && pane.showHidden
                        ? qsTrId("synapse.files.action.hide-hidden")
                        : qsTrId("synapse.files.action.show-hidden")
                    Accessible.name: ToolTip.text
                    onClicked: {
                        filesWorkspace.activatePane(paneRoot.slot)
                        pane.toggleHidden()
                    }
                    contentItem: Image {
                        source: window.iconSource(pane && pane.showHidden
                            ? "action-hidden-hide" : "action-hidden-show", 38)
                        sourceSize: Qt.size(38, 38)
                        fillMode: Image.PreserveAspectFit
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
        height: window.compactLayout ? 58 : 66
        color: window.panel
        border.color: window.border
        border.width: 1
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: window.compactLayout ? 8 : 16
            anchors.rightMargin: window.compactLayout ? 8 : 16
            spacing: window.compactLayout ? 5 : 9
            Rectangle {
                visible: !window.compactLayout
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
                visible: !window.compactLayout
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
                visible: window.wideLayout && filesWorkspace.layoutStatusMessageId.length > 0
                text: window.translated(filesWorkspace.layoutStatusMessageId, "")
                color: window.textSecondary
                font.pixelSize: 12
                elide: Text.ElideRight
                Layout.maximumWidth: 320
            }
            ToolbarButton {
                visible: window.wideLayout
                iconId: "action-swap-panes"
                labelId: "synapse.files.workspace.swap-panes"
                enabled: filesWorkspace.split
                onClicked: filesWorkspace.swapPanes()
            }
            ToolbarButton {
                iconId: "action-split-pane"
                labelId: filesWorkspace.split ? "synapse.files.workspace.unsplit"
                    : "synapse.files.workspace.split"
                onClicked: filesWorkspace.toggleSplit()
            }
            ToolbarButton {
                visible: !window.compactLayout
                iconId: "action-save-layout"
                labelId: "synapse.files.workspace.save-layout"
                onClicked: filesWorkspace.saveLayout()
            }
            ToolbarButton {
                visible: window.wideLayout
                iconId: "action-go-to"
                labelId: "synapse.files.action.goto"
                enabled: window.activePane
                onClicked: goToPopup.show()
            }
            ToolbarButton {
                visible: window.wideLayout
                iconId: "action-command-palette"
                labelId: "synapse.files.action.command-palette"
                enabled: window.activePane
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
                id: moreButton
                visible: !window.wideLayout
                iconId: "action-more"
                labelId: "synapse.files.action.more"
                onClicked: moreMenu.open()
                Menu {
                    id: moreMenu
                    y: moreButton.height + 6
                    MenuItem {
                        text: qsTrId("synapse.files.workspace.swap-panes")
                        enabled: filesWorkspace.split
                        onTriggered: filesWorkspace.swapPanes()
                    }
                    MenuItem {
                        text: filesWorkspace.split ? qsTrId("synapse.files.workspace.unsplit")
                            : qsTrId("synapse.files.workspace.split")
                        onTriggered: filesWorkspace.toggleSplit()
                    }
                    MenuItem {
                        text: qsTrId("synapse.files.workspace.save-layout")
                        onTriggered: filesWorkspace.saveLayout()
                    }
                    MenuSeparator {}
                    MenuItem {
                        text: qsTrId("synapse.files.action.goto")
                        enabled: window.activePane
                        onTriggered: goToPopup.show()
                    }
                    MenuItem {
                        text: qsTrId("synapse.files.action.command-palette")
                        enabled: window.activePane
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
        background: Rectangle {
            radius: 14
            color: window.panel
            border.color: window.border
        }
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
                ToolbarButton {
                    iconId: "action-close"
                    labelId: "synapse.files.action.close"
                    onClicked: placesPopup.close()
                }
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 4
                model: window.activePane ? window.activePane.places : null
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
                    onClicked: {
                        filesWorkspace.navigateActivePlace(index)
                        placesPopup.close()
                    }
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
        background: Rectangle {
            radius: 14
            color: window.panel
            border.color: window.border
        }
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
                ToolbarButton {
                    iconId: "action-close"
                    labelId: "synapse.files.action.close"
                    onClicked: previewPopup.close()
                }
            }
            Image {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: Math.min(150, previewPopup.width - 40)
                Layout.preferredHeight: Math.min(150, previewPopup.width - 40)
                source: window.activePane && window.activePane.previewUrl.toString().length > 0
                    ? window.activePane.previewUrl
                    : window.iconSource(window.activePane ? window.activePane.previewIconName : "", 192)
                sourceSize: Qt.size(192, 192)
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                cache: false
            }
            Text {
                Layout.fillWidth: true
                text: window.activePane ? window.activePane.previewName : ""
                color: window.textPrimary
                font.pixelSize: 16
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
            }
            Text {
                Layout.fillWidth: true
                text: window.activePane ? window.kindText(window.activePane.previewKind) : ""
                color: window.textSecondary
                horizontalAlignment: Text.AlignHCenter
            }
            Text {
                Layout.fillWidth: true
                text: window.activePane ? window.activePane.previewSize : ""
                color: window.textSecondary
                horizontalAlignment: Text.AlignHCenter
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: window.activePane && window.activePane.previewText.length > 0
                clip: true
                TextArea {
                    text: window.activePane ? window.activePane.previewText : ""
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.WrapAnywhere
                    color: window.textSecondary
                    font.family: "monospace"
                    background: Rectangle { color: window.canvas; radius: 9; border.color: window.border }
                }
            }
            Button {
                Layout.alignment: Qt.AlignHCenter
                text: qsTrId("synapse.files.action.open")
                enabled: window.activePane && window.activePane.selectedCount === 1
                onClicked: window.activePane.openSelected()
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
                anchors.leftMargin: window.compactLayout ? 6 : 12
                anchors.rightMargin: window.compactLayout ? 6 : 12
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
                        width: window.compactLayout ? Math.max(92, Math.min(150, titleText.implicitWidth + 36))
                            : Math.max(112, Math.min(210, titleText.implicitWidth + 48))
                        height: 38
                        onClicked: filesWorkspace.activateTab(index)
                        contentItem: RowLayout {
                            spacing: 7
                            Image {
                                Layout.preferredWidth: 22
                                Layout.preferredHeight: 22
                                source: window.iconSource(tabButton.paneCount === 2
                                    ? "action-split-pane" : "file-folder", 38)
                                sourceSize: Qt.size(38, 38)
                                fillMode: Image.PreserveAspectFit
                                opacity: tabButton.active ? 1 : 0.72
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
                    visible: !window.compactLayout
                    iconId: "action-previous-tab"
                    labelId: "synapse.files.workspace.move-tab-left"
                    enabled: filesWorkspace.activeTab > 0
                    onClicked: filesWorkspace.moveTab(filesWorkspace.activeTab,
                                                       filesWorkspace.activeTab - 1)
                }
                ToolbarButton {
                    visible: !window.compactLayout
                    iconId: "action-next-tab"
                    labelId: "synapse.files.workspace.move-tab-right"
                    enabled: filesWorkspace.activeTab + 1 < filesWorkspace.tabCount
                    onClicked: filesWorkspace.moveTab(filesWorkspace.activeTab,
                                                       filesWorkspace.activeTab + 1)
                }
                ToolbarButton {
                    iconId: "action-new-tab"
                    labelId: "synapse.files.workspace.new-tab"
                    enabled: filesWorkspace.canAddTab
                    onClicked: filesWorkspace.addTab()
                }
                ToolbarButton {
                    iconId: "action-close"
                    labelId: "synapse.files.workspace.close-tab"
                    enabled: filesWorkspace.canCloseTab
                    onClicked: filesWorkspace.closeActiveTab()
                }
                ToolbarButton {
                    id: tabMoreButton
                    visible: window.compactLayout
                    iconId: "action-more"
                    labelId: "synapse.files.action.more"
                    onClicked: tabMoreMenu.open()
                    Menu {
                        id: tabMoreMenu
                        y: tabMoreButton.height + 4
                        MenuItem {
                            text: qsTrId("synapse.files.workspace.move-tab-left")
                            enabled: filesWorkspace.activeTab > 0
                            onTriggered: filesWorkspace.moveTab(filesWorkspace.activeTab,
                                                                 filesWorkspace.activeTab - 1)
                        }
                        MenuItem {
                            text: qsTrId("synapse.files.workspace.move-tab-right")
                            enabled: filesWorkspace.activeTab + 1 < filesWorkspace.tabCount
                            onTriggered: filesWorkspace.moveTab(filesWorkspace.activeTab,
                                                                 filesWorkspace.activeTab + 1)
                        }
                    }
                }
            }
        }

        SplitView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: Qt.Horizontal
            handle: Rectangle { implicitWidth: 1; color: window.border }

            Rectangle {
                visible: window.persistentPlaces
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
                SplitView.minimumWidth: window.compactLayout ? 0 : 420
                color: window.canvas
                GridLayout {
                    anchors.fill: parent
                    anchors.margins: window.compactLayout ? 6 : 10
                    columns: filesWorkspace.split && !window.verticalSplit ? 2 : 1
                    columnSpacing: 8
                    rowSpacing: 8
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
                visible: window.persistentPreview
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
                            Image {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 66
                                height: 66
                                source: window.iconSource("action-preview", 96)
                                sourceSize: Qt.size(96, 96)
                                fillMode: Image.PreserveAspectFit
                                opacity: 0.78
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
