import QtQuick
import QtQuick.Controls.Basic

Button {
    id: control

    enum Tone { Primary, Stop, Outline, Quiet }
    property int tone: AppButton.Primary

    readonly property color foreground: !enabled ? Theme.disabledText
                                       : tone === AppButton.Primary ? Theme.inputBackground
                                       : tone === AppButton.Stop ? Theme.stopText
                                       : tone === AppButton.Outline ? Theme.cyan : Theme.primaryText
    readonly property color surface: tone === AppButton.Primary ? Theme.cyan
                                    : tone === AppButton.Stop ? Theme.stopBackground
                                    : tone === AppButton.Outline ? Theme.header : Theme.panelColor

    hoverEnabled: true
    horizontalPadding: 16
    spacing: 9
    font.pixelSize: Theme.controlFontSize
    font.weight: Font.DemiBold
    icon.width: 18
    icon.height: 18
    icon.color: foreground
    palette.buttonText: foreground
    palette.disabled.buttonText: Theme.disabledText

    background: Rectangle {
        implicitHeight: Theme.controlHeight
        radius: Theme.controlRadius
        color: !control.enabled ? Theme.disabledBackground
               : control.down ? Qt.darker(control.surface, 1.18)
               : control.hovered ? Qt.lighter(control.surface, 1.22) : control.surface
        border.width: control.visualFocus ? 2 : 1
        border.color: !control.enabled ? Theme.panelBorder
                      : control.visualFocus ? Theme.primaryText
                      : control.tone === AppButton.Stop ? Theme.stopBorder
                      : control.tone === AppButton.Quiet ? Theme.inputBorder : Theme.cyan

        Behavior on color { ColorAnimation { duration: Theme.animationDuration } }
        Behavior on border.color { ColorAnimation { duration: Theme.animationDuration } }
    }
}
