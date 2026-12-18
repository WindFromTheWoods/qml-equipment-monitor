import QtQuick
import QtQuick.Layouts

Rectangle {
    id: panel

    required property bool alarmActive
    required property bool acknowledged
    required property bool unrecordedExcess
    required property string message
    required property color alarmColor

    signal acknowledgeRequested()

    radius: Theme.panelRadius
    color: panel.alarmActive ? Theme.alarmBackground : Theme.panelColor
    border.color: panel.alarmActive ? Theme.alarmBorder : Theme.panelBorder

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.panelPadding
        spacing: 12

        RowLayout {
            Layout.fillWidth: true

            Rectangle {
                Layout.preferredWidth: 12
                Layout.preferredHeight: 12
                radius: 6
                color: panel.alarmColor
            }

            Text {
                text: panel.unrecordedExcess ? "ABOVE THRESHOLD"
                      : panel.alarmActive ? "ACTIVE ALARM" : "NO ACTIVE ALARMS"
                color: panel.alarmColor
                font.pixelSize: 12
                font.weight: Font.Bold
                font.letterSpacing: 0.7
            }

            Item { Layout.fillWidth: true }
        }

        Text {
            Layout.fillWidth: true
            text: panel.unrecordedExcess
                  ? "Temperature exceeds the threshold. No active alarm recorded."
                  : panel.message
            color: Theme.primaryText
            font.pixelSize: 17
            font.weight: Font.Medium
            wrapMode: Text.WordWrap
        }

        Item { Layout.fillHeight: true }

        AppButton {
            objectName: "acknowledgeButton"
            tone: AppButton.Outline
            icon.source: "icons/check.svg"
            Layout.fillWidth: true
            text: panel.acknowledged
                  ? "Acknowledged"
                  : "Acknowledge alarm"
            enabled: panel.alarmActive
                     && !panel.acknowledged
            onClicked: panel.acknowledgeRequested()
        }
    }
}
