pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import QtCore

AppButton {
    id: button
    required property var csv
    property string metric: ""
    readonly property bool telemetry: metric.length > 0
    Layout.preferredHeight: 34
    tone: AppButton.Outline
    font.pixelSize: 13
    horizontalPadding: 10
    text: "Export CSV"
    onClicked: {
        if (telemetry)
            options.popup()
        else if (csv.prepareAlarms())
            dialog.open()
    }

    Menu {
        id: options
        palette.window: Theme.header
        palette.windowText: Theme.primaryText
        palette.text: Theme.primaryText
        palette.highlight: Theme.logoBackground
        palette.highlightedText: Theme.primaryText
        MenuItem {
            objectName: "exportSelectedMetric"
            text: button.metric + " only"
            onTriggered: if (button.csv.prepareTelemetry(false)) dialog.open()
        }
        MenuItem {
            text: "All metrics"
            onTriggered: if (button.csv.prepareTelemetry(true)) dialog.open()
        }
    }
    FileDialog {
        id: dialog
        title: button.telemetry ? "Export telemetry" : "Export alarm history"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "csv"
        nameFilters: ["CSV files (*.csv)"]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: button.csv.save(selectedFile)
        onRejected: button.csv.cancel()
    }
}
