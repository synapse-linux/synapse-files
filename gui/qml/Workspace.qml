// SPDX-License-Identifier: MIT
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
    visible: filesWorkspace.startupFinished
    title: qsTrId("synapse.files.title")
    color: filesTheme.background
    palette.window: filesTheme.background
    palette.windowText: filesTheme.text
    palette.base: filesTheme.surface
    palette.alternateBase: filesTheme.surfaceHover
    palette.text: filesTheme.text
    palette.button: filesTheme.surface
    palette.buttonText: filesTheme.text
    palette.highlight: filesTheme.accent
    palette.highlightedText: filesTheme.onAccent
    palette.placeholderText: filesTheme.muted
    palette.mid: filesTheme.border
    palette.dark: filesTheme.border
    palette.light: filesTheme.surfaceHover
    palette.toolTipBase: filesTheme.surface
    palette.toolTipText: filesTheme.text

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
    readonly property var activePane: filesWorkspace.activePane
    readonly property var actionPane: filesWorkspace.actionPane
    readonly property string layoutMode: width < 760 ? "compact" : (width < 1180 ? "regular" : "wide")
    readonly property bool compactLayout: layoutMode === "compact"
    readonly property bool wideLayout: layoutMode === "wide"
    readonly property bool persistentPlaces: !compactLayout
    readonly property bool persistentPreview: wideLayout
    readonly property bool verticalSplit: filesWorkspace.split && width < 980
    property real inspectorZoom: 1.0
    property bool inspectorFit: true

    function translated(messageId, argument) {
        if (!messageId || messageId.length === 0)
            return ""
        const value = qsTrId(messageId)
        return argument && argument.length > 0 ? value.arg(argument) : value
    }

    function kindText(kind) {
        return kind && kind.length > 0 ? qsTrId("synapse.files.kind." + kind) : ""
    }

    function groupText(groupId) {
        return groupId && groupId.length > 0
            ? qsTrId("synapse.files.group." + groupId) : ""
    }

    function densityValue(pane, compactValue, comfortableValue, spaciousValue) {
        if (!pane || pane.densityMode === "comfortable") return comfortableValue
        return pane.densityMode === "compact" ? compactValue : spaciousValue
    }

    function iconSource(name, size) {
        return "image://synapseicons/" + (name || "file-document") + "/" + size
    }

    function managedShortcut(shortcutId) {
        if (filesWorkspace.shortcutRevision < 0)
            return ""
        return filesWorkspace.shortcutFor(shortcutId)
    }

    Connections {
        target: window.activePane
        function onPreviewChanged() {
            window.inspectorZoom = 1.0
            window.inspectorFit = true
        }
    }

    function openReviewMoreMenu() {
        moreMenu.open()
    }

    function openReviewContextActions() {
        if (!window.activePane)
            return
        window.activePane.selectItem(0, false)
        window.openContextActions(window.activePane)
    }

    function openReviewRecursiveSearch() {
        if (!window.activePane)
            return
        recursiveSearch.showFor(window.activePane)
        window.activePane.requestRecursiveSearch("note", "any", "")
    }

    function openReviewInspector() {
        if (!window.activePane)
            return
        window.activePane.selectItem(0, false)
        if (!window.persistentPreview)
            previewPopup.open()
    }

    function openReviewDetailsFields() {
        if (!window.activePane)
            return
        window.activePane.setViewMode("details")
        if (filesWorkspace.activePane === filesWorkspace.secondaryPane)
            secondaryPaneView.openDetailFields()
        else
            primaryPaneView.openDetailFields()
    }

    function openReviewShortcuts() {
        shortcutsDialog.open()
    }

    function openReviewArchive() {
        if (!window.activePane)
            return
        window.activePane.selectItem(0, false)
        window.activePane.requestArchiveList()
    }

    function openNameDialog(mode) {
        if (!window.activePane || filesWorkspace.operationLocked)
            return
        nameDialog.backend = window.activePane
        nameDialog.mode = mode
        nameDialog.open()
    }

    function openBatchRenameDialog() {
        if (!window.activePane || filesWorkspace.operationLocked
                || window.activePane.selectedCount <= 0)
            return
        batchRenameRuleDialog.backend = window.activePane
        batchRenameRuleDialog.open()
    }

    function openContextActions(targetBackend) {
        if (!targetBackend || filesWorkspace.operationLocked)
            return
        contextActions.showFor(targetBackend)
    }

    function openRecursiveSearch() {
        if (!window.activePane || filesWorkspace.operationLocked)
            return
        recursiveSearch.showFor(window.activePane)
    }

    function openQuickAccessDialog() {
        if (!window.activePane || filesWorkspace.operationLocked)
            return
        quickAccessDialog.open()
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
        readonly property var detailFieldOptions: [
            {"id": "name", "label": "synapse.files.details.name", "required": true},
            {"id": "type", "label": "synapse.files.details.type", "required": false},
            {"id": "logical-size", "label": "synapse.files.details.logical-size", "required": false},
            {"id": "allocated", "label": "synapse.files.details.allocated", "required": false},
            {"id": "modified", "label": "synapse.files.details.modified", "required": false},
            {"id": "permissions", "label": "synapse.files.details.permissions", "required": false},
            {"id": "owner", "label": "synapse.files.details.owner", "required": false},
            {"id": "links", "label": "synapse.files.details.links", "required": false},
            {"id": "inode", "label": "synapse.files.details.inode", "required": false},
            {"id": "occupation", "label": "synapse.files.details.folder-occupation", "required": false},
            {"id": "contents", "label": "synapse.files.details.contents", "required": false}
        ]
        function focusFilter() { filterField.forceActiveFocus() }
        function openDetailFields() { detailFieldsMenu.open() }
        function detailFieldVisible(id) {
            return filesWorkspace.detailColumns.indexOf(id) >= 0
        }
        function detailTableWidth() {
            let value = 218
            if (detailFieldVisible("type")) value += 98
            if (detailFieldVisible("logical-size")) value += 83
            if (detailFieldVisible("allocated")) value += 83
            if (detailFieldVisible("modified")) value += 143
            if (detailFieldVisible("permissions")) value += 98
            if (detailFieldVisible("owner")) value += 83
            if (detailFieldVisible("links")) value += 46
            if (detailFieldVisible("inode")) value += 113
            if (detailFieldVisible("occupation")) value += 158
            if (detailFieldVisible("contents")) value += 128
            return value
        }
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumWidth: window.verticalSplit || window.compactLayout ? 0 : 330
        Layout.minimumHeight: filesWorkspace.split && window.verticalSplit ? 120 : 0
        radius: 13
        color: window.canvas
        border.width: filesWorkspace.activePane === pane ? 2 : 1
        border.color: filesWorkspace.activePane === pane ? window.accent : window.border

        DropArea {
            anchors.fill: parent
            z: 100
            enabled: pane && (pane.viewMode === "grid" || pane.viewMode === "list")
            keys: ["application/x-synapse-files-token"]
            onDropped: function(drop) {
                const token = drop.getDataAsString("application/x-synapse-files-token")
                const move = (drop.modifiers & Qt.ShiftModifier) !== 0
                if (filesWorkspace.dropInternalDrag(token, paneRoot.slot, move))
                    drop.acceptProposedAction()
            }
        }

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
                    id: detailFieldsButton
                    visible: pane && pane.viewMode === "details"
                    iconId: "action-sidebar"
                    labelId: "synapse.files.details.choose-fields"
                    enabled: pane && !filesWorkspace.operationLocked
                    onClicked: {
                        filesWorkspace.activatePane(paneRoot.slot)
                        detailFieldsMenu.open()
                    }
                    Menu {
                        id: detailFieldsMenu
                        y: detailFieldsButton.height + 4
                        Repeater {
                            model: paneRoot.detailFieldOptions
                            MenuItem {
                                required property var modelData
                                text: qsTrId(modelData.label)
                                checkable: true
                                checked: filesWorkspace.detailColumns.indexOf(modelData.id) >= 0
                                enabled: !modelData.required
                                onTriggered: filesWorkspace.setDetailColumnVisible(
                                    modelData.id, !filesWorkspace.detailColumnVisible(modelData.id))
                            }
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: qsTrId("synapse.files.details.reset-fields")
                            onTriggered: filesWorkspace.resetDetailColumns()
                        }
                    }
                }
                ToolbarButton {
                    id: paneViewButton
                    iconId: pane && pane.viewMode === "grid"
                        ? "action-grid-view" : "action-list-view"
                    labelId: "synapse.files.view.choose"
                    enabled: pane && !filesWorkspace.operationLocked
                    onClicked: {
                        filesWorkspace.activatePane(paneRoot.slot)
                        paneViewMenu.open()
                    }
                    Menu {
                        id: paneViewMenu
                        y: paneViewButton.height + 4
                        Repeater {
                            model: ["grid", "list", "details", "columns", "tree", "miller"]
                            MenuItem {
                                required property string modelData
                                text: qsTrId("synapse.files.view." + modelData)
                                checkable: true
                                checked: pane && pane.viewMode === modelData
                                onTriggered: if (pane) pane.setViewMode(modelData)
                            }
                        }
                        MenuSeparator {}
                        Menu {
                            title: qsTrId("synapse.files.presentation.group")
                            Repeater {
                                model: ["none", "kind"]
                                MenuItem {
                                    required property string modelData
                                    text: qsTrId("synapse.files.group-mode." + modelData)
                                    checkable: true
                                    checked: pane && pane.groupMode === modelData
                                    onTriggered: if (pane) pane.setGroupMode(modelData)
                                }
                            }
                        }
                        Menu {
                            title: qsTrId("synapse.files.presentation.density")
                            Repeater {
                                model: ["compact", "comfortable", "spacious"]
                                MenuItem {
                                    required property string modelData
                                    text: qsTrId("synapse.files.density." + modelData)
                                    checkable: true
                                    checked: pane && pane.densityMode === modelData
                                    onTriggered: if (pane) pane.setDensityMode(modelData)
                                }
                            }
                        }
                        Menu {
                            title: qsTrId("synapse.files.presentation.thumbnail-size")
                            enabled: pane && pane.viewMode === "grid"
                            Repeater {
                                model: [48, 64, 80]
                                MenuItem {
                                    required property int modelData
                                    text: qsTrId("synapse.files.thumbnail.size").arg(modelData)
                                    checkable: true
                                    checked: pane && pane.thumbnailSize === modelData
                                    onTriggered: if (pane) pane.setThumbnailSize(modelData)
                                }
                            }
                        }
                    }
                }
            }

            Item {
                id: viewHost
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                StackLayout {
                    anchors.fill: parent
                    currentIndex: !pane || pane.viewMode === "grid" ? 0
                        : (pane.viewMode === "list" ? 1
                            : (pane.viewMode === "details" ? 2
                                : (pane.viewMode === "columns" ? 3
                                    : (pane.viewMode === "tree" ? 4 : 5))))

                    GridView {
                    id: gridView
                    property bool pointerSelection: false
                    clip: true
                    activeFocusOnTab: true
                    keyNavigationEnabled: true
                    keyNavigationWraps: false
                    model: pane ? pane.items : null
                    cellWidth: Math.max(104, (pane ? pane.thumbnailSize : 64)
                        + window.densityValue(pane, 48, 68, 88))
                    cellHeight: Math.max(86, (pane ? pane.thumbnailSize : 64)
                        + window.densityValue(pane, 42, 62, 82)
                        + (pane && pane.groupMode !== "none" ? 18 : 0))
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
                        required property string groupId
                        required property bool groupStart
                        property string internalDragToken: ""
                        width: gridView.cellWidth - 8
                        height: gridView.cellHeight - 8
                        radius: 13
                        color: selected ? window.accentSoft
                            : (tileMouse.containsMouse ? window.panelRaised : "transparent")
                        border.color: selected ? window.accent : "transparent"
                        border.width: selected ? 1 : 0
                        Drag.active: tileDragHandler.active && internalDragToken.length > 0
                        Drag.dragType: Drag.Internal
                        Drag.keys: ["application/x-synapse-files-token"]
                        Drag.mimeData: internalDragToken.length > 0
                            ? {"application/x-synapse-files-token": internalDragToken} : ({})
                        Drag.hotSpot.x: width / 2
                        Drag.hotSpot.y: height / 2
                        DragHandler {
                            id: tileDragHandler
                            target: null
                            enabled: pane && pane.viewMode === "grid"
                            acceptedButtons: Qt.LeftButton
                            onActiveChanged: {
                                if (active) {
                                    filesWorkspace.activatePane(paneRoot.slot)
                                    pane.selectItem(tile.index, false)
                                    tile.internalDragToken = filesWorkspace.beginInternalDrag(
                                        paneRoot.slot)
                                } else if (tile.internalDragToken.length > 0) {
                                    const token = tile.internalDragToken
                                    tile.internalDragToken = ""
                                    Qt.callLater(function() {
                                        filesWorkspace.cancelInternalDrag(token)
                                    })
                                }
                            }
                        }
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: window.compactLayout && window.verticalSplit ? 4 : 9
                            spacing: window.densityValue(pane, 2, 5, 8)
                            Text {
                                Layout.fillWidth: true
                                visible: pane && pane.groupMode !== "none"
                                text: tile.groupStart ? window.groupText(tile.groupId) : ""
                                color: window.textSecondary
                                elide: Text.ElideRight
                                font.pixelSize: 9
                                font.weight: Font.DemiBold
                            }
                            Image {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.preferredWidth: pane ? pane.thumbnailSize : 64
                                Layout.preferredHeight: pane ? pane.thumbnailSize : 64
                                source: window.iconSource(tile.iconName, pane ? pane.thumbnailSize : 64)
                                sourceSize: Qt.size(pane ? pane.thumbnailSize : 64,
                                                    pane ? pane.thumbnailSize : 64)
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
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: function(mouse) {
                                filesWorkspace.activatePane(paneRoot.slot)
                                gridView.pointerSelection = true
                                gridView.currentIndex = tile.index
                                gridView.forceActiveFocus()
                                gridView.pointerSelection = false
                                pane.selectItem(tile.index, mouse.button === Qt.LeftButton
                                    && (mouse.modifiers & Qt.ControlModifier) !== 0)
                                if (mouse.button === Qt.RightButton)
                                    window.openContextActions(pane)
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
                    spacing: window.densityValue(pane, 1, 3, 5)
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
                        required property string groupId
                        required property bool groupStart
                        property string internalDragToken: ""
                        width: ListView.view.width
                        readonly property int contentHeight: window.densityValue(pane, 38, 50, 62)
                        height: contentHeight + (groupStart ? 22 : 0)
                        radius: 9
                        color: selected ? window.accentSoft
                            : (rowMouse.containsMouse ? window.panelRaised : "transparent")
                        Drag.active: rowDragHandler.active && internalDragToken.length > 0
                        Drag.dragType: Drag.Internal
                        Drag.keys: ["application/x-synapse-files-token"]
                        Drag.mimeData: internalDragToken.length > 0
                            ? {"application/x-synapse-files-token": internalDragToken} : ({})
                        Drag.hotSpot.x: width / 2
                        Drag.hotSpot.y: height / 2
                        DragHandler {
                            id: rowDragHandler
                            target: null
                            enabled: pane && pane.viewMode === "list"
                            acceptedButtons: Qt.LeftButton
                            onActiveChanged: {
                                if (active) {
                                    filesWorkspace.activatePane(paneRoot.slot)
                                    pane.selectItem(rowDelegate.index, false)
                                    rowDelegate.internalDragToken = filesWorkspace.beginInternalDrag(
                                        paneRoot.slot)
                                } else if (rowDelegate.internalDragToken.length > 0) {
                                    const token = rowDelegate.internalDragToken
                                    rowDelegate.internalDragToken = ""
                                    Qt.callLater(function() {
                                        filesWorkspace.cancelInternalDrag(token)
                                    })
                                }
                            }
                        }
                        Text {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.leftMargin: 10
                            height: rowDelegate.groupStart ? 22 : 0
                            visible: rowDelegate.groupStart
                            text: window.groupText(rowDelegate.groupId)
                            color: window.textSecondary
                            verticalAlignment: Text.AlignVCenter
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                        }
                        RowLayout {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: rowDelegate.contentHeight
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: window.densityValue(pane, 7, 10, 13)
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
                                visible: pane && pane.viewMode === "details" && paneRoot.width > 520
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
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: function(mouse) {
                                filesWorkspace.activatePane(paneRoot.slot)
                                listView.pointerSelection = true
                                listView.currentIndex = rowDelegate.index
                                listView.forceActiveFocus()
                                listView.pointerSelection = false
                                pane.selectItem(rowDelegate.index, mouse.button === Qt.LeftButton
                                    && (mouse.modifiers & Qt.ControlModifier) !== 0)
                                if (mouse.button === Qt.RightButton)
                                    window.openContextActions(pane)
                            }
                            onDoubleClicked: pane.activateItem(rowDelegate.index)
                        }
                    }
                    }

                    ListView {
                        id: detailsView
                        property bool pointerSelection: false
                        clip: true
                        activeFocusOnTab: true
                        keyNavigationEnabled: true
                        keyNavigationWraps: false
                        spacing: 1
                        model: pane ? pane.items : null
                        contentWidth: Math.max(width, paneRoot.detailTableWidth())
                        flickableDirection: Flickable.AutoFlickDirection
                        boundsBehavior: Flickable.StopAtBounds
                        headerPositioning: ListView.OverlayHeader
                        ScrollBar.vertical: ScrollBar {}
                        ScrollBar.horizontal: ScrollBar {}
                        Keys.onReturnPressed: if (currentIndex >= 0) pane.activateItem(currentIndex)
                        Keys.onEnterPressed: if (currentIndex >= 0) pane.activateItem(currentIndex)
                        Keys.onSpacePressed: if (currentIndex >= 0) pane.selectItem(currentIndex, true)
                        onActiveFocusChanged: if (activeFocus) filesWorkspace.activatePane(paneRoot.slot)
                        onCurrentIndexChanged: if (activeFocus && !pointerSelection && currentIndex >= 0)
                            pane.selectItem(currentIndex, false)
                        header: Rectangle {
                            width: detailsView.contentWidth
                            height: 36
                            z: 4
                            color: window.panel
                            border.color: window.border
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 8
                                Text { Layout.preferredWidth: 200; text: qsTrId("synapse.files.details.name"); color: window.textSecondary; font.pixelSize: 10; font.weight: Font.DemiBold }
                                Text { visible: paneRoot.detailFieldVisible("type"); Layout.preferredWidth: 90; text: qsTrId("synapse.files.details.type"); color: window.textSecondary; font.pixelSize: 10; font.weight: Font.DemiBold }
                                Text { visible: paneRoot.detailFieldVisible("logical-size"); Layout.preferredWidth: 75; text: qsTrId("synapse.files.details.logical-size"); color: window.textSecondary; horizontalAlignment: Text.AlignRight; font.pixelSize: 10; font.weight: Font.DemiBold }
                                Text { visible: paneRoot.detailFieldVisible("allocated"); Layout.preferredWidth: 75; text: qsTrId("synapse.files.details.allocated"); color: window.textSecondary; horizontalAlignment: Text.AlignRight; font.pixelSize: 10; font.weight: Font.DemiBold }
                                Text { visible: paneRoot.detailFieldVisible("modified"); Layout.preferredWidth: 135; text: qsTrId("synapse.files.details.modified"); color: window.textSecondary; horizontalAlignment: Text.AlignRight; font.pixelSize: 10; font.weight: Font.DemiBold }
                                Text { visible: paneRoot.detailFieldVisible("permissions"); Layout.preferredWidth: 90; text: qsTrId("synapse.files.details.permissions"); color: window.textSecondary; font.pixelSize: 10; font.weight: Font.DemiBold }
                                Text { visible: paneRoot.detailFieldVisible("owner"); Layout.preferredWidth: 75; text: qsTrId("synapse.files.details.owner"); color: window.textSecondary; font.pixelSize: 10; font.weight: Font.DemiBold }
                                Text { visible: paneRoot.detailFieldVisible("links"); Layout.preferredWidth: 38; text: qsTrId("synapse.files.details.links"); color: window.textSecondary; horizontalAlignment: Text.AlignRight; font.pixelSize: 10; font.weight: Font.DemiBold }
                                Text { visible: paneRoot.detailFieldVisible("inode"); Layout.preferredWidth: 105; text: qsTrId("synapse.files.details.inode"); color: window.textSecondary; horizontalAlignment: Text.AlignRight; font.pixelSize: 10; font.weight: Font.DemiBold }
                                Text { visible: paneRoot.detailFieldVisible("occupation"); Layout.preferredWidth: 150; text: qsTrId("synapse.files.details.folder-occupation"); color: window.textSecondary; horizontalAlignment: Text.AlignRight; font.pixelSize: 10; font.weight: Font.DemiBold }
                                Text { visible: paneRoot.detailFieldVisible("contents"); Layout.preferredWidth: 120; text: qsTrId("synapse.files.details.contents"); color: window.textSecondary; horizontalAlignment: Text.AlignRight; font.pixelSize: 10; font.weight: Font.DemiBold }
                            }
                        }
                        delegate: Rectangle {
                            id: detailRow
                            required property int index
                            required property string name
                            required property string kind
                            required property string iconName
                            required property string size
                            required property string allocatedSize
                            required property double modifiedEpoch
                            required property string permissions
                            required property string owner
                            required property double linkCount
                            required property string inode
                            required property string occupationLogicalSize
                            required property string occupationAllocatedSize
                            required property int occupationSharePermille
                            required property int occupationFileCount
                            required property int occupationDirectoryCount
                            required property bool occupationReady
                            required property bool occupationComplete
                            required property bool navigable
                            required property bool selected
                            required property string groupId
                            required property bool groupStart
                            width: detailsView.contentWidth
                            readonly property int contentHeight: window.densityValue(pane, 34, 42, 52)
                            height: contentHeight + (groupStart ? 22 : 0)
                            radius: 7
                            color: selected ? window.accentSoft
                                : (detailMouse.containsMouse ? window.panelRaised : "transparent")
                            border.color: selected ? window.accent : "transparent"
                            Text {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.leftMargin: 10
                                height: detailRow.groupStart ? 22 : 0
                                visible: detailRow.groupStart
                                text: window.groupText(detailRow.groupId)
                                color: window.textSecondary
                                verticalAlignment: Text.AlignVCenter
                                font.pixelSize: 10
                                font.weight: Font.DemiBold
                            }
                            RowLayout {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: detailRow.contentHeight
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 8
                                RowLayout {
                                    Layout.preferredWidth: 200
                                    spacing: 8
                                    Image {
                                        Layout.preferredWidth: 24
                                        Layout.preferredHeight: 24
                                        source: window.iconSource(detailRow.iconName, 48)
                                        sourceSize: Qt.size(48, 48)
                                    }
                                    Text { Layout.fillWidth: true; text: detailRow.name; color: window.textPrimary; elide: Text.ElideMiddle; font.pixelSize: 12 }
                                }
                                Text { visible: paneRoot.detailFieldVisible("type"); Layout.preferredWidth: 90; text: qsTrId("synapse.files.kind." + detailRow.kind); color: window.textSecondary; elide: Text.ElideRight; font.pixelSize: 11 }
                                Text { visible: paneRoot.detailFieldVisible("logical-size"); Layout.preferredWidth: 75; text: detailRow.navigable ? "-" : detailRow.size; color: window.textSecondary; horizontalAlignment: Text.AlignRight; font.pixelSize: 11 }
                                Text { visible: paneRoot.detailFieldVisible("allocated"); Layout.preferredWidth: 75; text: detailRow.allocatedSize; color: window.textSecondary; horizontalAlignment: Text.AlignRight; font.pixelSize: 11 }
                                Text { visible: paneRoot.detailFieldVisible("modified"); Layout.preferredWidth: 135; text: new Date(detailRow.modifiedEpoch * 1000).toLocaleString(Qt.locale(localization.currentLocale), Locale.ShortFormat); color: window.textSecondary; horizontalAlignment: Text.AlignRight; elide: Text.ElideRight; font.pixelSize: 11 }
                                Text { visible: paneRoot.detailFieldVisible("permissions"); Layout.preferredWidth: 90; text: detailRow.permissions; color: window.textSecondary; font.family: "monospace"; font.pixelSize: 10 }
                                Text { visible: paneRoot.detailFieldVisible("owner"); Layout.preferredWidth: 75; text: detailRow.owner; color: window.textSecondary; elide: Text.ElideRight; font.family: "monospace"; font.pixelSize: 10 }
                                Text { visible: paneRoot.detailFieldVisible("links"); Layout.preferredWidth: 38; text: detailRow.linkCount; color: window.textSecondary; horizontalAlignment: Text.AlignRight; font.pixelSize: 10 }
                                Text { visible: paneRoot.detailFieldVisible("inode"); Layout.preferredWidth: 105; text: detailRow.inode; color: window.textSecondary; horizontalAlignment: Text.AlignRight; elide: Text.ElideLeft; font.family: "monospace"; font.pixelSize: 10 }
                                ColumnLayout {
                                    visible: paneRoot.detailFieldVisible("occupation")
                                    Layout.preferredWidth: 150
                                    spacing: 2
                                    Text {
                                        Layout.fillWidth: true
                                        text: !detailRow.navigable ? "-"
                                            : (detailRow.occupationReady
                                                ? detailRow.occupationAllocatedSize
                                                : (pane && pane.occupationBusy
                                                    ? qsTrId("synapse.files.occupation.scanning") : "-"))
                                        color: detailRow.occupationComplete
                                            ? window.textPrimary : window.textSecondary
                                        horizontalAlignment: Text.AlignRight
                                        font.pixelSize: 10
                                        font.weight: Font.DemiBold
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        visible: detailRow.navigable && detailRow.occupationReady
                                        text: qsTrId("synapse.files.details.occupation-secondary")
                                            .arg(detailRow.occupationLogicalSize)
                                            .arg((detailRow.occupationSharePermille / 10).toLocaleString(
                                                Qt.locale(localization.currentLocale), "f", 1))
                                        color: window.textSecondary
                                        horizontalAlignment: Text.AlignRight
                                        font.pixelSize: 8
                                    }
                                    Rectangle {
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 3
                                        visible: detailRow.navigable && detailRow.occupationReady
                                        radius: 2
                                        color: window.panelHover
                                        Rectangle {
                                            width: parent.width * detailRow.occupationSharePermille / 1000
                                            height: parent.height
                                            radius: parent.radius
                                            color: window.accent
                                            opacity: detailRow.occupationComplete ? 0.86 : 0.42
                                        }
                                    }
                                }
                                Text {
                                    visible: paneRoot.detailFieldVisible("contents")
                                    Layout.preferredWidth: 120
                                    text: !detailRow.navigable ? "-"
                                        : (detailRow.occupationReady
                                            ? qsTrId("synapse.files.details.contents-value")
                                                .arg(detailRow.occupationFileCount)
                                                .arg(Math.max(0, detailRow.occupationDirectoryCount - 1))
                                            : (pane && pane.occupationBusy
                                                ? qsTrId("synapse.files.occupation.scanning") : "-"))
                                    color: detailRow.occupationComplete
                                        ? window.textPrimary : window.textSecondary
                                    horizontalAlignment: Text.AlignRight
                                    elide: Text.ElideRight
                                    font.pixelSize: 10
                                }
                            }
                            MouseArea {
                                id: detailMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                onClicked: function(mouse) {
                                    filesWorkspace.activatePane(paneRoot.slot)
                                    detailsView.pointerSelection = true
                                    detailsView.currentIndex = detailRow.index
                                    detailsView.forceActiveFocus()
                                    detailsView.pointerSelection = false
                                    pane.selectItem(detailRow.index, mouse.button === Qt.LeftButton
                                        && (mouse.modifiers & Qt.ControlModifier) !== 0)
                                    if (mouse.button === Qt.RightButton)
                                        window.openContextActions(pane)
                                }
                                onDoubleClicked: pane.activateItem(detailRow.index)
                            }
                        }
                    }

                    GridView {
                        id: columnsView
                        property bool pointerSelection: false
                        clip: true
                        activeFocusOnTab: true
                        flow: GridView.FlowTopToBottom
                        flickableDirection: Flickable.HorizontalFlick
                        model: pane ? pane.items : null
                        cellWidth: window.compactLayout ? 190 : 230
                        cellHeight: window.densityValue(pane, 34, 42, 52)
                            + (pane && pane.groupMode !== "none" ? 18 : 0)
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.horizontal: ScrollBar {}
                        Keys.onReturnPressed: if (currentIndex >= 0)
                            pane.activateItem(currentIndex)
                        Keys.onEnterPressed: if (currentIndex >= 0)
                            pane.activateItem(currentIndex)
                        Keys.onSpacePressed: if (currentIndex >= 0)
                            pane.selectItem(currentIndex, true)
                        onActiveFocusChanged: if (activeFocus)
                            filesWorkspace.activatePane(paneRoot.slot)
                        onCurrentIndexChanged: if (activeFocus && !pointerSelection
                                && currentIndex >= 0)
                            pane.selectItem(currentIndex, false)
                        delegate: Rectangle {
                            id: columnItem
                            required property int index
                            required property string name
                            required property string iconName
                            required property string size
                            required property bool navigable
                            required property bool selected
                            required property string groupId
                            required property bool groupStart
                            width: columnsView.cellWidth - 6
                            height: columnsView.cellHeight - 4
                            radius: 8
                            color: selected ? window.accentSoft
                                : (columnMouse.containsMouse ? window.panelRaised : "transparent")
                            border.color: selected ? window.accent : "transparent"
                            Text {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.leftMargin: 8
                                height: pane && pane.groupMode !== "none" ? 18 : 0
                                visible: pane && pane.groupMode !== "none"
                                text: columnItem.groupStart ? window.groupText(columnItem.groupId) : ""
                                color: window.textSecondary
                                verticalAlignment: Text.AlignVCenter
                                font.pixelSize: 9
                                font.weight: Font.DemiBold
                            }
                            RowLayout {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: window.densityValue(pane, 34, 42, 52)
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 8
                                Image {
                                    Layout.preferredWidth: 25
                                    Layout.preferredHeight: 25
                                    source: window.iconSource(columnItem.iconName, 50)
                                    sourceSize: Qt.size(50, 50)
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: columnItem.name
                                    color: window.textPrimary
                                    elide: Text.ElideMiddle
                                    font.pixelSize: 12
                                }
                                Text {
                                    visible: !window.compactLayout
                                    text: columnItem.navigable ? "" : columnItem.size
                                    color: window.textSecondary
                                    font.pixelSize: 10
                                }
                            }
                            MouseArea {
                                id: columnMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                onClicked: function(mouse) {
                                    filesWorkspace.activatePane(paneRoot.slot)
                                    columnsView.pointerSelection = true
                                    columnsView.currentIndex = columnItem.index
                                    columnsView.forceActiveFocus()
                                    columnsView.pointerSelection = false
                                    pane.selectItem(columnItem.index,
                                        mouse.button === Qt.LeftButton
                                            && (mouse.modifiers & Qt.ControlModifier) !== 0)
                                    if (mouse.button === Qt.RightButton)
                                        window.openContextActions(pane)
                                }
                                onDoubleClicked: pane.activateItem(columnItem.index)
                            }
                        }
                    }

                    ListView {
                        id: directoryTree
                        clip: true
                        visible: pane && pane.treeReady
                        enabled: pane && !pane.busy
                        activeFocusOnTab: true
                        keyNavigationEnabled: true
                        spacing: 0
                        model: pane ? pane.treeRows : null
                        currentIndex: -1
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar {}
                        Keys.onReturnPressed: if (currentIndex >= 0) pane.activateTreeItem(currentIndex)
                        Keys.onEnterPressed: if (currentIndex >= 0) pane.activateTreeItem(currentIndex)
                        onActiveFocusChanged: if (activeFocus)
                            filesWorkspace.activatePane(paneRoot.slot)
                        Connections {
                            target: pane
                            function onTreeRevealRequested(row) {
                                if (row >= 0) {
                                    directoryTree.currentIndex = row
                                    directoryTree.positionViewAtIndex(row, ListView.Contain)
                                }
                            }
                        }
                        delegate: Rectangle {
                            id: treeNode
                            required property int index
                            required property string name
                            required property string iconName
                            required property int depth
                            required property bool expandable
                            required property bool expanded
                            required property bool currentNode
                            required property bool lastSibling
                            required property int guideMask
                            required property bool branchContinues
                            width: ListView.view.width
                            height: 40
                            color: "transparent"

                            Rectangle {
                                id: treeNodeHighlight
                                x: Math.max(4, (treeNode.expandable ? treeToggle.x : treeIcon.x) - 4)
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.max(0, Math.min(treeNode.width - x - 4,
                                    treeLabel.x - x
                                    + Math.min(treeLabel.implicitWidth, treeLabel.width) + 10))
                                height: 32
                                radius: 8
                                visible: treeNode.currentNode || treeNodeMouse.containsMouse
                                    || treeToggleMouse.containsMouse
                                color: treeNode.currentNode ? window.accentSoft : window.panelRaised
                                border.width: treeNode.currentNode ? 1 : 0
                                border.color: treeNode.currentNode ? window.accent : "transparent"
                            }

                            Repeater {
                                model: treeNode.depth
                                Rectangle {
                                    required property int index
                                    x: 17 + index * 18
                                    y: 0
                                    width: 1
                                    height: treeNode.height
                                    visible: (treeNode.guideMask & (1 << index)) !== 0
                                    color: window.border
                                }
                            }
                            Rectangle {
                                x: 17 + Math.max(0, treeNode.depth - 1) * 18
                                y: 0
                                width: 1
                                height: treeNode.lastSibling ? treeNode.height / 2 : treeNode.height
                                visible: treeNode.depth > 0
                                color: window.border
                            }
                            Rectangle {
                                x: 17 + Math.max(0, treeNode.depth - 1) * 18
                                y: treeNode.height / 2
                                width: 18
                                height: 1
                                visible: treeNode.depth > 0
                                color: window.border
                            }
                            Rectangle {
                                x: 17 + treeNode.depth * 18
                                y: treeNode.height / 2
                                width: 1
                                height: treeNode.height / 2
                                visible: treeNode.branchContinues
                                color: window.border
                            }
                            Rectangle {
                                x: 17 + treeNode.depth * 18
                                y: treeNode.height / 2
                                width: 17
                                height: 1
                                visible: !treeNode.expandable
                                color: window.border
                            }
                            Rectangle {
                                id: treeToggle
                                x: 8 + treeNode.depth * 18
                                anchors.verticalCenter: parent.verticalCenter
                                width: 18
                                height: 18
                                visible: treeNode.expandable
                                radius: 5
                                color: treeToggleMouse.containsMouse ? window.panelHover : window.panel
                                border.color: treeNode.currentNode ? window.accent : window.border
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 8
                                    height: 1
                                    color: window.textSecondary
                                }
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 1
                                    height: 8
                                    visible: !treeNode.expanded
                                    color: window.textSecondary
                                }
                                MouseArea {
                                    id: treeToggleMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    enabled: treeNode.expandable
                                    onClicked: {
                                        filesWorkspace.activatePane(paneRoot.slot)
                                        pane.toggleTreeItem(treeNode.index)
                                    }
                                }
                            }
                            Image {
                                id: treeIcon
                                x: 34 + treeNode.depth * 18
                                anchors.verticalCenter: parent.verticalCenter
                                width: 24
                                height: 24
                                source: window.iconSource(treeNode.iconName, 48)
                                sourceSize: Qt.size(48, 48)
                            }
                            Text {
                                id: treeLabel
                                anchors.left: treeIcon.right
                                anchors.leftMargin: 8
                                anchors.right: parent.right
                                anchors.rightMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                text: treeNode.name
                                color: window.textPrimary
                                elide: Text.ElideMiddle
                                font.pixelSize: 12
                                font.weight: treeNode.currentNode ? Font.DemiBold : Font.Normal
                            }
                            MouseArea {
                                id: treeNodeMouse
                                anchors.left: treeIcon.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                hoverEnabled: true
                                onClicked: {
                                    filesWorkspace.activatePane(paneRoot.slot)
                                    directoryTree.currentIndex = treeNode.index
                                    directoryTree.forceActiveFocus()
                                }
                                onDoubleClicked: pane.activateTreeItem(treeNode.index)
                            }
                        }
                    }

                    ListView {
                        id: millerView
                        clip: true
                        enabled: pane && !pane.busy
                        orientation: ListView.Horizontal
                        spacing: 6
                        model: pane ? pane.millerColumns : null
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.horizontal: ScrollBar {}
                        delegate: Rectangle {
                            id: millerColumn
                            required property int index
                            required property string columnTitle
                            required property var columnItems
                            required property bool columnLoading
                            width: Math.max(180, Math.min(250, millerView.width * 0.44))
                            height: millerView.height
                            radius: 10
                            color: window.panel
                            border.color: millerColumn.index + 1 === millerView.count
                                ? window.accent : window.border
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 5
                                spacing: 4
                                ItemDelegate {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 34
                                    text: millerColumn.columnTitle
                                    onClicked: if (pane)
                                        pane.activateMillerColumn(millerColumn.index)
                                    contentItem: Text {
                                        text: parent.text
                                        color: window.textPrimary
                                        elide: Text.ElideMiddle
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                    background: Rectangle {
                                        radius: 7
                                        color: parent.hovered ? window.panelHover : "transparent"
                                    }
                                }
                                BusyIndicator {
                                    Layout.alignment: Qt.AlignHCenter
                                    Layout.preferredWidth: 24
                                    Layout.preferredHeight: 24
                                    running: millerColumn.columnLoading
                                    visible: running
                                }
                                ListView {
                                    id: millerItems
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    visible: !millerColumn.columnLoading
                                    clip: true
                                    spacing: 2
                                    model: millerColumn.columnItems
                                    ScrollBar.vertical: ScrollBar {}
                                    delegate: ItemDelegate {
                                        id: millerItem
                                        required property int index
                                        required property string name
                                        required property string iconName
                                        required property bool navigable
                                        required property bool selected
                                        width: ListView.view.width
                                        height: 36
                                        onClicked: if (pane)
                                            pane.selectMillerItem(millerColumn.index, index)
                                        onDoubleClicked: if (pane)
                                            pane.openMillerItem(millerColumn.index, index)
                                        contentItem: RowLayout {
                                            spacing: 7
                                            Image {
                                                Layout.preferredWidth: 22
                                                Layout.preferredHeight: 22
                                                source: window.iconSource(millerItem.iconName, 44)
                                                sourceSize: Qt.size(44, 44)
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                text: millerItem.name
                                                color: window.textPrimary
                                                elide: Text.ElideMiddle
                                                font.pixelSize: 11
                                            }
                                        }
                                        background: Rectangle {
                                            radius: 7
                                            color: millerItem.selected ? window.accentSoft
                                                : (millerItem.hovered ? window.panelHover : "transparent")
                                            border.color: millerItem.selected
                                                ? window.accent : "transparent"
                                        }
                                    }
                                }
                            }
                        }
                    }

                }

                Column {
                    id: flatEmptyState
                    anchors.centerIn: parent
                    anchors.verticalCenterOffset: pane && pane.viewMode === "details" ? 18 : 0
                    visible: pane && !pane.busy && (
                        (pane.viewMode === "grid" && gridView.count === 0)
                        || (pane.viewMode === "list" && listView.count === 0)
                        || (pane.viewMode === "details" && detailsView.count === 0)
                        || (pane.viewMode === "columns" && columnsView.count === 0))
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
            }
        }
    }

    Shortcut { sequence: window.managedShortcut("refresh"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked; onActivated: activePane.refresh() }
    Shortcut { sequence: window.managedShortcut("find"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked; onActivated: paneFilterShortcut() }
    Shortcut { sequence: window.managedShortcut("copy"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked && activePane.selectedCount > 0; onActivated: activePane.copySelected() }
    Shortcut { sequence: window.managedShortcut("cut"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked && activePane.selectedCount > 0; onActivated: activePane.cutSelected() }
    Shortcut { sequence: window.managedShortcut("paste"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked && activePane.canPaste; onActivated: activePane.pasteClipboard() }
    Shortcut { sequence: window.managedShortcut("open"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked && activePane.canOpenSelected; onActivated: activePane.openSelected() }
    Shortcut { sequence: window.managedShortcut("goto"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked; onActivated: goToPopup.show() }
    Shortcut { sequence: window.managedShortcut("command-palette"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked; onActivated: commandPalette.show() }
    Shortcut { sequence: window.managedShortcut("recursive-search"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked; onActivated: window.openRecursiveSearch() }
    Shortcut { sequence: window.managedShortcut("new-tab"); enabled: sequence.length > 0 && filesWorkspace.canAddTab && !filesWorkspace.operationLocked; onActivated: filesWorkspace.addTab() }
    Shortcut { sequence: window.managedShortcut("close-tab"); enabled: sequence.length > 0 && filesWorkspace.canCloseTab && !filesWorkspace.operationLocked; onActivated: filesWorkspace.closeActiveTab() }
    Shortcut { sequence: window.managedShortcut("back"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked && activePane.canGoBack; onActivated: activePane.goBack() }
    Shortcut { sequence: window.managedShortcut("forward"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked && activePane.canGoForward; onActivated: activePane.goForward() }
    Shortcut { sequence: window.managedShortcut("up"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked && activePane.canGoUp; onActivated: activePane.goUp() }
    Shortcut { sequence: window.managedShortcut("rename"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked && activePane.selectedCount === 1; onActivated: window.openNameDialog("rename") }
    Shortcut { sequence: window.managedShortcut("new-folder"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked; onActivated: window.openNameDialog("folder") }
    Shortcut { sequence: window.managedShortcut("trash"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked && activePane.selectedCount > 0; onActivated: activePane.requestTrash() }
    Shortcut { sequence: window.managedShortcut("batch-rename"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked && activePane.selectedCount > 0; onActivated: window.openBatchRenameDialog() }
    Shortcut { sequence: window.managedShortcut("permanent-delete"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked && activePane.selectedCount > 0; onActivated: activePane.requestPermanentDelete() }
    Shortcut { sequence: window.managedShortcut("undo"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked && activePane.canUndo; onActivated: activePane.requestUndo() }
    Shortcut { sequence: window.managedShortcut("redo"); enabled: sequence.length > 0 && activePane && !filesWorkspace.operationLocked && activePane.canRedo; onActivated: activePane.requestRedo() }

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
                enabled: filesWorkspace.split && !filesWorkspace.operationLocked
                onClicked: filesWorkspace.swapPanes()
            }
            ToolbarButton {
                iconId: "action-split-pane"
                labelId: filesWorkspace.split ? "synapse.files.workspace.unsplit"
                    : "synapse.files.workspace.split"
                enabled: !filesWorkspace.operationLocked
                onClicked: filesWorkspace.toggleSplit()
            }
            ToolbarButton {
                visible: !window.compactLayout
                iconId: "action-save-layout"
                labelId: "synapse.files.workspace.save-layout"
                enabled: !filesWorkspace.operationLocked
                onClicked: filesWorkspace.saveLayout()
            }
            ToolbarButton {
                visible: window.wideLayout
                iconId: "action-go-to"
                labelId: "synapse.files.action.goto"
                enabled: window.activePane && !filesWorkspace.operationLocked
                onClicked: goToPopup.show()
            }
            ToolbarButton {
                visible: window.wideLayout
                iconId: "action-command-palette"
                labelId: "synapse.files.action.command-palette"
                enabled: window.activePane && !filesWorkspace.operationLocked
                onClicked: commandPalette.show()
            }
            ToolbarButton {
                visible: window.wideLayout
                iconId: "action-search"
                labelId: "synapse.files.recursive-search.title"
                enabled: window.activePane && !filesWorkspace.operationLocked
                onClicked: window.openRecursiveSearch()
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
                iconId: "action-more"
                labelId: "synapse.files.action.more"
                onClicked: moreMenu.open()
                Menu {
                    id: moreMenu
                    objectName: "synapseFilesReviewMoreMenu"
                    y: moreButton.height + 6
                    MenuItem {
                        text: qsTrId("synapse.files.workspace.swap-panes")
                        enabled: filesWorkspace.split && !filesWorkspace.operationLocked
                        onTriggered: filesWorkspace.swapPanes()
                    }
                    MenuItem {
                        text: filesWorkspace.split ? qsTrId("synapse.files.workspace.unsplit")
                            : qsTrId("synapse.files.workspace.split")
                        enabled: !filesWorkspace.operationLocked
                        onTriggered: filesWorkspace.toggleSplit()
                    }
                    MenuItem {
                        text: qsTrId("synapse.files.workspace.save-layout")
                        enabled: !filesWorkspace.operationLocked
                        onTriggered: filesWorkspace.saveLayout()
                    }
                    MenuItem {
                        text: qsTrId("synapse.files.shortcuts.title")
                        enabled: !filesWorkspace.operationLocked
                        onTriggered: shortcutsDialog.open()
                    }
                    MenuItem {
                        text: qsTrId("synapse.files.quick-access.add")
                        enabled: window.activePane && !filesWorkspace.operationLocked
                        onTriggered: window.openQuickAccessDialog()
                    }
                    MenuItem {
                        text: qsTrId("synapse.files.workspace.reopen-closed-tab")
                        enabled: filesWorkspace.canReopenClosedTab
                            && filesWorkspace.canAddTab && !filesWorkspace.operationLocked
                        onTriggered: filesWorkspace.reopenClosedTab()
                    }
                    MenuSeparator {}
                    MenuItem {
                        text: qsTrId("synapse.files.action.goto")
                        enabled: window.activePane && !filesWorkspace.operationLocked
                        onTriggered: goToPopup.show()
                    }
                    MenuItem {
                        text: qsTrId("synapse.files.action.command-palette")
                        enabled: window.activePane && !filesWorkspace.operationLocked
                        onTriggered: commandPalette.show()
                    }
                    MenuItem {
                        text: qsTrId("synapse.files.recursive-search.title")
                        enabled: window.activePane && !filesWorkspace.operationLocked
                        onTriggered: window.openRecursiveSearch()
                    }
                    Menu {
                        title: qsTrId("synapse.files.action.file-actions")
                        enabled: window.activePane && !filesWorkspace.operationLocked
                        MenuItem {
                            text: qsTrId("synapse.files.action.new-folder")
                            onTriggered: window.openNameDialog("folder")
                        }
                        MenuItem {
                            text: qsTrId("synapse.files.action.new-file")
                            onTriggered: window.openNameDialog("file")
                        }
                        MenuItem {
                            text: qsTrId("synapse.files.action.rename")
                            enabled: window.activePane && window.activePane.selectedCount === 1
                            onTriggered: window.openNameDialog("rename")
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: qsTrId("synapse.files.action.copy")
                            enabled: window.activePane && window.activePane.selectedCount > 0
                            onTriggered: window.activePane.copySelected()
                        }
                        MenuItem {
                            text: qsTrId("synapse.files.action.cut")
                            enabled: window.activePane && window.activePane.selectedCount > 0
                            onTriggered: window.activePane.cutSelected()
                        }
                        MenuItem {
                            text: qsTrId("synapse.files.action.paste")
                            enabled: window.activePane && window.activePane.canPaste
                            onTriggered: window.activePane.pasteClipboard()
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: qsTrId("synapse.files.action.trash")
                            enabled: window.activePane && window.activePane.selectedCount > 0
                            onTriggered: window.activePane.requestTrash()
                        }
                        MenuItem {
                            text: qsTrId("synapse.files.action.batch-rename")
                            enabled: window.activePane && window.activePane.selectedCount > 0
                            onTriggered: window.openBatchRenameDialog()
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: qsTrId("synapse.files.action.create-archive")
                            enabled: window.activePane && window.activePane.selectedCount > 0
                            onTriggered: window.openNameDialog("archive")
                        }
                        MenuItem {
                            text: qsTrId("synapse.files.action.inspect-archive")
                            enabled: window.activePane && window.activePane.selectedCount === 1
                            onTriggered: window.activePane.requestArchiveList()
                        }
                        MenuItem {
                            text: qsTrId("synapse.files.action.extract-archive")
                            enabled: window.activePane && window.activePane.selectedCount === 1
                            onTriggered: window.openNameDialog("extract")
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: qsTrId("synapse.files.action.permanent-delete")
                            enabled: window.activePane && window.activePane.selectedCount > 0
                            onTriggered: window.activePane.requestPermanentDelete()
                        }
                    }
                    MenuSeparator {}
                    MenuItem {
                        text: qsTrId("synapse.files.action.undo")
                        enabled: window.activePane && window.activePane.canUndo
                            && !filesWorkspace.operationLocked
                        onTriggered: window.activePane.requestUndo()
                    }
                    MenuItem {
                        text: qsTrId("synapse.files.action.redo")
                        enabled: window.activePane && window.activePane.canRedo
                            && !filesWorkspace.operationLocked
                        onTriggered: window.activePane.requestRedo()
                    }
                    MenuSeparator {}
                    MenuItem {
                        text: window.activePane && window.activePane.showHidden
                            ? qsTrId("synapse.files.action.hide-hidden")
                            : qsTrId("synapse.files.action.show-hidden")
                        icon.source: window.iconSource(window.activePane && window.activePane.showHidden
                            ? "action-hidden-hide" : "action-hidden-show", 44)
                        enabled: window.activePane && !filesWorkspace.operationLocked
                        checkable: true
                        checked: window.activePane && window.activePane.showHidden
                        onTriggered: if (window.activePane) window.activePane.toggleHidden()
                    }
                }
            }
        }
    }

    Dialog {
        id: shortcutsDialog
        parent: window.contentItem
        anchors.centerIn: parent
        width: Math.min(620, parent ? parent.width - 24 : 620)
        height: Math.min(680, parent ? parent.height - 24 : 680)
        modal: true
        title: qsTrId("synapse.files.shortcuts.title")
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Text {
                Layout.fillWidth: true
                text: qsTrId("synapse.files.shortcuts.description")
                color: window.textSecondary
                wrapMode: Text.WordWrap
                font.pixelSize: 11
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 4
                model: filesWorkspace.shortcutActionIds
                ScrollBar.vertical: ScrollBar {}
                delegate: Rectangle {
                    id: shortcutRow
                    required property string modelData
                    width: ListView.view.width
                    height: 48
                    radius: 8
                    color: window.panel
                    border.color: window.border
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 10
                        Text {
                            Layout.fillWidth: true
                            text: qsTrId(filesWorkspace.shortcutLabelId(shortcutRow.modelData))
                            color: window.textPrimary
                            elide: Text.ElideRight
                            font.pixelSize: 12
                        }
                        ComboBox {
                            id: shortcutChoiceBox
                            Layout.preferredWidth: 210
                            model: ["default", "alternate", "disabled"]
                            function syncChoice() {
                                const choice = filesWorkspace.shortcutChoice(shortcutRow.modelData)
                                currentIndex = Math.max(0, model.indexOf(choice))
                            }
                            Component.onCompleted: syncChoice()
                            Connections {
                                target: filesWorkspace
                                function onShortcutsChanged() { shortcutChoiceBox.syncChoice() }
                            }
                            displayText: {
                                const choice = model[currentIndex] || "default"
                                const sequence = filesWorkspace.shortcutSequenceFor(
                                    shortcutRow.modelData, choice)
                                return qsTrId("synapse.files.shortcuts.choice." + choice)
                                    + (sequence.length > 0 ? " - " + sequence : "")
                            }
                            delegate: ItemDelegate {
                                required property string modelData
                                width: ListView.view ? ListView.view.width : 210
                                text: {
                                    const sequence = filesWorkspace.shortcutSequenceFor(
                                        shortcutRow.modelData, modelData)
                                    return qsTrId("synapse.files.shortcuts.choice." + modelData)
                                        + (sequence.length > 0 ? " - " + sequence : "")
                                }
                            }
                            onActivated: function(index) {
                                const choice = model[index]
                                if (!filesWorkspace.setShortcutChoice(shortcutRow.modelData, choice))
                                    syncChoice()
                            }
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTrId("synapse.files.shortcuts.reset")
                    onClicked: filesWorkspace.resetShortcuts()
                }
                Button {
                    text: qsTrId("synapse.files.action.close")
                    onClicked: shortcutsDialog.close()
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
            Text {
                Layout.fillWidth: true
                visible: popupQuickList.count > 0
                text: qsTrId("synapse.files.quick-access.title")
                color: window.textSecondary
                font.pixelSize: 10
            }
            ListView {
                id: popupQuickList
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(96, contentHeight)
                visible: count > 0
                clip: true
                model: filesWorkspace.quickAccess
                delegate: ItemDelegate {
                    required property int index
                    required property string name
                    required property string group
                    width: ListView.view.width
                    height: 36
                    text: name
                    onClicked: {
                        filesWorkspace.navigateQuickAccess(index)
                        placesPopup.close()
                    }
                }
            }
            Text {
                Layout.fillWidth: true
                visible: popupRecentList.count > 0
                text: qsTrId("synapse.files.recents.title")
                color: window.textSecondary
                font.pixelSize: 10
            }
            ListView {
                id: popupRecentList
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(96, contentHeight)
                visible: count > 0
                clip: true
                model: filesWorkspace.recentLocations
                delegate: ItemDelegate {
                    required property int index
                    required property string name
                    width: ListView.view.width
                    height: 36
                    text: name
                    onClicked: {
                        filesWorkspace.navigateRecent(index)
                        placesPopup.close()
                    }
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
                    required property string name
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
                            text: popupPlace.name.length > 0
                                ? popupPlace.name : qsTrId(popupPlace.labelId)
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
            spacing: window.compactLayout ? 6 : 10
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
            Item {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: window.compactLayout ? 90
                    : Math.min(180, previewPopup.width - 40)
                Layout.preferredHeight: window.compactLayout ? 90
                    : Math.min(180, previewPopup.width - 40)
                clip: true
                Image {
                    anchors.centerIn: parent
                    width: parent.width
                    height: parent.height
                    scale: window.inspectorFit ? 1.0 : window.inspectorZoom
                    source: window.activePane
                        && window.activePane.previewUrl.toString().length > 0
                        ? window.activePane.previewUrl
                        : window.iconSource(window.activePane
                            ? window.activePane.previewIconName : "", 192)
                    sourceSize: Qt.size(192, 192)
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    cache: false
                }
            }
            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                visible: window.activePane
                    && window.activePane.previewUrl.toString().length > 0
                Button {
                    text: qsTrId("synapse.files.inspector.zoom-out")
                    enabled: window.inspectorZoom > 0.5
                    onClicked: {
                        window.inspectorFit = false
                        window.inspectorZoom = Math.max(0.5, window.inspectorZoom - 0.25)
                    }
                }
                Button {
                    text: qsTrId("synapse.files.inspector.fit")
                    onClicked: {
                        window.inspectorFit = true
                        window.inspectorZoom = 1.0
                    }
                }
                Button {
                    text: qsTrId("synapse.files.inspector.zoom-in")
                    enabled: window.inspectorZoom < 4.0
                    onClicked: {
                        window.inspectorFit = false
                        window.inspectorZoom = Math.min(4.0, window.inspectorZoom + 0.25)
                    }
                }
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
            Text {
                Layout.fillWidth: true
                visible: window.activePane
                    && window.activePane.previewKind === "directory"
                text: window.activePane
                    ? qsTrId("synapse.files.inspector.composition-value")
                        .arg(window.activePane.previewFileCount)
                        .arg(window.activePane.previewDirectoryCount) : ""
                color: window.textSecondary
                horizontalAlignment: Text.AlignHCenter
            }
            Text {
                Layout.fillWidth: true
                visible: window.activePane
                    && window.activePane.previewKind === "directory"
                text: window.activePane ? window.activePane.previewTotalFileSize : ""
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
                enabled: window.activePane && window.activePane.canOpenSelected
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

    ContextActions {
        id: contextActions
        parent: window.contentItem
        panelColor: window.panelRaised
        fieldColor: window.panel
        hoverColor: window.panelHover
        accentColor: window.accent
        textColor: window.textPrimary
        secondaryTextColor: window.textSecondary
        borderColor: window.border
    }

    RecursiveSearch {
        id: recursiveSearch
        parent: window.contentItem
        panelColor: window.panelRaised
        fieldColor: window.panel
        hoverColor: window.panelHover
        accentColor: window.accent
        textColor: window.textPrimary
        secondaryTextColor: window.textSecondary
        borderColor: window.border
    }

    Dialog {
        id: quickAccessDialog
        anchors.centerIn: parent
        modal: true
        width: Math.min(440, window.width - 24)
        title: qsTrId("synapse.files.quick-access.add")
        onOpened: {
            newQuickGroup.checked = false
            quickGroupName.text = ""
            quickGroup.currentIndex = 0
        }
        contentItem: ColumnLayout {
            spacing: 12
            ComboBox {
                id: quickGroup
                Layout.fillWidth: true
                enabled: !newQuickGroup.checked
                model: filesWorkspace.quickAccessGroups
                displayText: currentText === "favorites"
                    ? qsTrId("synapse.files.quick-access.favorites") : currentText
                delegate: ItemDelegate {
                    required property string modelData
                    width: ListView.view.width
                    text: modelData === "favorites"
                        ? qsTrId("synapse.files.quick-access.favorites") : modelData
                }
            }
            CheckBox {
                id: newQuickGroup
                text: qsTrId("synapse.files.quick-access.new-group")
            }
            TextField {
                id: quickGroupName
                Layout.fillWidth: true
                visible: newQuickGroup.checked
                maximumLength: 64
                placeholderText: qsTrId("synapse.files.quick-access.group-name")
                color: window.textPrimary
                selectByMouse: true
                background: Rectangle {
                    radius: 10
                    color: window.panel
                    border.color: quickGroupName.activeFocus ? window.accent : window.border
                    border.width: quickGroupName.activeFocus ? 2 : 1
                }
            }
        }
        footer: DialogButtonBox {
            Button {
                text: qsTrId("synapse.files.action.cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            Button {
                text: qsTrId("synapse.files.action.apply")
                enabled: newQuickGroup.checked ? quickGroupName.text.length > 0
                    : quickGroup.count > 0
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            onRejected: quickAccessDialog.close()
            onAccepted: {
                if (newQuickGroup.checked)
                    filesWorkspace.addActiveToNewQuickAccessGroup(quickGroupName.text)
                else
                    filesWorkspace.addActiveToQuickAccess(quickGroup.currentIndex)
                quickAccessDialog.close()
            }
        }
        background: Rectangle {
            color: window.panelRaised
            radius: 18
            border.color: window.border
        }
    }

    Dialog {
        id: nameDialog
        property var backend: null
        property string mode: "folder"
        anchors.centerIn: parent
        modal: true
        width: Math.min(440, window.width - 24)
        title: mode === "folder" ? qsTrId("synapse.files.dialog.new-folder")
            : (mode === "file" ? qsTrId("synapse.files.dialog.new-file")
                : (mode === "archive" ? qsTrId("synapse.files.dialog.archive")
                    : (mode === "extract" ? qsTrId("synapse.files.dialog.extract")
                        : qsTrId("synapse.files.dialog.rename"))))
        onOpened: {
            nameField.text = ""
            nameField.forceActiveFocus()
        }
        onClosed: backend = null
        contentItem: ColumnLayout {
            spacing: 14
            Text {
                Layout.fillWidth: true
                text: nameDialog.mode === "rename"
                    ? qsTrId("synapse.files.dialog.rename-description")
                    : (nameDialog.mode === "archive"
                        ? qsTrId("synapse.files.dialog.archive-description")
                        : (nameDialog.mode === "extract"
                            ? qsTrId("synapse.files.dialog.extract-description")
                            : qsTrId("synapse.files.dialog.name-description")))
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
            Button {
                text: qsTrId("synapse.files.action.cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            Button {
                text: qsTrId("synapse.files.action.continue")
                enabled: nameField.text.length > 0
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            onAccepted: nameDialog.submit()
            onRejected: nameDialog.close()
        }
        function submit() {
            if (!backend || nameField.text.length === 0)
                return
            if (mode === "folder") backend.requestCreateFolder(nameField.text)
            else if (mode === "file") backend.requestCreateFile(nameField.text)
            else if (mode === "archive") backend.requestCreateArchive(nameField.text)
            else if (mode === "extract") backend.requestExtractArchive(nameField.text)
            else backend.requestRename(nameField.text)
            close()
        }
        background: Rectangle {
            color: window.panelRaised
            radius: 18
            border.color: window.border
        }
    }

    Dialog {
        id: batchRenameRuleDialog
        property var backend: null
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
        onClosed: backend = null
        contentItem: ColumnLayout {
            spacing: 13
            Text {
                Layout.fillWidth: true
                text: qsTrId("synapse.files.batch-rename.description")
                    .arg(batchRenameRuleDialog.backend
                        ? batchRenameRuleDialog.backend.selectedCount : 0)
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
            Button {
                text: qsTrId("synapse.files.action.cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            Button {
                text: qsTrId("synapse.files.action.continue")
                enabled: batchRule.currentText === "replace"
                    ? batchMatch.text.length > 0 : batchText.text.length > 0
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            onRejected: batchRenameRuleDialog.close()
            onAccepted: {
                const backend = batchRenameRuleDialog.backend
                const rule = batchRule.currentText
                if (backend) {
                    backend.requestBatchRename(rule,
                        rule === "replace" ? "" : batchText.text,
                        rule === "replace" ? batchMatch.text : "",
                        rule === "replace" ? batchReplacement.text : "")
                }
                batchRenameRuleDialog.close()
            }
        }
        background: Rectangle {
            color: window.panelRaised
            radius: 18
            border.color: window.border
        }
    }

    Dialog {
        id: batchRenamePreviewDialog
        property var backend: window.actionPane
        anchors.centerIn: parent
        modal: true
        width: Math.min(620, window.width - 24)
        height: Math.min(600, window.height - 24)
        visible: backend && backend.batchRenameVisible
        closePolicy: Popup.NoAutoClose
        title: qsTrId("synapse.files.batch-rename.preview-title")
        onVisibleChanged: if (visible) batchConfirmationField.text = ""
        contentItem: ColumnLayout {
            spacing: 12
            Text {
                Layout.fillWidth: true
                text: qsTrId("synapse.files.batch-rename.preview-description")
                    .arg(batchRenamePreviewDialog.backend
                        ? batchRenamePreviewDialog.backend.batchRenameCount : 0)
                color: window.textPrimary
                wrapMode: Text.Wrap
            }
            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(260, contentHeight)
                Layout.minimumHeight: 54
                clip: true
                spacing: 4
                model: batchRenamePreviewDialog.backend
                    ? batchRenamePreviewDialog.backend.batchRenameRows : null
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
                        text: qsTrId("synapse.files.plan.destructive").arg(
                            batchRenamePreviewDialog.backend
                                ? batchRenamePreviewDialog.backend.batchRenameConfirmation : "")
                        color: window.textPrimary
                        wrapMode: Text.Wrap
                        font.pixelSize: 13
                    }
                    TextField {
                        id: batchConfirmationField
                        Layout.fillWidth: true
                        placeholderText: batchRenamePreviewDialog.backend
                            ? batchRenamePreviewDialog.backend.batchRenameConfirmation : ""
                        color: window.textPrimary
                        background: Rectangle {
                            color: window.panel
                            radius: 9
                            border.color: window.danger
                        }
                    }
                }
            }
        }
        footer: DialogButtonBox {
            Button {
                text: qsTrId("synapse.files.action.cancel")
                enabled: batchRenamePreviewDialog.backend
                    && !batchRenamePreviewDialog.backend.mutationBusy
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            Button {
                text: qsTrId("synapse.files.action.apply")
                enabled: batchRenamePreviewDialog.backend
                    && !batchRenamePreviewDialog.backend.mutationBusy
                    && batchConfirmationField.text
                        === batchRenamePreviewDialog.backend.batchRenameConfirmation
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            onRejected: if (batchRenamePreviewDialog.backend)
                batchRenamePreviewDialog.backend.cancelPendingBatchRename()
            onAccepted: if (batchRenamePreviewDialog.backend)
                batchRenamePreviewDialog.backend.applyPendingBatchRename(
                    batchConfirmationField.text)
        }
        background: Rectangle {
            color: window.panelRaised
            radius: 18
            border.color: window.border
        }
    }

    Dialog {
        id: archiveListDialog
        property var backend: window.actionPane
        anchors.centerIn: parent
        modal: true
        width: Math.min(640, window.width - 24)
        height: Math.min(580, window.height - 24)
        visible: backend && backend.archiveVisible
        closePolicy: Popup.NoAutoClose
        title: qsTrId("synapse.files.archive.contents")
        contentItem: ColumnLayout {
            spacing: 10
            Text {
                Layout.fillWidth: true
                text: archiveListDialog.backend
                    ? qsTrId("synapse.files.archive.summary")
                        .arg(archiveListDialog.backend.archiveName)
                        .arg(archiveListDialog.backend.archiveEntryCount)
                        .arg(archiveListDialog.backend.archiveUnsafeCount)
                    : ""
                color: window.textPrimary
                wrapMode: Text.Wrap
            }
            Text {
                Layout.fillWidth: true
                text: archiveListDialog.backend
                    ? archiveListDialog.backend.archiveFormat : ""
                color: window.textSecondary
                elide: Text.ElideRight
                font.pixelSize: 11
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 3
                model: archiveListDialog.backend
                    ? archiveListDialog.backend.archiveEntries : null
                ScrollBar.vertical: ScrollBar {}
                delegate: Rectangle {
                    id: archiveRow
                    required property string member
                    required property string kind
                    required property double sizeBytes
                    required property bool safe
                    width: ListView.view.width
                    height: 42
                    radius: 8
                    color: window.panel
                    border.color: archiveRow.safe ? window.border : window.danger
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 8
                        Image {
                            Layout.preferredWidth: 23
                            Layout.preferredHeight: 23
                            source: window.iconSource(archiveRow.kind === "directory"
                                ? "file-folder" : "file-document", 46)
                            sourceSize: Qt.size(46, 46)
                        }
                        Text {
                            Layout.fillWidth: true
                            text: archiveRow.member
                            color: window.textPrimary
                            elide: Text.ElideMiddle
                            font.pixelSize: 12
                        }
                        Text {
                            text: archiveRow.sizeBytes + " B"
                            color: window.textSecondary
                            font.pixelSize: 10
                        }
                        Text {
                            visible: !archiveRow.safe
                            text: qsTrId("synapse.files.archive.unsafe")
                            color: window.danger
                            font.pixelSize: 10
                        }
                    }
                }
            }
            Text {
                Layout.fillWidth: true
                visible: archiveListDialog.backend
                    && archiveListDialog.backend.archiveEntryCount > 256
                text: qsTrId("synapse.files.archive.display-truncated")
                color: window.textSecondary
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: 11
            }
        }
        footer: DialogButtonBox {
            Button {
                text: qsTrId("synapse.files.action.close")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            onRejected: if (archiveListDialog.backend)
                archiveListDialog.backend.closeArchiveList()
        }
        background: Rectangle {
            color: window.panelRaised
            radius: 18
            border.color: window.border
        }
    }

    Dialog {
        id: planDialog
        property var backend: window.actionPane
        anchors.centerIn: parent
        modal: true
        width: Math.min(500, window.width - 24)
        visible: backend && backend.planVisible
        closePolicy: Popup.NoAutoClose
        title: backend && backend.planTitleId.length > 0
            ? qsTrId(backend.planTitleId) : ""
        onVisibleChanged: if (visible) confirmationField.text = ""
        contentItem: ColumnLayout {
            spacing: 14
            Text {
                Layout.fillWidth: true
                text: qsTrId("synapse.files.plan.summary").arg(
                    planDialog.backend ? planDialog.backend.planCount : 0)
                color: window.textPrimary
                wrapMode: Text.Wrap
                font.pixelSize: 15
            }
            Text {
                Layout.fillWidth: true
                visible: planDialog.backend
                    && planDialog.backend.planDestination.length > 0
                text: qsTrId("synapse.files.plan.destination").arg(
                    planDialog.backend ? planDialog.backend.planDestination : "")
                color: window.textSecondary
                wrapMode: Text.WrapAnywhere
                font.pixelSize: 12
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: destructiveColumn.implicitHeight + 24
                visible: planDialog.backend && planDialog.backend.planDestructive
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
                        text: qsTrId("synapse.files.plan.destructive").arg(
                            planDialog.backend ? planDialog.backend.planConfirmation : "")
                        color: window.textPrimary
                        wrapMode: Text.Wrap
                        font.pixelSize: 13
                    }
                    TextField {
                        id: confirmationField
                        Layout.fillWidth: true
                        placeholderText: planDialog.backend
                            ? planDialog.backend.planConfirmation : ""
                        color: window.textPrimary
                        background: Rectangle {
                            color: window.panel
                            radius: 9
                            border.color: window.danger
                        }
                    }
                }
            }
        }
        footer: DialogButtonBox {
            Button {
                text: qsTrId("synapse.files.action.cancel")
                enabled: planDialog.backend && !planDialog.backend.mutationBusy
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            Button {
                text: qsTrId("synapse.files.action.apply")
                enabled: planDialog.backend && !planDialog.backend.mutationBusy
                    && (!planDialog.backend.planDestructive
                        || confirmationField.text === planDialog.backend.planConfirmation)
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            onRejected: if (planDialog.backend) planDialog.backend.cancelPendingPlan()
            onAccepted: if (planDialog.backend)
                planDialog.backend.applyPendingPlan(confirmationField.text)
        }
        background: Rectangle {
            color: window.panelRaised
            radius: 18
            border.color: window.border
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            id: tabStrip
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            color: window.panel
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: window.border
            }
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
                    spacing: 2
                    clip: true
                    model: filesWorkspace.tabs
                    currentIndex: filesWorkspace.activeTab
                    boundsBehavior: Flickable.StopAtBounds
                    delegate: Item {
                        id: tabSlot
                        required property int index
                        required property string title
                        required property int paneCount
                        required property bool active
                        width: window.compactLayout
                            ? Math.max(96, Math.min(154, titleText.implicitWidth + 40))
                            : Math.max(116, Math.min(214, titleText.implicitWidth + 52))
                        height: tabView.height
                        ToolButton {
                            id: tabButton
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 42
                            leftPadding: 10
                            rightPadding: 10
                            topPadding: 5
                            bottomPadding: 5
                            activeFocusOnTab: true
                            onClicked: filesWorkspace.activateTab(tabSlot.index)
                            contentItem: RowLayout {
                                spacing: 7
                                Image {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22
                                    source: window.iconSource(tabSlot.paneCount === 2
                                        ? "action-split-pane" : "file-folder", 38)
                                    sourceSize: Qt.size(38, 38)
                                    fillMode: Image.PreserveAspectFit
                                    opacity: tabSlot.active ? 1 : 0.72
                                }
                                Text {
                                    id: titleText
                                    Layout.fillWidth: true
                                    text: tabSlot.title
                                    color: tabSlot.active
                                        ? window.textPrimary : window.textSecondary
                                    elide: Text.ElideMiddle
                                    font.pixelSize: 12
                                    font.weight: tabSlot.active
                                        ? Font.DemiBold : Font.Normal
                                }
                            }
                            background: Item {
                                Rectangle {
                                    id: tabSurface
                                    anchors.fill: parent
                                    radius: 9
                                    color: tabSlot.active ? window.panelRaised
                                        : (tabButton.hovered ? window.panelHover : "transparent")
                                    border.color: tabSlot.active ? window.border : "transparent"
                                    border.width: tabSlot.active ? 1 : 0
                                }
                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: 9
                                    visible: tabSlot.active || tabButton.hovered
                                    color: tabSurface.color
                                }
                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: tabSlot.active ? 3 : 1
                                    visible: tabSlot.active || tabButton.hovered
                                    color: tabSlot.active ? window.accent : window.border
                                }
                            }
                            ToolTip.visible: hovered
                            ToolTip.text: tabSlot.title
                        }
                        Rectangle {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            width: 1
                            height: 22
                            visible: !tabSlot.active
                                && tabSlot.index + 1 < filesWorkspace.tabCount
                            color: window.border
                        }
                    }
                }
                ToolbarButton {
                    visible: !window.compactLayout
                    iconId: "action-previous-tab"
                    labelId: "synapse.files.workspace.move-tab-left"
                    enabled: !filesWorkspace.operationLocked && filesWorkspace.activeTab > 0
                    onClicked: filesWorkspace.moveTab(filesWorkspace.activeTab,
                                                       filesWorkspace.activeTab - 1)
                }
                ToolbarButton {
                    visible: !window.compactLayout
                    iconId: "action-next-tab"
                    labelId: "synapse.files.workspace.move-tab-right"
                    enabled: !filesWorkspace.operationLocked
                        && filesWorkspace.activeTab + 1 < filesWorkspace.tabCount
                    onClicked: filesWorkspace.moveTab(filesWorkspace.activeTab,
                                                       filesWorkspace.activeTab + 1)
                }
                ToolbarButton {
                    iconId: "action-new-tab"
                    labelId: "synapse.files.workspace.new-tab"
                    enabled: filesWorkspace.canAddTab && !filesWorkspace.operationLocked
                    onClicked: filesWorkspace.addTab()
                }
                ToolbarButton {
                    iconId: "action-close"
                    labelId: "synapse.files.workspace.close-tab"
                    enabled: filesWorkspace.canCloseTab && !filesWorkspace.operationLocked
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
                            enabled: !filesWorkspace.operationLocked && filesWorkspace.activeTab > 0
                            onTriggered: filesWorkspace.moveTab(filesWorkspace.activeTab,
                                                                 filesWorkspace.activeTab - 1)
                        }
                        MenuItem {
                            text: qsTrId("synapse.files.workspace.move-tab-right")
                            enabled: !filesWorkspace.operationLocked
                                && filesWorkspace.activeTab + 1 < filesWorkspace.tabCount
                            onTriggered: filesWorkspace.moveTab(filesWorkspace.activeTab,
                                                                 filesWorkspace.activeTab + 1)
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 50
            color: window.panel
            border.color: window.border
            border.width: 1
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: window.compactLayout ? 7 : 13
                anchors.rightMargin: window.compactLayout ? 7 : 13
                spacing: 5
                ToolbarButton {
                    iconId: "action-new-folder"
                    labelId: "synapse.files.action.new-folder"
                    enabled: window.activePane && !filesWorkspace.operationLocked
                    onClicked: window.openNameDialog("folder")
                }
                ToolbarButton {
                    visible: !window.compactLayout
                    iconId: "action-new-file"
                    labelId: "synapse.files.action.new-file"
                    enabled: window.activePane && !filesWorkspace.operationLocked
                    onClicked: window.openNameDialog("file")
                }
                ToolbarButton {
                    iconId: "action-rename"
                    labelId: "synapse.files.action.rename"
                    enabled: window.activePane && !filesWorkspace.operationLocked
                        && window.activePane.selectedCount === 1
                    onClicked: window.openNameDialog("rename")
                }
                ToolbarButton {
                    visible: !window.compactLayout
                    iconId: "action-copy"
                    labelId: "synapse.files.action.copy"
                    enabled: window.activePane && !filesWorkspace.operationLocked
                        && window.activePane.selectedCount > 0
                    onClicked: window.activePane.copySelected()
                }
                ToolbarButton {
                    visible: !window.compactLayout
                    iconId: "action-cut"
                    labelId: "synapse.files.action.cut"
                    enabled: window.activePane && !filesWorkspace.operationLocked
                        && window.activePane.selectedCount > 0
                    onClicked: window.activePane.cutSelected()
                }
                ToolbarButton {
                    visible: !window.compactLayout
                    iconId: "action-paste"
                    labelId: "synapse.files.action.paste"
                    enabled: window.activePane && !filesWorkspace.operationLocked
                        && window.activePane.canPaste
                    onClicked: window.activePane.pasteClipboard()
                }
                ToolbarButton {
                    iconId: "action-trash"
                    labelId: "synapse.files.action.trash"
                    enabled: window.activePane && !filesWorkspace.operationLocked
                        && window.activePane.selectedCount > 0
                    onClicked: window.activePane.requestTrash()
                }
                ToolbarButton {
                    visible: !window.compactLayout
                    iconId: "action-batch-rename"
                    labelId: "synapse.files.action.batch-rename"
                    enabled: window.activePane && !filesWorkspace.operationLocked
                        && window.activePane.selectedCount > 0
                    onClicked: window.openBatchRenameDialog()
                }
                Item { Layout.fillWidth: true }
                Text {
                    visible: window.activePane && window.activePane.selectedCount > 0
                    text: qsTrId("synapse.files.status.selected")
                        .arg(window.activePane ? window.activePane.selectedCount : 0)
                    color: window.textSecondary
                    font.pixelSize: 11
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
                        visible: quickAccessList.count > 0
                        text: qsTrId("synapse.files.quick-access.title")
                        color: window.textSecondary
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        font.letterSpacing: 1.1
                        leftPadding: 7
                    }
                    ListView {
                        id: quickAccessList
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.min(150, contentHeight)
                        visible: count > 0
                        clip: true
                        spacing: 2
                        model: filesWorkspace.quickAccess
                        delegate: ItemDelegate {
                            id: quickItem
                            required property int index
                            required property string name
                            required property string group
                            required property string iconName
                            width: ListView.view.width
                            height: 42
                            onClicked: filesWorkspace.navigateQuickAccess(index)
                            contentItem: RowLayout {
                                spacing: 7
                                Image {
                                    Layout.preferredWidth: 20
                                    Layout.preferredHeight: 20
                                    source: window.iconSource(quickItem.iconName, 40)
                                    sourceSize: Qt.size(40, 40)
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 0
                                    Text {
                                        Layout.fillWidth: true
                                        text: quickItem.name
                                        color: window.textPrimary
                                        elide: Text.ElideRight
                                        font.pixelSize: 12
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: quickItem.group === "favorites"
                                            ? qsTrId("synapse.files.quick-access.favorites")
                                            : quickItem.group
                                        color: window.textSecondary
                                        elide: Text.ElideRight
                                        font.pixelSize: 9
                                    }
                                }
                                ToolbarButton {
                                    iconId: "action-close"
                                    labelId: "synapse.files.action.remove"
                                    onClicked: filesWorkspace.removeQuickAccess(quickItem.index)
                                }
                            }
                            background: Rectangle {
                                radius: 8
                                color: quickItem.hovered ? window.panelHover : "transparent"
                            }
                        }
                    }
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
                            required property string name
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
                                    text: placeDelegate.name.length > 0
                                        ? placeDelegate.name : qsTrId(placeDelegate.labelId)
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
                                Layout.preferredHeight: 190
                                Flickable {
                                    id: inspectorFlick
                                    anchors.fill: parent
                                    clip: true
                                    visible: activePane
                                        && activePane.previewUrl.toString().length > 0
                                    contentWidth: width * (window.inspectorFit
                                        ? 1.0 : window.inspectorZoom)
                                    contentHeight: height * (window.inspectorFit
                                        ? 1.0 : window.inspectorZoom)
                                    boundsBehavior: Flickable.StopAtBounds
                                    Image {
                                        width: inspectorFlick.contentWidth
                                        height: inspectorFlick.contentHeight
                                        source: activePane ? activePane.previewUrl : ""
                                        fillMode: Image.PreserveAspectFit
                                        asynchronous: true
                                        cache: false
                                    }
                                }
                                Image {
                                    anchors.centerIn: parent
                                    width: 84
                                    height: 84
                                    visible: activePane
                                        && activePane.previewUrl.toString().length === 0
                                    source: window.iconSource(activePane
                                        ? activePane.previewIconName : "", 136)
                                    sourceSize: Qt.size(136, 136)
                                    fillMode: Image.PreserveAspectFit
                                }
                            }
                            RowLayout {
                                Layout.alignment: Qt.AlignHCenter
                                visible: activePane
                                    && activePane.previewUrl.toString().length > 0
                                Button {
                                    text: qsTrId("synapse.files.inspector.zoom-out")
                                    enabled: window.inspectorZoom > 0.5
                                    onClicked: {
                                        window.inspectorFit = false
                                        window.inspectorZoom = Math.max(0.5,
                                            window.inspectorZoom - 0.25)
                                    }
                                }
                                Button {
                                    text: qsTrId("synapse.files.inspector.fit")
                                    onClicked: {
                                        window.inspectorFit = true
                                        window.inspectorZoom = 1.0
                                    }
                                }
                                Button {
                                    text: qsTrId("synapse.files.inspector.zoom-in")
                                    enabled: window.inspectorZoom < 4.0
                                    onClicked: {
                                        window.inspectorFit = false
                                        window.inspectorZoom = Math.min(4.0,
                                            window.inspectorZoom + 0.25)
                                    }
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
                            RowLayout {
                                Layout.fillWidth: true
                                visible: activePane && activePane.previewKind === "directory"
                                Text { text: qsTrId("synapse.files.inspector.children"); color: window.textSecondary; font.pixelSize: 11 }
                                Item { Layout.fillWidth: true }
                                Text { text: activePane ? activePane.previewChildCount : 0; color: window.textPrimary; font.pixelSize: 11 }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                visible: activePane && activePane.previewKind === "directory"
                                Text { text: qsTrId("synapse.files.inspector.composition"); color: window.textSecondary; font.pixelSize: 11 }
                                Item { Layout.fillWidth: true }
                                Text {
                                    text: activePane ? qsTrId("synapse.files.inspector.composition-value")
                                        .arg(activePane.previewFileCount)
                                        .arg(activePane.previewDirectoryCount) : ""
                                    color: window.textPrimary
                                    font.pixelSize: 11
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                visible: activePane && activePane.previewKind === "directory"
                                Text { text: qsTrId("synapse.files.inspector.total-size"); color: window.textSecondary; font.pixelSize: 11 }
                                Item { Layout.fillWidth: true }
                                Text { text: activePane ? activePane.previewTotalFileSize : ""; color: window.textPrimary; font.pixelSize: 11 }
                            }
                            Text {
                                Layout.fillWidth: true
                                visible: activePane && activePane.previewSummaryTruncated
                                text: qsTrId("synapse.files.inspector.summary-truncated")
                                color: window.textSecondary
                                wrapMode: Text.Wrap
                                font.pixelSize: 10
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
                                enabled: activePane && activePane.canOpenSelected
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
