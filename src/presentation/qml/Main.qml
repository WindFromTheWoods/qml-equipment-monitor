/**
 * @file Main.qml
 * @brief Defines the operator dashboard for live equipment telemetry.
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: root

    width: 1180
    height: 760
    minimumWidth: 940
    minimumHeight: 640
    visible: true
    title: "Equipment Monitor"
    color: Theme.background

    required property var viewModel

    readonly property bool unrecordedExcess: !viewModel.alarmActive
                                             && viewModel.sampleCount > 0
                                             && viewModel.currentTemperature > viewModel.alarmThreshold
    readonly property color alarmColor: viewModel.alarmActive ? Theme.danger
                                        : unrecordedExcess ? Theme.warning : Theme.normal

    header: Rectangle {
        height: 72
        color: Theme.header
        border.color: Theme.panelBorder

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 26
            anchors.rightMargin: 26
            spacing: 16

            Rectangle {
                Layout.preferredWidth: 38
                Layout.preferredHeight: 38
                radius: 10
                color: Theme.logoBackground

                Text {
                    anchors.centerIn: parent
                    text: "EM"
                    color: Theme.cyan
                    font.pixelSize: 13
                    font.bold: true
                }
            }

            ColumnLayout {
                spacing: 1

                Text {
                    text: "EQUIPMENT MONITOR"
                    color: Theme.primaryText
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    font.letterSpacing: 1.2
                }

                Text {
                    text: "Industrial telemetry dashboard"
                    color: Theme.secondaryText
                    font.pixelSize: 12
                }
            }

            Item { Layout.fillWidth: true }

            Rectangle {
                implicitWidth: statusRow.implicitWidth + 26
                implicitHeight: 36
                radius: 18
                color: root.viewModel.online ? Theme.onlineBackground : Theme.offlineBackground
                border.color: root.viewModel.online ? Theme.onlineBorder : Theme.offlineBorder

                Row {
                    id: statusRow
                    anchors.centerIn: parent
                    spacing: 9

                    Rectangle {
                        width: 8
                        height: 8
                        radius: 4
                        color: root.viewModel.online ? Theme.cyan : Theme.secondaryText
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    Text {
                        text: root.viewModel.statusText
                        color: root.viewModel.online ? Theme.cyan : Theme.secondaryText
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                }
            }
        }
    }

    footer: Rectangle {
        visible: root.viewModel.persistenceErrorMessage.length > 0
        implicitHeight: errorRow.implicitHeight + 20
        color: Theme.errorBackground
        border.color: Theme.danger

        RowLayout {
            id: errorRow
            anchors.fill: parent
            anchors.margins: 10
            spacing: 16

            Text {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: root.viewModel.persistenceErrorMessage
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Theme.primaryText
                font.pixelSize: 14
            }

            Button {
                text: "Dismiss"
                onClicked: root.viewModel.dismissPersistenceError()
            }
        }
    }

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            width: parent.width
            spacing: 18

            Item { implicitHeight: 4 }

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 24
                Layout.rightMargin: 24
                spacing: 14

                StatusCard {
                    Layout.fillWidth: true
                    label: "Device"
                    value: root.viewModel.deviceName
                    caption: root.viewModel.deviceType
                }

                StatusCard {
                    Layout.fillWidth: true
                    label: "Temperature"
                    value: root.viewModel.sampleCount > 0
                           ? root.viewModel.currentTemperature.toFixed(1) + " °C"
                           : "—"
                    caption: "Threshold: " + root.viewModel.alarmThreshold.toFixed(0) + " °C"
                    accent: root.unrecordedExcess ? Theme.warning
                            : root.viewModel.alarmActive ? Theme.danger : Theme.cyan
                }

                StatusCard {
                    Layout.fillWidth: true
                    label: "Samples received"
                    value: root.viewModel.sampleCount.toString()
                    caption: "Last update: " + root.viewModel.lastUpdate
                    accent: Theme.sampleAccent
                }

                StatusCard {
                    Layout.fillWidth: true
                    label: "Status"
                    value: root.unrecordedExcess ? "Above threshold"
                           : root.viewModel.alarmActive ? "Alarm" : "Normal"
                    caption: root.viewModel.alarmAcknowledged ? "Acknowledged" : "Monitoring active"
                    accent: root.alarmColor
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 24
                Layout.rightMargin: 24
                Layout.bottomMargin: 24
                spacing: 18

                TemperatureChart {
                    objectName: "temperatureChart"
                    Layout.fillWidth: true
                    Layout.preferredWidth: 720
                    Layout.preferredHeight: 440
                    series: root.viewModel.temperatureSeries
                    threshold: root.viewModel.alarmThreshold
                }

                ColumnLayout {
                    Layout.preferredWidth: 330
                    Layout.fillHeight: true
                    spacing: 16

                    AlarmPanel {
                        objectName: "alarmPanel"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 230
                        alarmActive: root.viewModel.alarmActive
                        acknowledged: root.viewModel.alarmAcknowledged
                        unrecordedExcess: root.unrecordedExcess
                        message: root.viewModel.alarmMessage
                        alarmColor: root.alarmColor
                        onAcknowledgeRequested: root.viewModel.acknowledgeAlarm()
                    }

                    MonitoringControls {
                        objectName: "monitoringControls"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        online: root.viewModel.online
                        threshold: root.viewModel.alarmThreshold
                        onThresholdEdited: (value) => root.viewModel.alarmThreshold = value
                        onStartRequested: root.viewModel.startMonitoring()
                        onStopRequested: root.viewModel.stopMonitoring()
                    }
                }
            }
        }
    }
}
