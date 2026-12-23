import QtQuick
import QtQuick.Layouts

Rectangle {
    id: controls

    required property bool monitoringActive
    required property real threshold
    required property bool ruleEnabled

    required property var metric
    signal settingsRequested()
    signal ruleToggled(bool enabled)
    signal thresholdEdited(real value)
    signal startRequested()
    signal stopRequested()

    radius: Theme.panelRadius
    color: Theme.panelColor
    border.color: Theme.panelBorder

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: "THRESHOLD"
                color: Theme.primaryText
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }
            AppButton {
                objectName: "alarmSettingsButton"
                Layout.preferredHeight: 26
                horizontalPadding: 9
                font.pixelSize: 12
                text: "Rule settings"
                tone: AppButton.Quiet
                onClicked: controls.settingsRequested()
            }
            AppButton {
                objectName: "ruleToggle"
                Layout.preferredHeight: 26
                horizontalPadding: 12
                font.pixelSize: 12
                tone: controls.ruleEnabled ? AppButton.Outline : AppButton.Quiet
                text: controls.ruleEnabled ? "On" : "Off"
                Accessible.name: "Alarm rule " + text
                onClicked: controls.ruleToggled(!controls.ruleEnabled)
            }
        }

        AppSpinBox {
            objectName: "thresholdInput"
            id: input
            Layout.fillWidth: true
            scale: ["temperature", "rpm"].includes(controls.metric.key) ? 1 : 100
            from: -100000000
            to: 100000000
            suffix: controls.metric.unit
            Accessible.name: controls.metric.label + " alarm threshold"
            value: Math.round(controls.threshold * scale)
            validator: DoubleValidator {
                bottom: input.from / input.scale
                top: input.to / input.scale
                decimals: input.scale === 1 ? 0 : 2
                notation: DoubleValidator.StandardNotation
                locale: input.locale.name
            }
            valueFromText: (text, locale) => Math.round(Number.fromLocaleString(locale, text) * input.scale)
            onValueModified: {
                controls.thresholdEdited(value / scale)
                value = Qt.binding(() => Math.round(controls.threshold * scale))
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
