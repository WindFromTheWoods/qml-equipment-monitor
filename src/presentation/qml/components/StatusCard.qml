import QtQuick

Rectangle {
    id: card

    required property string label
    required property string value
    required property string caption
    property color accent: Theme.cyan

    radius: 14
    color: Theme.panelColor
    border.color: Theme.panelBorder
    border.width: 1
    implicitHeight: 126

    Rectangle {
        width: 4
        height: 52
        radius: 2
        color: parent.accent
        anchors.left: parent.left
        anchors.leftMargin: 18
        anchors.verticalCenter: parent.verticalCenter
    }

    Column {
        anchors.left: parent.left
        anchors.leftMargin: 38
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        spacing: 7

        Text {
            text: card.label.toUpperCase()
            color: Theme.secondaryText
            font.pixelSize: 11
            font.weight: Font.DemiBold
            font.letterSpacing: 1.1
        }

        Text {
            text: card.value
            color: Theme.primaryText
            font.pixelSize: 26
            font.weight: Font.DemiBold
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 18
            elide: Text.ElideRight
            width: parent.width
        }

        Text {
            text: card.caption
            color: Theme.secondaryText
            font.pixelSize: 12
            elide: Text.ElideRight
            width: parent.width
        }
    }
}
