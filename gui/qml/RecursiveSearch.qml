// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: popup
    objectName: "synapseFilesRecursiveSearch"
    property var backend: null
    property color panelColor: filesTheme.surface
    property color fieldColor: filesTheme.surface
    property color hoverColor: filesTheme.surfaceHover
    property color accentColor: filesTheme.accent
    property color textColor: filesTheme.text
    property color secondaryTextColor: filesTheme.muted
    property color borderColor: filesTheme.border

    width: Math.min(760, parent ? Math.max(320, parent.width - 24) : 760)
    height: Math.min(600, parent ? Math.max(320, parent.height - 24) : 600)
    x: parent ? Math.max(12, Math.round((parent.width - width) / 2)) : 0
    y: parent ? Math.max(12, Math.round((parent.height - height) / 2)) : 0
    modal: true
    focus: true
    padding: 14
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    function showFor(targetBackend) {
        backend = targetBackend
        queryField.text = ""
        extensionField.text = ""
        typeField.currentIndex = 0
        if (backend)
            backend.cancelRecursiveSearch()
        open()
        queryField.forceActiveFocus()
    }

    function submit() {
        if (!backend || queryField.text.length === 0)
            return
        backend.requestRecursiveSearch(queryField.text, typeField.currentValue,
                                       extensionField.text)
    }

    onClosed: {
        if (backend)
            backend.cancelRecursiveSearch()
        backend = null
    }

    background: Rectangle {
        radius: 17
        color: popup.panelColor
        border.color: popup.borderColor
    }

    contentItem: ColumnLayout {
        spacing: 10
        Text {
            Layout.fillWidth: true
            text: qsTrId("synapse.files.recursive-search.title")
            color: popup.textColor
            font.pixelSize: 18
            font.weight: Font.DemiBold
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 7
            TextField {
                id: queryField
                Layout.fillWidth: true
                Layout.preferredHeight: 42
                maximumLength: 128
                placeholderText: qsTrId("synapse.files.recursive-search.placeholder")
                color: popup.textColor
                placeholderTextColor: popup.secondaryTextColor
                selectByMouse: true
                onAccepted: popup.submit()
                background: Rectangle {
                    radius: 10
                    color: popup.fieldColor
                    border.color: queryField.activeFocus ? popup.accentColor : popup.borderColor
                    border.width: queryField.activeFocus ? 2 : 1
                }
            }
            ComboBox {
                id: typeField
                Layout.preferredWidth: 135
                textRole: "label"
                valueRole: "value"
                model: [
                    {label: qsTrId("synapse.files.recursive-search.type.any"), value: "any"},
                    {label: qsTrId("synapse.files.recursive-search.type.file"), value: "file"},
                    {label: qsTrId("synapse.files.recursive-search.type.directory"), value: "directory"}
                ]
            }
            TextField {
                id: extensionField
                Layout.preferredWidth: 105
                Layout.preferredHeight: 42
                maximumLength: 32
                placeholderText: qsTrId("synapse.files.recursive-search.extension")
                color: popup.textColor
                placeholderTextColor: popup.secondaryTextColor
                selectByMouse: true
                onAccepted: popup.submit()
                background: Rectangle {
                    radius: 10
                    color: popup.fieldColor
                    border.color: extensionField.activeFocus ? popup.accentColor : popup.borderColor
                    border.width: extensionField.activeFocus ? 2 : 1
                }
            }
            Button {
                text: popup.backend && popup.backend.recursiveSearchBusy
                    ? qsTrId("synapse.files.action.cancel")
                    : qsTrId("synapse.files.action.search")
                onClicked: {
                    if (popup.backend && popup.backend.recursiveSearchBusy)
                        popup.backend.cancelRecursiveSearch()
                    else
                        popup.submit()
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            BusyIndicator {
                Layout.preferredWidth: 20
                Layout.preferredHeight: 20
                running: popup.backend && popup.backend.recursiveSearchBusy
                visible: running
            }
            Text {
                Layout.fillWidth: true
                text: popup.backend && popup.backend.recursiveSearchProvider.length > 0
                    ? qsTrId("synapse.files.recursive-search.provider."
                        + popup.backend.recursiveSearchProvider) : ""
                color: popup.secondaryTextColor
                font.pixelSize: 11
            }
            Text {
                visible: popup.backend && popup.backend.recursiveSearchTruncated
                text: qsTrId("synapse.files.recursive-search.truncated")
                color: popup.secondaryTextColor
                font.pixelSize: 11
            }
        }
        ListView {
            id: resultList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 3
            model: popup.backend ? popup.backend.recursiveResults : null
            ScrollBar.vertical: ScrollBar {}
            delegate: ItemDelegate {
                id: resultRow
                required property int index
                required property string name
                required property string location
                required property string kind
                required property string iconName
                required property string size
                required property double modifiedEpoch
                required property int score
                required property bool navigable
                width: ListView.view.width
                height: 54
                onClicked: if (popup.backend) {
                    popup.backend.activateRecursiveResult(index)
                    popup.close()
                }
                contentItem: RowLayout {
                    spacing: 9
                    Image {
                        Layout.preferredWidth: 28
                        Layout.preferredHeight: 28
                        source: "image://synapseicons/" + resultRow.iconName + "/52"
                        sourceSize: Qt.size(52, 52)
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text {
                            Layout.fillWidth: true
                            text: resultRow.name
                            color: popup.textColor
                            elide: Text.ElideMiddle
                            font.pixelSize: 13
                        }
                        Text {
                            Layout.fillWidth: true
                            text: resultRow.location
                            color: popup.secondaryTextColor
                            elide: Text.ElideMiddle
                            font.pixelSize: 10
                        }
                    }
                    Text {
                        text: resultRow.navigable
                            ? qsTrId("synapse.files.kind.folder") : resultRow.size
                        color: popup.secondaryTextColor
                        font.pixelSize: 11
                    }
                }
                background: Rectangle {
                    radius: 9
                    color: resultRow.hovered ? popup.hoverColor : "transparent"
                }
            }
        }
        Text {
            Layout.fillWidth: true
            visible: resultList.count === 0
                && !(popup.backend && popup.backend.recursiveSearchBusy)
            text: popup.backend && popup.backend.recursiveSearchQuery.length > 0
                ? qsTrId("synapse.files.recursive-search.empty")
                : qsTrId("synapse.files.recursive-search.ready")
            color: popup.secondaryTextColor
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: 12
        }
    }
}
