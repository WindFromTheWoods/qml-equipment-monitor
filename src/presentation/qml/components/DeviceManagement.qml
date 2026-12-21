pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.Basic
import QtQuick.Layouts

Popup {
    id: editor

    required property var manager
    required property var deviceModel
    property string originalId: ""
    property string savedName: ""
    property bool confirming: false
    property bool testing: false
    property string message: ""
    property bool success: false
    readonly property bool adding: originalId === ""
    readonly property bool mqtt: source.currentText === "MQTT"

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(900, parent.width - 40)
    height: Math.min(710, parent.height - 36)
    padding: 22
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    background: Rectangle {
        radius: Theme.panelRadius
        color: Theme.panelColor
        border.color: Theme.inputBorder
    }
    T.Overlay.modal: Rectangle { color: "#99040b16" }

    function resetTest(): void {
        if (testing)
            manager.cancelTest()
        testing = false
        message = ""
        success = false
    }

    function edit(uuid: string): void {
        resetTest()
        confirming = false
        const data = manager.draft(uuid)
        originalId = uuid
        savedName = data.name
        nameField.text = data.name
        category.text = data.category
        notes.text = data.description
        identity.text = data.uuid
        source.currentIndex = data.transport === "MQTT" ? 1 : 0
        active.checked = data.enabled
        host.text = data.host
        port.text = data.port
        username.text = data.username
        secret.clear()
        forget.checked = false
        form.contentItem.contentY = 0
        nameField.forceActiveFocus()
    }

    function fields(): var {
        return { uuid: identity.text, name: nameField.text, category: category.text,
                 description: notes.text, transport: source.currentText, enabled: active.checked,
                 host: host.text, port: port.text, username: username.text,
                 clearPassword: forget.checked }
    }

    function save(): void {
        resetTest()
        const error = manager.save(originalId, fields(), secret.text)
        if (error.length) {
            message = error
            return
        }
        const wasAdding = adding
        edit(identity.text.trim().replace(/[{}]/g, "").toLowerCase())
        if (wasAdding)
            devices.positionViewAtEnd()
        success = true
        message = "Device saved"
    }

    function remove(): void {
        const error = manager.remove(originalId)
        if (error.length) {
            message = error
            return
        }
        edit(deviceModel.currentDevice?.deviceId.toString() ?? "")
        success = true
        message = "Device removed. History retained."
    }

    onOpened: {
        edit(deviceModel.currentDevice?.deviceId.toString() ?? "")
        if (deviceModel.currentIndex >= 0)
            devices.positionViewAtIndex(deviceModel.currentIndex, ListView.Contain)
    }
    onClosed: {
        resetTest()
        secret.clear()
    }

    Connections {
        target: editor.manager
        function onTestFinished(ok: bool, result: string): void {
            editor.testing = false
            editor.success = ok
            editor.message = result
        }
    }

    component Caption: Text {
        color: Theme.secondaryText
        font.pixelSize: 13
        textFormat: Text.PlainText
    }

    component Field: TextField {
        id: field
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitWidth: 120
        implicitHeight: 37
        leftPadding: 11
        rightPadding: 11
        color: Theme.primaryText
        placeholderTextColor: Theme.secondaryText
        font.pixelSize: 14
        selectByMouse: true
        maximumLength: 255
        background: Rectangle {
            radius: 7
            color: field.readOnly ? Theme.disabledBackground : Theme.inputBackground
            border.color: field.activeFocus ? Theme.cyan : Theme.inputBorder
        }
        onTextEdited: editor.resetTest()
    }

    contentItem: ColumnLayout {
        spacing: 16
        RowLayout {
            spacing: 12
            Text {
                Layout.fillWidth: true
                text: "Device management"
                font.pixelSize: 21
                font.weight: Font.DemiBold
                color: Theme.primaryText
            }
            AppButton {
                objectName: "addDevice"
                text: "Add device"
                icon.source: "icons/plus.svg"
                Layout.preferredHeight: 36
                onClicked: editor.edit("")
            }
            AppButton {
                tone: AppButton.Quiet
                icon.source: "icons/close.svg"
                Accessible.name: "Close device management"
                horizontalPadding: 10
                Layout.preferredHeight: 36
                onClicked: editor.close()
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.panelBorder }
        RowLayout {
            Layout.fillHeight: true
            spacing: 18
            ColumnLayout {
                Layout.preferredWidth: 260
                Layout.minimumWidth: 236
                Layout.fillHeight: true
                spacing: 12
                Caption {
                    text: "DEVICES   " + devices.count
                    font.weight: Font.DemiBold
                    font.letterSpacing: 1
                }
                ListView {
                    id: devices
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 7
                    model: editor.deviceModel
                    ScrollBar.vertical: ScrollBar {}
                    Caption {
                        anchors.centerIn: parent
                        visible: devices.count === 0
                        text: "No devices yet"
                    }
                    delegate: Button {
                        id: row
                        required property int index
                        required property var deviceId
                        required property string deviceName
                        required property string transportType
                        required property string statusText
                        required property bool online
                        readonly property string uuid: deviceId.toString().replace(/[{}]/g, "")
                        readonly property bool selected: uuid === editor.originalId.replace(/[{}]/g, "")
                        objectName: "manageRow" + index
                        width: devices.width - 8
                        height: 66
                        padding: 12
                        Accessible.name: deviceName + ", " + statusText
                        onClicked: editor.edit(uuid)
                        background: Rectangle {
                            color: row.selected ? Theme.logoBackground : row.hovered ? Theme.offlineBackground : Theme.header
                            border.color: row.selected || row.visualFocus ? Theme.cyan : Theme.panelBorder
                            radius: Theme.controlRadius
                        }
                        contentItem: RowLayout {
                            spacing: 10
                            Rectangle {
                                implicitWidth: 9
                                implicitHeight: 9
                                radius: 5
                                color: row.online ? Theme.normal : row.statusText === "Error" ? Theme.danger
                                       : ["Connecting", "Stale", "Reconnecting"].includes(row.statusText)
                                         ? Theme.warning : Theme.secondaryText
                            }
                            ColumnLayout {
                                spacing: 4
                                Text {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    elide: Text.ElideRight
                                    textFormat: Text.PlainText
                                    text: row.deviceName
                                    font.pixelSize: 14
                                    font.weight: Font.DemiBold
                                    color: Theme.primaryText
                                }
                                Caption { text: row.transportType + "  ·  " + row.statusText }
                            }
                        }
                    }
                }
            }
            Rectangle { Layout.fillHeight: true; implicitWidth: 1; color: Theme.panelBorder }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 10
                RowLayout {
                    Text {
                        Layout.fillWidth: true
                        text: editor.confirming ? "Remove device?" : editor.adding ? "New device" : "Edit device"
                        font.pixelSize: 17
                        font.weight: Font.DemiBold
                        color: Theme.primaryText
                    }
                    Switch {
                        id: active
                        objectName: "deviceEnabled"
                        visible: !editor.confirming
                        text: checked ? "Enabled" : "Disabled"
                        palette.windowText: Theme.primaryText
                        palette.highlight: Theme.cyan
                        onToggled: editor.resetTest()
                    }
                }
                Text {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: editor.confirming
                    text: "Remove “" + editor.savedName + "” and its alarm rules? Monitoring will stop. Recorded measurements and alarm history will be kept."
                    textFormat: Text.PlainText
                    font.pixelSize: 15
                    color: Theme.primaryText
                    wrapMode: Text.Wrap
                }
                ScrollView {
                    id: form
                    visible: !editor.confirming
                    Layout.fillHeight: true
                    Layout.fillWidth: true
                    contentWidth: availableWidth
                    ScrollBar.vertical.policy: contentHeight > availableHeight ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded
                    clip: true
                    ColumnLayout {
                        width: form.availableWidth - 12
                        spacing: 6
                        RowLayout {
                            spacing: 12
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 300
                                Caption { text: "Device name" }
                                Field { id: nameField; objectName: "deviceNameField"; placeholderText: "e.g. Pump B-04" }
                            }
                            ColumnLayout {
                                Layout.preferredWidth: 170
                                Caption { text: "Equipment type" }
                                Field { id: category; objectName: "deviceCategory" }
                            }
                        }
                        Caption { text: "Description" }
                        Field { id: notes; objectName: "deviceDescription"; placeholderText: "Optional"; maximumLength: 1024 }
                        Caption { text: "Device UUID" + (editor.adding ? "  ·  generated or enter your own" : "  ·  read only") }
                        Field { id: identity; objectName: "deviceUuid"; readOnly: !editor.adding }
                        RowLayout {
                            Caption { text: "Transport" }
                            Item { Layout.fillWidth: true }
                            Caption {
                                visible: editor.mqtt && editor.manager.mqttAvailable
                                color: Theme.warning
                                text: "Unencrypted TCP  ·  Trusted networks only"
                            }
                        }
                        ComboBox {
                            id: source
                            objectName: "deviceTransport"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 37
                            model: ["Simulator", "MQTT"]
                            palette.buttonText: Theme.primaryText
                            palette.text: Theme.primaryText
                            palette.window: Theme.header
                            palette.base: Theme.header
                            palette.button: Theme.inputBackground
                            palette.highlight: Theme.logoBackground
                            palette.highlightedText: Theme.primaryText
                            background: Rectangle {
                                radius: 7
                                color: Theme.inputBackground
                                border.color: source.activeFocus ? Theme.cyan : Theme.inputBorder
                            }
                            onActivated: {
                                editor.resetTest()
                                if (secret)
                                    secret.clear()
                            }
                        }
                        Caption {
                            Layout.fillWidth: true
                            visible: !editor.mqtt || !editor.manager.mqttAvailable
                            wrapMode: Text.Wrap
                            color: editor.mqtt ? Theme.warning : Theme.secondaryText
                            text: editor.mqtt ? "MQTT is unavailable. Rebuild with EQUIPMENT_WITH_MQTT=ON."
                                              : "Generates local temperature samples every 500 ms."
                        }
                        RowLayout {
                            visible: editor.mqtt && editor.manager.mqttAvailable
                            spacing: 12
                            ColumnLayout {
                                Layout.fillWidth: true
                                Caption { text: "Broker host" }
                                Field {
                                    id: host
                                    objectName: "brokerHost"
                                    placeholderText: "localhost"
                                    onTextEdited: secret.clear()
                                }
                            }
                            ColumnLayout {
                                Layout.maximumWidth: 110
                                Caption { text: "Port" }
                                Field {
                                    id: port
                                    objectName: "brokerPort"
                                    maximumLength: 5
                                    validator: IntValidator { bottom: 1; top: 65535 }
                                    onTextEdited: secret.clear()
                                }
                            }
                        }
                        RowLayout {
                            visible: editor.mqtt && editor.manager.mqttAvailable
                            spacing: 12
                            ColumnLayout {
                                Layout.fillWidth: true
                                Caption { text: "Username" }
                                Field {
                                    id: username
                                    objectName: "brokerUsername"
                                    placeholderText: "Anonymous"
                                    onTextEdited: secret.clear()
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Caption { text: "Password  ·  session only" }
                                Field {
                                    id: secret
                                    objectName: "brokerPassword"
                                    echoMode: TextInput.Password
                                    enabled: !forget.checked
                                    placeholderText: editor.adding ? "Optional" : "Blank keeps current password"
                                    inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                                }
                            }
                        }
                        CheckBox {
                            id: forget
                            visible: editor.mqtt && !editor.adding && editor.manager.mqttAvailable
                            text: "Clear session password"
                            palette.windowText: Theme.primaryText
                            onToggled: {
                                secret.clear()
                                editor.resetTest()
                            }
                        }
                        Caption {
                            visible: editor.mqtt && editor.manager.mqttAvailable
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: "Re-enter passwords after restarting the application."
                        }
                    }
                }
                Caption {
                    objectName: "managementMessage"
                    Layout.fillWidth: true
                    visible: text.length > 0
                    wrapMode: Text.Wrap
                    text: editor.testing ? "Testing connection…" : editor.message
                    color: editor.testing ? Theme.secondaryText : editor.success ? Theme.normal : Theme.danger
                }
                RowLayout {
                    spacing: 8
                    AppButton {
                        objectName: "deleteDevice"
                        tone: AppButton.Stop
                        visible: !editor.adding && !editor.confirming
                        text: "Delete"
                        horizontalPadding: 12
                        onClicked: {
                            editor.resetTest()
                            editor.confirming = true
                        }
                    }
                    AppButton {
                        objectName: "testConnection"
                        visible: !editor.confirming
                        enabled: !editor.mqtt || editor.manager.mqttAvailable
                        text: editor.testing ? "Stop test" : "Test connection"
                        tone: AppButton.Outline
                        horizontalPadding: 12
                        onClicked: {
                            if (editor.testing) {
                                editor.resetTest()
                            } else {
                                editor.testing = true
                                editor.manager.testConnection(editor.fields(), secret.text)
                            }
                        }
                    }
                    Item { Layout.fillWidth: true }
                    AppButton {
                        objectName: "cancelDevice"
                        tone: AppButton.Quiet
                        text: "Cancel"
                        onClicked: {
                            if (editor.confirming) {
                                editor.confirming = false
                                editor.resetTest()
                            } else {
                                editor.close()
                            }
                        }
                    }
                    AppButton {
                        objectName: "saveDevice"
                        text: "Save device"
                        visible: !editor.confirming
                        enabled: !editor.testing && (!editor.mqtt || editor.manager.mqttAvailable)
                        onClicked: editor.save()
                    }
                    AppButton {
                        objectName: "confirmDelete"
                        text: "Delete device"
                        visible: editor.confirming
                        tone: AppButton.Stop
                        onClicked: editor.remove()
                    }
                }
            }
        }
    }
}
