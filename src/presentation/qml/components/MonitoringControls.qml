import QtQuick
import QtQuick.Layouts

Rectangle {
    id: controls

    required property bool monitoringActive
    required property real threshold
    required property bool ruleEnabled

    signal thresholdEdited(int value)
    signal startRequested()
    signal stopRequested()

    radius: Theme.panelRadius
    color: Theme.panelColor
    border.color: Theme.panelBorder

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 6

        Text {
            text: "ALARM THRESHOLD"
            color: Theme.primaryText
            font.pixelSize: 12
            font.weight: Font.DemiBold
            font.letterSpacing: 0.8
        }

        AppSpinBox {
            objectName: "thresholdInput"
            enabled: controls.ruleEnabled
            Layout.fillWidth: true
            from: 40
            to: 120
            suffix: "°C"
            Accessible.name: "Alarm threshold in degrees Celsius"
            value: Math.round(controls.threshold)
            onValueModified: {
                controls.thresholdEdited(value)
                // A failed save leaves the committed threshold unchanged.
                if (value !== Math.round(controls.threshold))
                    value = Qt.binding(() => Math.round(controls.threshold))
            }
        }

        Item { Layout.fillHeight: true }

        AppButton {
            objectName: "monitoringButton"
            tone: controls.monitoringActive ? AppButton.Stop : AppButton.Primary
            icon.source: controls.monitoringActive ? "icons/stop.svg" : "icons/play.svg"
            Layout.fillWidth: true
            text: controls.monitoringActive ? "Stop monitoring" : "Start monitoring"
            onClicked: {
                if (controls.monitoringActive)
                    controls.stopRequested()
                else
                    controls.startRequested()
            }
        }
    }
}
