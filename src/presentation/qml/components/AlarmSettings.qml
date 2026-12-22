pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Templates as T
import QtQuick.Layouts

Popup {
    id: popup
    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true
    padding: 22
    closePolicy: Popup.CloseOnEscape
    background: Rectangle {
        radius: Theme.panelRadius
        color: Theme.panelColor
        border.color: Theme.inputBorder
    }
    T.Overlay.modal: Rectangle { color: "#99040b16" }
    palette.text: Theme.primaryText
    palette.buttonText: Theme.primaryText
    palette.window: Theme.header
    palette.base: Theme.inputBackground
    palette.button: Theme.inputBackground
    palette.highlight: Theme.logoBackground
    palette.highlightedText: Theme.primaryText
    palette.placeholderText: Theme.secondaryText

    component Caption: Text {
        color: Theme.secondaryText
        font.pixelSize: 13
        textFormat: Text.PlainText
    }

    required property var device
    required property var metric
    width: 470
    height: form.implicitHeight + 44
    property string error: ""
    readonly property real marginValue: Number.fromLocaleString(Qt.locale(), marginField.text)
    readonly property real delaySeconds: Number.fromLocaleString(Qt.locale(), delayField.text)
    onAboutToShow: {
        error = ""
        comparison.currentIndex = metric.comparison
        severity.currentIndex = metric.severity
        marginField.text = Number(metric.hysteresis).toLocaleString(Qt.locale(), "f", 4)
        delayField.text = Number(metric.delayMs / 1000).toLocaleString(Qt.locale(), "f", 3)
    }

    ColumnLayout {
        id: form
        width: popup.availableWidth
        spacing: 14
        Caption {
            text: popup.metric.label + " alarm rule"
            color: Theme.primaryText
            font.pixelSize: 20
            font.bold: true
        }
        GridLayout {
            columns: 2
            columnSpacing: 20
            rowSpacing: 12
            Layout.fillWidth: true
            Caption { text: "Trigger condition" }
            ComboBox {
                id: comparison
                objectName: "ruleComparison"
                Layout.fillWidth: true
                model: ["Above", "At or above", "Below", "At or below"]
            }
            Caption { text: "Severity" }
            ComboBox {
                id: severity
                objectName: "ruleSeverity"
                Layout.fillWidth: true
                model: ["Information", "Warning", "Critical"]
            }
            Caption { text: "Hysteresis (" + popup.metric.unit + ")" }
            TextField {
                id: marginField
                objectName: "hysteresisField"
                Layout.fillWidth: true
                selectByMouse: true
                validator: DoubleValidator { bottom: 0; decimals: 4; notation: DoubleValidator.StandardNotation }
            }
            Caption { text: "Activation delay (s)" }
            TextField {
                id: delayField
                objectName: "delayField"
                Layout.fillWidth: true
                selectByMouse: true
                validator: DoubleValidator { bottom: 0; top: 2147483; decimals: 3; notation: DoubleValidator.StandardNotation }
            }
        }
        Caption {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.cyan
            text: {
                if (!marginField.acceptableInput || !delayField.acceptableInput)
                    return "Enter non-negative values."
                const high = comparison.currentIndex < 2
                const limit = popup.metric.threshold
                const recovery = limit + (high ? -1 : 1) * popup.marginValue
                const unit = " " + popup.metric.unit
                return "Trigger " + comparison.currentText.toLowerCase() + " " + limit + unit
                    + " after " + popup.delaySeconds + " s. "
                    + (popup.marginValue > 0 ? "Resolve " + (high ? "below " : "above ")
                       + Number(recovery.toFixed(5)) + unit + "." : "Resolve when the condition clears.")
            }
        }
        Caption {
            visible: popup.error.length > 0
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.danger
            text: popup.error
        }
        RowLayout {
            Item { Layout.fillWidth: true }
            AppButton { text: "Cancel"; tone: AppButton.Quiet; onClicked: popup.close() }
            AppButton {
                text: "Save rule"
                objectName: "saveAlarmRule"
                enabled: marginField.acceptableInput && delayField.acceptableInput
                onClicked: {
                    if (popup.device.configureRule(popup.marginValue, Math.round(popup.delaySeconds * 1000),
                                                   severity.currentIndex, comparison.currentIndex))
                        popup.close()
                    else
                        popup.error = popup.device.persistenceErrorMessage || "Cannot save rule."
                }
            }
        }
    }
}
