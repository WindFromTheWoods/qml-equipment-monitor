pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic

SpinBox {
    id: control

    property string suffix: ""
    property int scale: 1
    function formatValue(number, numberLocale) {
        return Number(number / scale).toLocaleString(numberLocale, "f", scale === 1 ? 0 : 2)
    }
    textFromValue: (number, numberLocale) => formatValue(number, numberLocale)

    implicitWidth: 180
    implicitHeight: Theme.controlHeight
    editable: true
    hoverEnabled: true
    font.pixelSize: Theme.controlFontSize + 2
    font.weight: Font.DemiBold

    background: Rectangle {
        radius: Theme.controlRadius
        color: Theme.inputBackground
        border.width: control.activeFocus ? 2 : 1
        border.color: control.activeFocus ? Theme.cyan
                      : control.hovered ? Theme.secondaryText : Theme.inputBorder
        Behavior on border.color { ColorAnimation { duration: Theme.animationDuration } }
    }

    contentItem: TextInput {
        id: editor

        text: control.formatValue(control.value, control.locale)
        font: control.font
        color: control.enabled ? Theme.primaryText : Theme.secondaryText
        selectionColor: Theme.cyan
        selectedTextColor: Theme.inputBackground
        horizontalAlignment: TextInput.AlignHCenter
        verticalAlignment: TextInput.AlignVCenter
        readOnly: !control.editable
        validator: control.validator
        inputMethodHints: control.inputMethodHints
        selectByMouse: true
        clip: true

        // Keep the unit outside the editable number and center them as a pair.
        rightPadding: unit.visible ? unit.implicitWidth + 5 : 0
        Text {
            id: unit
            x: (editor.width - editor.rightPadding + editor.contentWidth) / 2 + 5
            anchors.verticalCenter: parent.verticalCenter
            visible: text.length > 0
            text: control.suffix
            font.pixelSize: Theme.controlFontSize
            color: Theme.secondaryText
        }
    }

    component StepIndicator: Item {
        id: step

        required property bool increment
        readonly property bool onLeft: increment === control.mirrored
        readonly property bool pressed: increment ? control.up.pressed : control.down.pressed
        readonly property bool hovered: increment ? control.up.hovered : control.down.hovered

        implicitWidth: Theme.controlHeight
        implicitHeight: Theme.controlHeight
        height: control.height
        x: onLeft ? 0 : control.width - width

        Rectangle {
            anchors.fill: parent
            anchors.margins: 3
            radius: Theme.controlRadius - 2
            color: step.pressed ? Theme.onlineBorder : Theme.logoBackground
            opacity: step.enabled && (step.hovered || step.pressed) ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.animationDuration } }
        }

        Rectangle {
            x: step.onLeft ? step.width - width : 0
            anchors.verticalCenter: parent.verticalCenter
            width: 1
            height: step.height / 2
            color: Theme.inputBorder
        }

        Image {
            anchors.centerIn: parent
            source: step.increment ? "icons/plus.svg" : "icons/minus.svg"
            sourceSize: Qt.size(18, 18)
            opacity: step.enabled ? 1 : 0.35
        }
    }

    up.indicator: StepIndicator { increment: true }
    down.indicator: StepIndicator { increment: false }
}
