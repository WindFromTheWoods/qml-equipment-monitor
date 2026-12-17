import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: controls

    required property bool online
    required property real threshold

    signal thresholdEdited(int value)
    signal startRequested()
    signal stopRequested()

    radius: Theme.panelRadius
    color: Theme.panelColor
    border.color: Theme.panelBorder

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.panelPadding
        spacing: 10

        Text {
            text: "CONTROL"
            color: Theme.primaryText
            font.pixelSize: 12
            font.weight: Font.DemiBold
            font.letterSpacing: 0.8
        }

        Text {
            text: "Alarm threshold, °C"
            color: Theme.secondaryText
            font.pixelSize: 12
        }

        SpinBox {
            objectName: "thresholdInput"
            Layout.fillWidth: true
            from: 40
            to: 120
            editable: true
            value: Math.round(controls.threshold)
            onValueModified: controls.thresholdEdited(value)
        }

        Item { Layout.fillHeight: true }

        Button {
            objectName: "monitoringButton"
            Layout.fillWidth: true
            text: controls.online ? "Stop monitoring" : "Start monitoring"
            onClicked: {
                if (controls.online)
                    controls.stopRequested()
                else
                    controls.startRequested()
            }
        }
    }
}
