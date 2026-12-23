/**
 * @file Main.qml
 * @brief Defines the operator dashboard for live equipment telemetry.
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T
import QtQuick.Layouts

ApplicationWindow {
    id: root

    property size initialSize: Qt.size(1180, 760)
    width: Math.max(minimumWidth, initialSize.width)
    height: Math.max(minimumHeight, initialSize.height)
    minimumWidth: 940
    minimumHeight: 640
    visible: true
    title: "Equipment Monitor"
    color: Theme.background

    required property var deviceModel
    required property var deviceManager
    required property var historyViewModel
    required property var alarmHistory
    required property var csv
    Popup {
        id: exportStatus
        parent: T.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(490, parent.width - 40)
        height: exportBody.implicitHeight + 40
        padding: 20
        modal: true
        closePolicy: root.csv.busy ? Popup.NoAutoClose : Popup.CloseOnEscape
        property string result: ""
        property string detail: ""
        background: Rectangle {
            color: Theme.panelColor
            border.color: Theme.inputBorder
            radius: Theme.panelRadius
        }
        Connections {
            target: root.csv
            function onBusyChanged() {
                if (root.csv.busy)
                    exportStatus.open()
            }
            function onFinished(count, path, error) {
                exportStatus.result = error ? "CSV export stopped" : "Exported " + count + (count === 1 ? " row" : " rows")
                exportStatus.detail = error || path
                exportStatus.open()
            }
        }
        ColumnLayout {
            id: exportBody
            width: exportStatus.availableWidth
            spacing: 14
            Text {
                text: root.csv.busy ? "Exporting CSV\u2026" : exportStatus.result
                font.pixelSize: 18
                font.weight: Font.DemiBold
                color: Theme.primaryText
            }
            Text {
                visible: !root.csv.busy
                Layout.fillWidth: true
                text: exportStatus.detail
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                color: Theme.secondaryText
            }
            AppButton {
                objectName: "csvResultButton"
                Layout.alignment: Qt.AlignRight
                text: root.csv.busy ? "Cancel" : "Close"
                onClicked: root.csv.busy ? root.csv.cancel() : exportStatus.close()
            }
        }
    }
    AlarmHistory {
        id: journal
        csv: root.csv
        history: root.alarmHistory
        devices: root.deviceModel
    }
    AlarmSettings {
        id: settings
        device: root.viewModel
        metric: root.metric
    }
    property bool showingHistory: false

    DeviceManagement {
        id: management
        manager: root.deviceManager
        deviceModel: root.deviceModel
    }
    property bool lightTheme: false
    Binding {
        target: Theme
        property: "lightTheme"
        value: root.lightTheme
    }

    readonly property var viewModel: deviceModel.currentDevice
    readonly property var metric: viewModel?.metrics[viewModel.metricIndex] ?? ({key: "", label: "", unit: ""})
    readonly property color captionColor: Theme.header
    readonly property color captionTextColor: Theme.primaryText

    readonly property bool unrecordedExcess: viewModel !== null && !viewModel.alarmActive
                                             && viewModel.alarmConditionMet
    readonly property color alarmColor: viewModel?.alarmActive ? Theme.danger
                                        : unrecordedExcess ? Theme.warning : Theme.normal

    header: Rectangle {
        height: 64
        color: Theme.header

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 22
            anchors.rightMargin: 22
            spacing: 12

            Image {
                source: "icons/application.svg"
                sourceSize: Qt.size(34, 34)
            }

            Text {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                elide: Text.ElideRight
                text: root.width < 1020 ? "MONITOR" : "EQUIPMENT MONITOR"
                color: Theme.primaryText
                font.pixelSize: 16
                font.weight: Font.DemiBold
                font.letterSpacing: 1.1
            }

            AppButton {
                objectName: "historyToggle"
                Layout.preferredHeight: 34
                tone: root.showingHistory ? AppButton.Primary : AppButton.Outline
                text: root.showingHistory ? "Live dashboard" : "History"
                onClicked: root.showingHistory = !root.showingHistory
            }

            AppButton {
                objectName: "alarmHistoryButton"
                Layout.preferredHeight: 34
                tone: AppButton.Outline
                text: "Alarms"
                onClicked: journal.open()
            }

            AppButton {
                objectName: "manageDevices"
                Layout.preferredHeight: 34
                tone: AppButton.Outline
                text: "Manage devices"
                onClicked: management.open()
            }

            AppButton {
                objectName: "themeButton"
                Layout.preferredHeight: 34
                tone: AppButton.Quiet
                text: root.lightTheme ? "Dark theme" : "Light theme"
                Accessible.name: "Switch to " + text.toLowerCase()
                onClicked: root.lightTheme = !root.lightTheme
            }

            Rectangle {
                implicitWidth: countLabel.implicitWidth + 28
                implicitHeight: 32
                radius: 16
                color: root.deviceModel.onlineCount ? Theme.onlineBackground : Theme.offlineBackground

                Text {
                    id: countLabel
                    objectName: "onlineCount"
                    anchors.centerIn: parent
                    text: root.deviceModel.onlineCount + " Online"
                    color: root.deviceModel.onlineCount ? Theme.normal : Theme.secondaryText
                    font.weight: Font.DemiBold
                    font.pixelSize: 13
                }
            }
        }

        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.panelBorder
        }
    }

    footer: Rectangle {
        visible: root.viewModel?.persistenceErrorMessage.length > 0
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
                text: root.viewModel?.persistenceErrorMessage ?? ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Theme.primaryText
                font.pixelSize: 14
            }

            AppButton {
                text: "Dismiss"
                tone: AppButton.Quiet
                icon.source: "icons/close.svg"
                onClicked: root.viewModel?.dismissPersistenceError()
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: 18
        spacing: 16

        DeviceSidebar {
            Layout.preferredWidth: Math.min(270, root.width * 0.24)
            Layout.maximumHeight: parent.height
            Layout.alignment: Qt.AlignTop
            deviceModel: root.deviceModel
        }

        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            visible: root.viewModel === null
            text: "No devices available"
            color: Theme.secondaryText
            font.pixelSize: 16
        }

        Loader {
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            active: root.viewModel !== null
            visible: active
            sourceComponent: root.showingHistory ? historyPage : livePage
        }
    }

    Component { id: livePage; Dashboard {} }
    Component {
        id: historyPage
        HistoryDashboard {
            device: root.viewModel
            csv: root.csv
            history: root.historyViewModel
        }
    }

    component Dashboard: ScrollView {
        id: dashboard
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            width: dashboard.availableWidth
            height: Math.max(implicitHeight, dashboard.availableHeight)
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Text {
                    objectName: "deviceTitle"
                    Layout.fillWidth: true
                    text: root.viewModel.deviceName
                    textFormat: Text.PlainText
                    color: Theme.primaryText
                    font.pixelSize: 22
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }

                Text {
                    text: root.viewModel.sampleCount + " samples   \u00b7   Last update: " + root.viewModel.lastUpdate
                    color: Theme.secondaryText
                    font.pixelSize: 12
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 5
                Repeater {
                    model: root.viewModel?.metrics.length ?? 0
                    delegate: AppButton {
                        required property int index
                        readonly property var definition: root.viewModel.metrics[index]
                        objectName: "live_" + definition.key
                        Layout.fillWidth: true
                        Layout.preferredHeight: 34
                        horizontalPadding: 6
                        font.pixelSize: 13
                        text: definition.label
                        tone: root.viewModel.metricIndex === index ? AppButton.Primary : AppButton.Quiet
                        onClicked: root.viewModel.metricIndex = index
                        Rectangle {
                            anchors.right: parent.right
                            anchors.top: parent.top
                            width: 9
                            height: 9
                            radius: 5
                            color: Theme.danger
                            visible: parent.definition.active
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                StatusCard {
                    objectName: "temperatureCard"
                    Layout.fillWidth: true
                    label: root.metric.label
                    value: root.viewModel.sampleCount > 0
                           ? root.viewModel.currentValue.toFixed(root.metric.key === "rpm" ? 0 : root.metric.key === "temperature" ? 1 : 2) + " " + root.metric.unit
                           : "\u2014"
                    caption: root.viewModel.ruleEnabled
                             ? "Threshold: " + root.viewModel.alarmThreshold + " " + root.metric.unit
                             : "Alarm rule disabled"
                    accent: root.unrecordedExcess ? Theme.warning
                            : root.viewModel.alarmActive ? Theme.danger : Theme.cyan
                }

                StatusCard {
                    objectName: "statusCard"
                    Layout.fillWidth: true
                    label: "Status"
                    value: !root.viewModel.online ? root.viewModel.statusText
                           : root.unrecordedExcess ? "Rule matched"
                           : root.viewModel.alarmActive ? "Alarm"
                           : "Normal"
                    caption: !root.viewModel.monitoringActive ? "Monitoring stopped"
                             : root.viewModel.brokerConnected && !root.viewModel.online ? "Broker connected"
                             : root.viewModel.alarmAcknowledged ? "Acknowledged"
                             : "Monitoring active"
                    accent: root.viewModel.online || root.viewModel.alarmActive || root.unrecordedExcess
                            ? root.alarmColor : Theme.secondaryText
                }
            }

            TemperatureChart {
                objectName: "temperatureChart"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 144
                ruleEnabled: root.viewModel.ruleEnabled
                series: root.viewModel.series
                metric: root.metric
                threshold: root.viewModel.alarmThreshold
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: false
                Layout.preferredHeight: 166
                spacing: 12

                AlarmPanel {
                    objectName: "alarmPanel"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredWidth: 1
                    alarmActive: root.viewModel.alarmActive
                    acknowledged: root.viewModel.alarmAcknowledged
                    unrecordedExcess: root.unrecordedExcess
                    message: root.viewModel.alarmMessage
                    alarmColor: root.alarmColor
                    onAcknowledgeRequested: root.viewModel.acknowledgeAlarm()
                }

                MonitoringControls {
                    objectName: "monitoringControls"
                    ruleEnabled: root.viewModel.ruleEnabled
                    enabled: root.viewModel.deviceEnabled
                    Layout.preferredWidth: 1
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    monitoringActive: root.viewModel.monitoringActive
                    threshold: root.viewModel.alarmThreshold
                    metric: root.metric
                    onSettingsRequested: settings.open()
                    onRuleToggled: enabled => root.viewModel.ruleEnabled = enabled
                    onThresholdEdited: (value) => root.viewModel.alarmThreshold = value
                    onStartRequested: root.viewModel.startMonitoring()
                    onStopRequested: root.viewModel.stopMonitoring()
                }
            }
        }
    }
}
