// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: popup
    objectName: "synapseFilesGoTo"
    property var backend: null
    property color panelColor: filesTheme.surface
    property color fieldColor: filesTheme.surface
    property color hoverColor: filesTheme.surfaceHover
    property color accentColor: filesTheme.accent
    property color textColor: filesTheme.text
    property color secondaryTextColor: filesTheme.muted
    property color borderColor: filesTheme.border

    width: Math.min(720, parent ? Math.max(280, parent.width - 24) : 720)
    height: Math.min(430, parent ? Math.max(300, parent.height - 24) : 430)
    x: parent ? Math.max(12, Math.round((parent.width - width) / 2)) : 0
    y: parent ? Math.max(12, Math.round((parent.height - height) / 3)) : 0
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    padding: 14

    function show() {
        pathField.text = ""
        if (backend) {
            backend.clearLocationCompletions()
            backend.requestLocationCompletions("")
        }
        open()
        pathField.forceActiveFocus()
    }

    function activateCompletion(index) {
        if (!backend)
            return
        backend.activateLocationCompletion(index)
        close()
    }

    onClosed: {
        completionTimer.stop()
        if (backend)
            backend.clearLocationCompletions()
    }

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
            text: qsTrId("synapse.files.goto.title")
            color: popup.textColor
            font.pixelSize: 18
            font.weight: Font.DemiBold
        }
        Text {
            Layout.fillWidth: true
            text: qsTrId("synapse.files.goto.description")
            color: popup.secondaryTextColor
            wrapMode: Text.Wrap
            font.pixelSize: 12
        }
        TextField {
            id: pathField
            Layout.fillWidth: true
            Layout.preferredHeight: 43
            maximumLength: 4095
            placeholderText: qsTrId("synapse.files.goto.placeholder")
            color: popup.textColor
            placeholderTextColor: popup.secondaryTextColor
            selectByMouse: true
            leftPadding: 13
            rightPadding: 13
            onTextEdited: completionTimer.restart()
            Keys.onDownPressed: {
                if (locationList.count > 0)
                    locationList.currentIndex = Math.min(locationList.currentIndex + 1,
                                                         locationList.count - 1)
            }
            Keys.onUpPressed: {
                if (locationList.count > 0)
                    locationList.currentIndex = Math.max(0, locationList.currentIndex - 1)
            }
            Keys.onReturnPressed: popup.acceptCurrent()
            Keys.onEnterPressed: popup.acceptCurrent()
            background: Rectangle {
                radius: 11
                color: popup.fieldColor
                border.color: pathField.activeFocus ? popup.accentColor : popup.borderColor
                border.width: pathField.activeFocus ? 2 : 1
            }
        }
        ListView {
            id: locationList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 4
            currentIndex: count > 0 ? 0 : -1
            model: popup.backend ? popup.backend.locationCompletions : null
            ScrollBar.vertical: ScrollBar {}
            onCountChanged: currentIndex = count > 0 ? 0 : -1
            delegate: ItemDelegate {
                id: locationDelegate
                required property int index
                required property string name
                required property string path
                required property string labelId
                width: ListView.view.width
                height: 53
                hoverEnabled: true
                onClicked: popup.activateCompletion(index)
                contentItem: RowLayout {
                    spacing: 11
                    Image {
                        Layout.preferredWidth: 26
                        Layout.preferredHeight: 26
                        source: "image://synapseicons/action-go-to/44"
                        sourceSize: Qt.size(44, 44)
                        fillMode: Image.PreserveAspectFit
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: locationDelegate.labelId.length > 0
                                ? qsTrId(locationDelegate.labelId) : locationDelegate.name
                            color: popup.textColor
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: locationDelegate.path
                            color: popup.secondaryTextColor
                            font.pixelSize: 11
                            elide: Text.ElideMiddle
                        }
                    }
                }
                background: Rectangle {
                    radius: 10
                    color: locationDelegate.highlighted || locationList.currentIndex === index
                        ? popup.hoverColor : "transparent"
                    border.width: locationList.currentIndex === index ? 1 : 0
                    border.color: popup.accentColor
                }
            }
        }
        Text {
            Layout.fillWidth: true
            visible: locationList.count === 0 && popup.backend && !popup.backend.busy
            text: qsTrId("synapse.files.goto.empty")
            color: popup.secondaryTextColor
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: 12
        }
    }

    Timer {
        id: completionTimer
        interval: 140
        repeat: false
        onTriggered: if (popup.backend) popup.backend.requestLocationCompletions(pathField.text)
    }

    function acceptCurrent() {
        if (!backend)
            return
        if (locationList.currentIndex >= 0 && locationList.currentIndex < locationList.count)
            backend.activateLocationCompletion(locationList.currentIndex)
        else if (pathField.text.length > 0)
            backend.goToPath(pathField.text)
        close()
    }
}
