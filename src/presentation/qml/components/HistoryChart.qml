pragma ComponentBehavior: Bound

import QtQuick

Item {
    id: chart
    required property var series
    required property double from
    required property double span
    required property real minimum
    required property real maximum
    required property real threshold
    required property bool ruleEnabled
    required property string unit
    signal zoomRequested(real factor, real anchor)
    signal panRequested(real fraction)

    readonly property real low: ruleEnabled ? Math.min(minimum, threshold) : minimum
    readonly property real high: ruleEnabled ? Math.max(maximum, threshold) : maximum
    readonly property real padding: Math.max(0.1, (high - low) * 0.12)
    readonly property real axisMin: low - padding
    readonly property real extent: high - low + 2 * padding
    readonly property string timeFormat: span >= 172800000 ? "dd MMM" : span >= 3600000
                                         ? "hh:mm" : span >= 5000 ? "hh:mm:ss" : "ss.zzz"
    readonly property int ticks: Math.max(3, Math.floor(plot.width / 96))

    function xFor(sample) {
        return (sample.timestamp.getTime() - from) / span * plot.width
    }
    function yFor(value) {
        return (1 - (value - axisMin) / extent) * plot.height
    }
    function nearest(x) {
        let left = 0
        let right = series.length - 1
        while (left < right) {
            const middle = Math.floor((left + right) / 2)
            if (xFor(series[middle]) < x)
                left = middle + 1
            else
                right = middle
        }
        if (left > 0 && x - xFor(series[left - 1]) < xFor(series[left]) - x)
            return left - 1
        return left
    }

    Item {
        id: plot
        anchors.fill: parent
        anchors.leftMargin: 74
        anchors.rightMargin: 30
        anchors.topMargin: 12
        anchors.bottomMargin: 30
        Repeater {
            model: chart.series.length ? 5 : 0
            delegate: Rectangle {
                id: gridLine
                required property int index
                y: Math.round(index * plot.height / 4)
                width: plot.width
                height: 1
                color: Theme.chartGrid
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.right: parent.left
                    anchors.rightMargin: 10
                    text: (chart.axisMin + chart.extent * (1 - gridLine.index / 4)).toFixed(chart.extent < 2 ? 2 : 1)
                          + " " + chart.unit
                    font.pixelSize: 11
                    color: Theme.secondaryText
                }
            }
        }
        Repeater {
            model: chart.ticks + 1
            delegate: Text {
                required property int index
                x: index * plot.width / chart.ticks - width / 2
                y: plot.height + 10
                text: Qt.formatDateTime(new Date(chart.from + chart.span * index / chart.ticks),
                                        chart.timeFormat)
                font.pixelSize: 11
                color: Theme.secondaryText
            }
        }

        Rectangle {
            visible: chart.ruleEnabled && chart.series.length > 0
            y: chart.yFor(chart.threshold) - 1
            width: parent.width
            height: 2
            color: Theme.warning
        }

        Item {
            anchors.fill: parent
            clip: true
            Canvas {
                id: curve
                width: plot.width
                height: plot.height
                x: mouse.pressed ? mouse.offset : 0
                property color stroke: Theme.cyan
                onStrokeChanged: requestPaint()
                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()
                Connections {
                    target: chart
                    function onSeriesChanged() { curve.requestPaint() }
                    function onAxisMinChanged() { curve.requestPaint() }
                    function onExtentChanged() { curve.requestPaint() }
                    function onSpanChanged() { curve.requestPaint() }
                    function onFromChanged() { curve.requestPaint() }
                }
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.clearRect(0, 0, width, height)
                    const samples = chart.series
                    if (!samples.length)
                        return
                    ctx.beginPath()
                    ctx.lineWidth = 2
                    ctx.lineJoin = "round"
                    ctx.strokeStyle = stroke
                    ctx.moveTo(chart.xFor(samples[0]), chart.yFor(samples[0].value))
                    for (let i = 1; i < samples.length; ++i)
                        ctx.lineTo(chart.xFor(samples[i]), chart.yFor(samples[i].value))
                    ctx.stroke()
                    if (samples.length < 60) {
                        ctx.fillStyle = stroke
                        for (const sample of samples) {
                            ctx.beginPath()
                            ctx.arc(chart.xFor(sample), chart.yFor(sample.value), 3, 0, Math.PI * 2)
                            ctx.fill()
                        }
                    }
                }
            }
        }

        MouseArea {
            id: mouse
            objectName: "historyPlot"
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.CrossCursor
            property real origin: 0
            property real offset: 0
            onPressed: event => {
                origin = event.x
                offset = 0
            }
            onPositionChanged: event => {
                if (pressed)
                    offset = Math.max(event.x - origin,
                                      (chart.from + chart.span - Date.now()) / chart.span * width)
            }
            onReleased: {
                if (Math.abs(offset) >= 2)
                    chart.panRequested(offset / width)
                offset = 0
            }
            onWheel: event => {
                if (event.angleDelta.y)
                    chart.zoomRequested(event.angleDelta.y > 0 ? 0.7 : 1 / 0.7, event.x / width)
            }
        }

        Item {
            id: cursor
            readonly property var point: mouse.containsMouse && !mouse.pressed && chart.series.length
                                         ? chart.series[chart.nearest(mouse.mouseX)] : null
            visible: !!point
            x: point ? chart.xFor(point) : 0
            height: plot.height
            Rectangle { width: 1; height: parent.height; color: Theme.secondaryText }
            Rectangle {
                width: 10; height: 10; radius: 5
                color: Theme.cyan
                border.color: Theme.panelColor
                border.width: 2
                x: -5
                y: parent.point ? chart.yFor(parent.point.value) - 5 : 0
            }
            Rectangle {
                x: parent.x + width + 10 > plot.width ? -width - 10 : 10
                y: 6
                width: valueLabel.implicitWidth + 22
                height: valueLabel.implicitHeight + 14
                color: Theme.header
                border.color: Theme.inputBorder
                radius: 7
                Text {
                    id: valueLabel
                    anchors.centerIn: parent
                    color: Theme.primaryText
                    font.pixelSize: 12
                    text: cursor.point ? Qt.formatDateTime(cursor.point.timestamp,
                        "dd MMM hh:mm:ss.zzz") + "   " + cursor.point.value.toFixed(2) + " " + chart.unit : ""
                }
            }
        }
    }
}
