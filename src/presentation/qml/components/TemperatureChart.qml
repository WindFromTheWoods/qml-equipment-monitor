import QtQuick
import QtQuick.Layouts

Rectangle {
    id: chart

    required property var metric
    required property var series
    required property real threshold
    required property bool ruleEnabled

    Connections {
        target: Theme
        function onChartGridChanged() { telemetryChart.requestPaint() }
    }

    onRuleEnabledChanged: telemetryChart.requestPaint()

    onSeriesChanged: telemetryChart.requestPaint()
    onThresholdChanged: telemetryChart.requestPaint()

    radius: Theme.panelRadius
    color: Theme.panelColor
    border.color: Theme.panelBorder

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 6

        RowLayout {
            Layout.fillWidth: true

            ColumnLayout {
                spacing: 3

                Text {
                    text: "REAL-TIME " + chart.metric.label.toUpperCase() + " (" + chart.metric.unit + ")"
                    color: Theme.primaryText
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    font.letterSpacing: 0.8
                }

                Text {
                    text: "Latest " + chart.series.length + " samples"
                    color: Theme.secondaryText
                    font.pixelSize: 12
                }
            }

            Item { Layout.fillWidth: true }

            Rectangle {
                Layout.preferredWidth: 10
                Layout.preferredHeight: 10
                radius: 5
                visible: chart.ruleEnabled
                color: Theme.warning
            }

            Text {
                visible: chart.ruleEnabled
                text: "Threshold"
                color: Theme.secondaryText
                font.pixelSize: 12
            }

            Rectangle {
                Layout.preferredWidth: 10
                Layout.preferredHeight: 10
                radius: 5
                color: Theme.cyan
            }

            Text {
                text: "Value"
                color: Theme.secondaryText
                font.pixelSize: 12
            }
        }

        Canvas {
            id: telemetryChart
            Layout.fillWidth: true
            Layout.fillHeight: true

            readonly property var values: chart.ruleEnabled ? chart.series.concat([chart.threshold]) : chart.series
            readonly property real low: values.length ? Math.min(...values) : 0
            readonly property real high: values.length ? Math.max(...values) : 1
            readonly property real padding: Math.max(0.1, (high - low) * 0.1)
            readonly property real chartMinimum: low - padding
            readonly property real chartMaximum: high + padding

            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()

            onPaint: {
                const ctx = getContext("2d")
                const values = chart.series
                const left = 58
                const right = width - 12
                const top = 10
                const bottom = height - 12
                const plotWidth = Math.max(1, right - left)
                const plotHeight = Math.max(1, bottom - top)

                ctx.clearRect(0, 0, width, height)
                ctx.lineWidth = 1
                ctx.font = "11px 'Segoe UI', sans-serif"

                for (let i = 0; i <= 4; ++i) {
                    const gridValue = chartMinimum + (chartMaximum - chartMinimum) * i / 4
                    const gridY = bottom - ((gridValue - chartMinimum)
                                        / (chartMaximum - chartMinimum)) * plotHeight
                    ctx.beginPath()
                    ctx.strokeStyle = Theme.chartGrid
                    ctx.moveTo(left, gridY)
                    ctx.lineTo(right, gridY)
                    ctx.stroke()

                    ctx.fillStyle = Theme.chartLabels
                    ctx.fillText(gridValue.toFixed(chartMaximum - chartMinimum < 2 ? 2 : 1), 8, gridY + 4)
                }

                if (chart.ruleEnabled) {
                    const thresholdY = bottom - ((chart.threshold - chartMinimum)
                                               / (chartMaximum - chartMinimum)) * plotHeight
                    ctx.beginPath()
                    ctx.strokeStyle = Theme.warning
                    ctx.lineWidth = 1.5
                    ctx.setLineDash([8, 5])
                    ctx.moveTo(left, thresholdY)
                    ctx.lineTo(right, thresholdY)
                    ctx.stroke()

                    ctx.setLineDash([])
                }
                if (values.length < 2)
                    return

                ctx.beginPath()
                ctx.strokeStyle = Theme.cyan
                ctx.lineWidth = 2.5

                for (let index = 0; index < values.length; ++index) {
                    const x = left + (index / Math.max(1, values.length - 1)) * plotWidth
                    const bounded = Math.max(chartMinimum,
                                             Math.min(chartMaximum, Number(values[index])))
                    const y = bottom - ((bounded - chartMinimum)
                                      / (chartMaximum - chartMinimum)) * plotHeight
                    if (index === 0)
                        ctx.moveTo(x, y)
                    else
                        ctx.lineTo(x, y)
                }

                ctx.stroke()
            }
        }
    }
}
