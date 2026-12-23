pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: page
    objectName: "historyDashboard"
    required property var device
    required property var history
    required property var csv
    readonly property var metrics: device?.metrics ?? []
    readonly property var ranges: [
        { label: "1h", hours: 1 }, { label: "24h", hours: 24 },
        { label: "7d", hours: 168 }, { label: "30d", hours: 720 }
    ]
    property int metricIndex: 0
    property int rangeIndex: 1
    readonly property var metric: metrics[metricIndex]
    property double until: Date.now()
    property double span: 86400000
    property bool customRange: false
    readonly property double from: until - span
    readonly property bool pending: delay.running || history.loading
    readonly property var stats: pending ? null : history.statistics[0] ?? null
    readonly property var series: stats ? history.samples : []
    spacing: 12

    function reload() {
        delay.stop()
        if (device)
            history.loadChart(device.deviceId, metric.key, metric.unit, new Date(from), new Date(until))
    }

    function preset(index) {
        customRange = false
        rangeIndex = index
        span = ranges[index].hours * 3600000
        until = Date.now()
        reload()
    }

    function zoom(factor, anchor) {
        const duration = Math.max(1000, Math.min(2592000000, Math.round(span * factor)))
        if (duration === span)
            return
        customRange = true
        until = Math.min(Date.now(), Math.round(until + (duration - span) * (1 - anchor)))
        span = duration
        delay.restart()
    }

    function pan(fraction) {
        customRange = true
        until = Math.min(Date.now(), Math.round(until - span * fraction))
        reload()
    }

    function formatTime(ms) {
        return Qt.formatDateTime(new Date(ms), span < 60000 ? "dd MMM hh:mm:ss.zzz" : "dd MMM hh:mm:ss")
    }

    Timer { id: delay; interval: 130; onTriggered: page.reload() }
    Component.onCompleted: {
        metricIndex = device.metricIndex
        reload()
    }
    Connections {
        target: page
        function onDeviceChanged() { if (page.device) page.reload() }
    }

    component SmallButton: AppButton {
        Layout.preferredHeight: 34
        horizontalPadding: 11
        font.pixelSize: 13
        tone: AppButton.Quiet
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        Text {
            text: "Telemetry history"
            color: Theme.primaryText
            font.pixelSize: 22
            font.weight: Font.DemiBold
        }
        Text {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: page.device?.deviceName ?? ""
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: Theme.secondaryText
            font.pixelSize: 15
        }
        Repeater {
            model: page.ranges
            delegate: SmallButton {
                required property int index
                required property var modelData
                objectName: "range_" + modelData.label
                text: modelData.label
                tone: !page.customRange && page.rangeIndex === index
                      ? AppButton.Outline : AppButton.Quiet
                onClicked: page.preset(index)
            }
        }
        SmallButton {
            objectName: "refreshHistory"
            text: "Refresh"
            tone: AppButton.Outline
            onClicked: page.customRange ? page.reload() : page.preset(page.rangeIndex)
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 5
        Repeater {
            model: page.metrics.length
            delegate: SmallButton {
                required property int index
                readonly property var modelData: page.metrics[index]
                Layout.fillWidth: true
                horizontalPadding: 6
                objectName: "metric_" + modelData.key
                text: modelData.label
                tone: page.metricIndex === index ? AppButton.Primary : AppButton.Quiet
                onClicked: {
                    page.metricIndex = index
                    page.reload()
                }
            }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 86
        color: Theme.panelColor
        border.color: Theme.panelBorder
        radius: Theme.panelRadius
        RowLayout {
            anchors.fill: parent
            anchors.margins: 16
            Repeater {
                model: ["Minimum", "Average", "Maximum", "Samples"]
                delegate: ColumnLayout {
                    id: statistic
                    required property int index
                    required property string modelData
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.minimumWidth: 0
                    spacing: 5
                    Text {
                        text: statistic.modelData
                        color: Theme.secondaryText
                        font.pixelSize: 13
                    }
                    Text {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        objectName: "history" + statistic.modelData
                        text: !page.stats ? (statistic.index === 3 && !page.pending && !page.history.errorMessage ? "0" : "\u2014")
                              : statistic.index === 3 ? Number(page.stats.count).toLocaleString(Qt.locale(), "f", 0)
                              : Number(page.stats[statistic.modelData.toLowerCase()]).toFixed(2) + " " + page.metric.unit
                        color: statistic.index === 1 ? Theme.cyan : Theme.primaryText
                        font.pixelSize: 21
                        minimumPixelSize: 12
                        fontSizeMode: Text.HorizontalFit
                        font.weight: Font.DemiBold
                    }
                }
            }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        radius: Theme.panelRadius
        color: Theme.panelColor
        border.color: Theme.panelBorder
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: page.formatTime(page.from) + "  \u2013  " + page.formatTime(page.until)
                    color: Theme.primaryText
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                SmallButton {
                    objectName: "zoomOut"
                    text: "\u2212"
                    Accessible.name: "Zoom out"
                    enabled: page.span < 2592000000
                    onClicked: page.zoom(2, 0.5)
                }
                SmallButton {
                    objectName: "zoomIn"
                    text: "+"
                    Accessible.name: "Zoom in"
                    enabled: page.span > 1000
                    onClicked: page.zoom(0.5, 0.5)
                }
                SmallButton {
                    objectName: "fitHistory"
                    text: "Fit data"
                    enabled: page.series.length > 0
                    onClicked: {
                        const first = page.series[0].timestamp.getTime()
                        const last = page.series[page.series.length - 1].timestamp.getTime()
                        page.customRange = true
                        page.span = Math.max(1000, Math.min(2592000000, Math.ceil((last - first) * 1.08)))
                        page.until = Math.min(Date.now(), Math.ceil((first + last + page.span) / 2))
                        page.reload()
                    }
                }
                SmallButton {
                    objectName: "resetHistory"
                    text: "Reset"
                    onClicked: page.preset(page.rangeIndex)
                }
            }
            HistoryChart {
                id: chart
                objectName: "historyChart"
                Layout.fillWidth: true
                Layout.fillHeight: true
                series: page.series
                from: page.from
                span: page.span
                minimum: page.stats?.minimum ?? 0
                maximum: page.stats?.maximum ?? 0
                unit: page.metric.unit
                threshold: page.metric?.threshold ?? 0
                ruleEnabled: !!page.metric?.enabled
                onZoomRequested: (factor, anchor) => page.zoom(factor, anchor)
                onPanRequested: fraction => page.pan(fraction)
                Text {
                    anchors.centerIn: parent
                    width: parent.width - 30
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    visible: !page.stats
                    text: page.pending ? "Loading history\u2026" : page.history.errorMessage
                          || "No " + page.metric.key + " measurements in this range"
                    color: page.history.errorMessage ? Theme.danger : Theme.secondaryText
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 7
                Rectangle { implicitWidth: 10; implicitHeight: 10; radius: 5; color: Theme.cyan }
                Text { text: page.metric.label; color: Theme.primaryText; font.pixelSize: 12 }
                Rectangle {
                    visible: chart.ruleEnabled
                    Layout.leftMargin: 12
                    implicitWidth: 18
                    implicitHeight: 2
                    color: Theme.warning
                }
                Text {
                    visible: chart.ruleEnabled
                    text: "Alarm threshold  " + chart.threshold + " " + chart.unit
                    color: Theme.primaryText
                    font.pixelSize: 12
                }
                Item { Layout.fillWidth: true }
                Text {
                    visible: parent.width >= 710
                    text: "Scroll to zoom   \u00b7   Drag to pan"
                    color: Theme.secondaryText
                    font.pixelSize: 12
                }
                CsvExportButton {
                    objectName: "exportTelemetry"
                    csv: page.csv
                    metric: page.metric.label
                    enabled: !page.pending && !page.csv.busy && !page.history.errorMessage
                }
            }
        }
    }
}
