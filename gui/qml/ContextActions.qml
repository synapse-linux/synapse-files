// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: popup
    objectName: "synapseFilesContextActions"
    property var backend: null
    property color panelColor: filesTheme.surface
    property color fieldColor: filesTheme.surface
    property color hoverColor: filesTheme.surfaceHover
    property color accentColor: filesTheme.accent
    property color textColor: filesTheme.text
    property color secondaryTextColor: filesTheme.muted
    property color borderColor: filesTheme.border

    width: Math.min(480, parent ? Math.max(280, parent.width - 24) : 480)
    height: Math.min(460, parent ? Math.max(280, parent.height - 24) : 460)
    x: parent ? Math.max(12, Math.round((parent.width - width) / 2)) : 0
    y: parent ? Math.max(12, Math.round((parent.height - height) / 2)) : 0
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    padding: 12

    function showFor(targetBackend) {
        backend = targetBackend
        queryField.text = ""
        if (backend) {
            backend.setCommandFilter("")
            backend.retranslateCommands()
        }
        open()
        queryField.forceActiveFocus()
    }

    function activate(index) {
        if (!backend)
            return
        backend.invokeCommand(index)
        close()
    }

    onClosed: {
        if (backend)
            backend.setCommandFilter("")
        backend = null
    }

    background: Rectangle {
        radius: 15
        color: popup.panelColor
        border.color: popup.borderColor
    }

    contentItem: ColumnLayout {
        spacing: 9
        Text {
            Layout.fillWidth: true
            text: qsTrId("synapse.files.context.title")
            color: popup.textColor
            font.pixelSize: 16
            font.weight: Font.DemiBold
        }
        TextField {
            id: queryField
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            maximumLength: 128
            placeholderText: qsTrId("synapse.files.context.placeholder")
            color: popup.textColor
            placeholderTextColor: popup.secondaryTextColor
            selectByMouse: true
            leftPadding: 12
            rightPadding: 12
            onTextEdited: if (popup.backend) popup.backend.setCommandFilter(text)
            background: Rectangle {
                radius: 10
                color: popup.fieldColor
                border.color: queryField.activeFocus ? popup.accentColor : popup.borderColor
                border.width: queryField.activeFocus ? 2 : 1
            }
        }
        ListView {
            id: actionList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 3
            model: popup.backend ? popup.backend.commands : null
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                id: actionRow
                required property int index
                required property string labelId
                required property string shortcut
                required property bool actionEnabled
                required property bool pinned
                width: ListView.view.width
                height: 47
                radius: 9
                color: rowMouse.containsMouse ? popup.hoverColor : "transparent"
                border.color: actionRow.pinned ? popup.accentColor : "transparent"
                border.width: actionRow.pinned ? 1 : 0
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 7
                    spacing: 8
                    Image {
                        Layout.preferredWidth: 23
                        Layout.preferredHeight: 23
                        source: "image://synapseicons/action-command-palette/40"
                        sourceSize: Qt.size(40, 40)
                        opacity: actionRow.actionEnabled ? 1 : 0.36
                    }
                    Text {
                        Layout.fillWidth: true
                        text: qsTrId(actionRow.labelId)
                        color: actionRow.actionEnabled
                            ? popup.textColor : popup.secondaryTextColor
                        elide: Text.ElideRight
                        font.pixelSize: 12
                    }
                    Text {
                        visible: actionRow.shortcut.length > 0
                        text: actionRow.shortcut
                        color: popup.secondaryTextColor
                        font.family: "monospace"
                        font.pixelSize: 10
                    }
                    Button {
                        text: actionRow.pinned ? qsTrId("synapse.files.context.unpin")
                            : qsTrId("synapse.files.context.pin")
                        onClicked: if (popup.backend)
                            popup.backend.toggleCommandPinned(actionRow.index)
                    }
                }
                MouseArea {
                    id: rowMouse
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.right: parent.right
                    anchors.rightMargin: 92
                    hoverEnabled: true
                    enabled: actionRow.actionEnabled
                    onClicked: popup.activate(actionRow.index)
                }
            }
        }
        Text {
            Layout.fillWidth: true
            visible: actionList.count === 0
            text: qsTrId("synapse.files.context.empty")
            color: popup.secondaryTextColor
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: 12
        }
    }
}
