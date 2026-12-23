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

    required property var history
    required property var csv
    property string appliedStart: ""
    property string appliedEnd: ""
    required property var devices
    width: Math.min(1040, parent.width - 36)
    height: Math.min(780, parent.height - 36)
    property double now: Date.now()
    readonly property var levels: ["Information", "Warning", "Critical"]
    readonly property var states: ["Active", "Acknowledged", "Resolved"]

    function search() {
        appliedStart = start.text
        appliedEnd = end.text
        list.positionViewAtBeginning()
        history.search(all.checked ? "" : String(device.currentValue),
                       severity.currentIndex - 1, status.currentIndex - 1, start.text, end.text)
    }
    function stamp(value) {
        return value == null ? "\u2014" : Qt.formatDateTime(new Date(value), "dd MMM yyyy hh:mm:ss")
    }
    function duration(value) {
        if (value < 0)
            return "\u2014"
        const seconds = Math.floor(value / 1000)
        return Math.floor(seconds / 3600) + ":" + String(Math.floor(seconds / 60) % 60).padStart(2, "0")
               + ":" + String(seconds % 60).padStart(2, "0")
    }
    onAboutToShow: {
        device.currentIndex = devices.currentIndex
        if (device.currentIndex < 0)
            all.checked = true
        now = Date.now()
        search()
    }
    Timer {
        interval: 1000
        repeat: true
        running: popup.visible
        onTriggered: popup.now = Date.now()
    }
    Timer {
        interval: 5000
        repeat: true
        running: popup.visible && !list.moving && list.atYBeginning
        onTriggered: popup.history.refresh()
    }
    component Action: AppButton {
        Layout.preferredHeight: 34
        tone: AppButton.Quiet
        font.pixelSize: 13
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 12
        RowLayout {
            Caption {
                text: "Alarm history"
                font.pixelSize: 22
                color: Theme.primaryText
                font.weight: Font.DemiBold
            }
            Item { Layout.fillWidth: true }
            Caption { text: "Local time  \u00b7  Filter by time raised" }
            CsvExportButton {
                objectName: "exportAlarms"
                csv: popup.csv
                enabled: !popup.csv.busy && !popup.history.errorMessage
                         && start.text === popup.appliedStart && end.text === popup.appliedEnd
                ToolTip.visible: hovered && !enabled
                ToolTip.text: "Apply valid filters with Search before exporting."
            }
            Action { objectName: "closeJournal"; text: "Close"; onClicked: popup.close() }
        }
        RowLayout {
            spacing: 10
            CheckBox {
                id: all
                objectName: "allAlarmDevices"
                text: "All devices"
                palette.windowText: Theme.primaryText
                checked: true
                enabled: device.count > 0
                onToggled: popup.search()
            }
            ComboBox {
                id: device
                objectName: "journalDevice"
                model: popup.devices
                textRole: "deviceName"
                valueRole: "deviceId"
                displayText: all.checked ? "Select a device" : currentText
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                enabled: count > 0
                onActivated: {
                    all.checked = false
                    popup.search()
                }
            }
            ComboBox {
                id: severity
                objectName: "journalSeverity"
                Layout.preferredWidth: 180
                model: ["All severities"].concat(popup.levels)
                onActivated: popup.search()
            }
            ComboBox {
                id: status
                objectName: "journalStatus"
                Layout.preferredWidth: 185
                model: ["All statuses"].concat(popup.states)
                onActivated: popup.search()
            }
        }
        RowLayout {
            Caption { text: "From" }
            TextField {
                id: start
                objectName: "journalFrom"
                Layout.fillWidth: true
                placeholderText: "yyyy-MM-dd HH:mm"
                onAccepted: popup.search()
                selectByMouse: true
            }
            Caption { text: "Until (exclusive)" }
            TextField {
                id: end
                objectName: "journalUntil"
                Layout.fillWidth: true
                placeholderText: "yyyy-MM-dd HH:mm"
                onAccepted: popup.search()
                selectByMouse: true
            }
            Action {
                text: "Reset"
                onClicked: {
                    all.checked = true
                    severity.currentIndex = 0
                    status.currentIndex = 0
                    start.clear()
                    end.clear()
                    popup.search()
                }
            }
            Action {
                text: "Search"
                objectName: "journalSearch"
                tone: AppButton.Primary
                onClicked: popup.search()
            }
        }
        ListView {
            id: list
            objectName: "alarmList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 7
            model: popup.history.entries
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property color accent: [Theme.danger, Theme.warning, Theme.normal][modelData.state]
                width: list.width - 12
                height: 110
                color: Theme.header
                radius: 10
                border.color: Theme.panelBorder
                Rectangle { x: 0; y: 15; width: 4; height: 80; radius: 2; color: row.accent }
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 4
                    RowLayout {
                        Caption {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            elide: Text.ElideRight
                            text: row.modelData.device
                            color: Theme.primaryText
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                        }
                        Caption {
                            text: popup.levels[row.modelData.severity]
                            color: [Theme.secondaryText, Theme.warning, Theme.danger][row.modelData.severity]
                        }
                        Rectangle {
                            implicitWidth: badge.implicitWidth + 22
                            implicitHeight: 24
                            radius: 12
                            color: Qt.alpha(row.accent, 0.13)
                            Caption {
                                id: badge
                                anchors.centerIn: parent
                                text: popup.states[row.modelData.state]
                                font.weight: Font.DemiBold
                                color: row.accent
                            }
                        }
                    }
                    RowLayout {
                        Caption {
                            Layout.fillWidth: true
                            text: row.modelData.metric + "  " + Number(row.modelData.value.toFixed(3)) + " "
                                  + row.modelData.unit + "    \u00b7    Threshold  " + row.modelData.threshold + " " + row.modelData.unit
                            color: Theme.primaryText
                        }
                        Caption {
                            text: "Duration  " + popup.duration(row.modelData.state === 2 ? row.modelData.durationMs
                                                 : Math.max(0, popup.now - row.modelData.raised))
                        }
                    }
                    RowLayout {
                        spacing: 24
                        Caption { text: "Raised  " + popup.stamp(row.modelData.raised); font.pixelSize: 12 }
                        Caption { text: "Acknowledged  " + popup.stamp(row.modelData.acknowledged); font.pixelSize: 12 }
                        Caption { text: "Resolved  " + popup.stamp(row.modelData.resolved); font.pixelSize: 12 }
                    }
                }
            }
            Caption {
                anchors.centerIn: parent
                visible: list.count === 0
                text: popup.history.loading ? "Loading alarms\u2026" : popup.history.errorMessage || "No matching alarms"
                color: popup.history.errorMessage ? Theme.danger : Theme.secondaryText
            }
        }
        RowLayout {
            Caption {
                Layout.fillWidth: true
                text: popup.history.errorMessage && list.count ? popup.history.errorMessage
                      : "Page " + popup.history.pageNumber + "   \u00b7   " + list.count + " events"
            }
            Action {
                text: "Previous"
                enabled: !popup.history.loading && popup.history.pageNumber > 1
                onClicked: { list.positionViewAtBeginning(); popup.history.previousPage() }
            }
            Action {
                text: "Next"
                enabled: !popup.history.loading && popup.history.hasNext
                onClicked: { list.positionViewAtBeginning(); popup.history.nextPage() }
            }
        }
    }
}
