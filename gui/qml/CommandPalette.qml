// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: popup
    objectName: "synapseFilesCommandPalette"
    property var backend: null
    property color panelColor: filesTheme.surface
    property color fieldColor: filesTheme.surface
    property color hoverColor: filesTheme.surfaceHover
    property color accentColor: filesTheme.accent
    property color textColor: filesTheme.text
    property color secondaryTextColor: filesTheme.muted
    property color borderColor: filesTheme.border

    width: Math.min(640, parent ? Math.max(280, parent.width - 24) : 640)
    height: Math.min(500, parent ? Math.max(300, parent.height - 24) : 500)
    x: parent ? Math.max(12, Math.round((parent.width - width) / 2)) : 0
    y: parent ? Math.max(12, Math.round((parent.height - height) / 3)) : 0
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    padding: 14

    function show() {
        queryField.text = ""
        if (backend) {
            backend.setCommandFilter("")
            backend.retranslateCommands()
        }
        open()
        queryField.forceActiveFocus()
    }

    function activateCommand(index) {
        if (!backend)
            return
        backend.invokeCommand(index)
        close()
    }

    onClosed: if (backend) backend.setCommandFilter("")

    background: Rectangle {
        radius: 17
        color: popup.panelColor
        border.color: popup.borderColor
        border.width: 1
    }

    contentItem: ColumnLayout {
        spacing: 10
        Text {
            Layout.fillWidth: true
            text: qsTrId("synapse.files.palette.title")
            color: popup.textColor
            font.pixelSize: 18
            font.weight: Font.DemiBold
        }
        Text {
            Layout.fillWidth: true
            text: qsTrId("synapse.files.palette.description")
            color: popup.secondaryTextColor
            wrapMode: Text.Wrap
            font.pixelSize: 12
        }
        TextField {
            id: queryField
            Layout.fillWidth: true
            Layout.preferredHeight: 43
            maximumLength: 128
            placeholderText: qsTrId("synapse.files.palette.placeholder")
            color: popup.textColor
            placeholderTextColor: popup.secondaryTextColor
            selectByMouse: true
            leftPadding: 13
            rightPadding: 13
            onTextEdited: if (popup.backend) popup.backend.setCommandFilter(text)
            Keys.onDownPressed: {
                if (commandList.count > 0)
                    commandList.currentIndex = Math.min(commandList.currentIndex + 1,
                                                        commandList.count - 1)
            }
            Keys.onUpPressed: {
                if (commandList.count > 0)
                    commandList.currentIndex = Math.max(0, commandList.currentIndex - 1)
            }
            Keys.onReturnPressed: popup.acceptCurrent()
            Keys.onEnterPressed: popup.acceptCurrent()
            background: Rectangle {
                radius: 11
                color: popup.fieldColor
                border.color: queryField.activeFocus ? popup.accentColor : popup.borderColor
                border.width: queryField.activeFocus ? 2 : 1
            }
        }
        ListView {
            id: commandList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 4
            currentIndex: count > 0 ? 0 : -1
            model: popup.backend ? popup.backend.commands : null
            ScrollBar.vertical: ScrollBar {}
            onCountChanged: currentIndex = count > 0 ? 0 : -1
            delegate: ItemDelegate {
                id: commandDelegate
                required property int index
                required property string labelId
                required property string shortcut
                required property bool actionEnabled
                width: ListView.view.width
                height: 49
                enabled: actionEnabled
                hoverEnabled: true
                onClicked: popup.activateCommand(index)
                contentItem: RowLayout {
                    spacing: 10
                    Image {
                        Layout.preferredWidth: 25
                        Layout.preferredHeight: 25
                        source: "image://synapseicons/action-command-palette/42"
                        sourceSize: Qt.size(42, 42)
                        fillMode: Image.PreserveAspectFit
                        opacity: commandDelegate.actionEnabled ? 1 : 0.36
                    }
                    Text {
                        Layout.fillWidth: true
                        text: qsTrId(commandDelegate.labelId)
                        color: commandDelegate.actionEnabled ? popup.textColor : popup.secondaryTextColor
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                    Text {
                        visible: commandDelegate.shortcut.length > 0
                        text: commandDelegate.shortcut
                        color: popup.secondaryTextColor
                        font.family: "monospace"
                        font.pixelSize: 11
                    }
                }
                background: Rectangle {
                    radius: 10
                    color: commandDelegate.actionEnabled
                        && (commandDelegate.highlighted || commandList.currentIndex === index)
                        ? popup.hoverColor : "transparent"
                    border.width: commandDelegate.actionEnabled
                        && commandList.currentIndex === index ? 1 : 0
                    border.color: popup.accentColor
                }
            }
        }
        Text {
            Layout.fillWidth: true
            visible: commandList.count === 0
            text: qsTrId("synapse.files.palette.empty")
            color: popup.secondaryTextColor
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: 12
        }
    }

    Connections {
        target: localization
        function onCurrentLocaleChanged() {
            if (popup.backend)
                popup.backend.retranslateCommands()
        }
    }

    function acceptCurrent() {
        if (!backend || commandList.currentIndex < 0 || commandList.currentIndex >= commandList.count
                || !commandList.currentItem || !commandList.currentItem.actionEnabled)
            return
        const index = commandList.currentIndex
        backend.invokeCommand(index)
        close()
    }
}
