pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: sidebar

    required property var deviceModel

    implicitHeight: heading.height + list.contentHeight + list.anchors.bottomMargin
    color: Theme.panelColor
    radius: Theme.panelRadius
    border.color: Theme.panelBorder

    RowLayout {
        id: heading
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 20
        height: 54

        Text {
            Layout.fillWidth: true
            text: "DEVICES"
            font.pixelSize: 13
            font.weight: Font.DemiBold
            font.letterSpacing: 0.9
            color: Theme.primaryText
        }

        Text {
            text: list.count
            font.pixelSize: 14
            font.weight: Font.DemiBold
            color: Theme.secondaryText
        }
    }

    ListView {
        id: list
        objectName: "deviceList"
        anchors.fill: parent
        anchors.topMargin: heading.height
        anchors.margins: 12
        clip: true
        spacing: 6
        boundsBehavior: Flickable.StopAtBounds
        model: sidebar.deviceModel
        currentIndex: sidebar.deviceModel.currentIndex
        keyNavigationEnabled: false
        ScrollBar.vertical: ScrollBar {}

        delegate: Button {
            id: selector

            required property int index
            required property string deviceName
            required property string deviceType
            required property string transportType
            required property string statusText
            required property bool online
            required property bool alarmActive
            readonly property bool selected: index === sidebar.deviceModel.currentIndex
            readonly property string connection: statusText === "Disconnected" ? "Offline" : statusText
            readonly property string summary: alarmActive ? (online ? "Alarm" : "Alarm · " + connection)
                                                         : connection
            readonly property color statusColor: alarmActive ? Theme.danger
                                                 : online ? Theme.cyan : Theme.secondaryText

            objectName: "deviceSelector" + index
            width: list.width
            height: 76
            padding: 14
            hoverEnabled: true
            Accessible.name: deviceName + ", " + summary
            Accessible.checked: selected
            ToolTip {
                visible: selector.hovered
                delay: 700
                contentItem: Text {
                    text: selector.deviceType + " · " + selector.transportType
                    textFormat: Text.PlainText
                    color: palette.toolTipText
                }
            }
            onClicked: sidebar.deviceModel.currentIndex = index
            Keys.onUpPressed: sidebar.deviceModel.currentIndex--
            Keys.onDownPressed: sidebar.deviceModel.currentIndex++

            background: Rectangle {
                radius: Theme.controlRadius
                color: selector.selected ? Theme.logoBackground
                       : selector.hovered ? Theme.panelBorder : "transparent"
                border.color: selector.visualFocus ? Theme.primaryText
                              : selector.selected ? Theme.cyan : "transparent"
            }

            contentItem: ColumnLayout {
                spacing: 5

                Text {
                    Layout.fillWidth: true
                    text: selector.deviceName
                    textFormat: Text.PlainText
                    color: Theme.primaryText
                    font.pixelSize: 16
                    font.weight: selector.selected ? Font.DemiBold : Font.Medium
                    elide: Text.ElideRight
                }

                RowLayout {
                    spacing: 7

                    Rectangle {
                        implicitWidth: 7
                        implicitHeight: 7
                        radius: 4
                        color: selector.statusColor
                    }

                    Text {
                        text: selector.summary
                        color: selector.statusColor
                        font.pixelSize: 13
                    }
                }
            }
        }
    }
}
