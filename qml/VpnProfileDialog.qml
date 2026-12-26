import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Window
import Vapr.Core

// Adds or edits one VPN profile: provider with instructions, name and WireGuard configuration
Window {
    id: dialog

    // Profile to edit (0 = add a new one)
    property int profileId: 0
    // Chosen provider
    readonly property var provider: Vpn.providers[Math.max(0, providerBox.currentIndex)]

    // Takes over a configuration file
    function importFile(file) {
        var content = Vpn.readFile(file)
        if (content.error.length > 0) {
            errorLabel.text = content.error
            return
        }
        configField.text = content.text
        if (nameField.text.length === 0)
            nameField.text = content.name
        errorLabel.text = Vpn.check(content.text).error
        deleteHint.visible = errorLabel.text.length === 0
    }

    // Stores the profile and closes the window
    function save() {
        errorLabel.text = Vpn.saveProfile(profileId, nameField.text, providerBox.currentIndex, configField.text)
        if (errorLabel.text.length === 0)
            dialog.close()
    }

    title: profileId ? qsTr("Edit VPN profile") : qsTr("Add VPN profile")
    width: 620
    height: 680
    minimumWidth: 480
    minimumHeight: 520
    modality: Qt.ApplicationModal
    flags: Qt.Dialog | Qt.WindowTitleHint | Qt.WindowCloseButtonHint

    Material.theme: Settings.darkMode ? Material.Dark : Material.Light
    Material.accent: Material.Teal
    Material.primary: Material.Indigo
    color: Material.backgroundColor

    Component.onCompleted: {
        if (!profileId)
            return
        var entry = Vpn.profile(profileId)
        providerBox.currentIndex = entry.provider
        nameField.text = entry.name
        configField.text = entry.config
    }

    // The key does not stay in the text field
    onClosing: configField.clear()

    Shortcut { sequence: "Escape"; onActivated: dialog.close() }

    FileDialog {
        id: fileDialog

        title: qsTr("Import WireGuard configuration")
        nameFilters: [qsTr("WireGuard configuration (*.conf)"), qsTr("All files (*)")]
        onAccepted: dialog.importFile(selectedFile)
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 10

        Label { text: qsTr("VPN provider") }

        ComboBox {
            id: providerBox

            // Template that was filled in for the provider before
            property string filled: ""

            model: Vpn.providers
            textRole: "name"
            onActivated: {
                // Values the user typed stay, an untouched template follows the provider
                if (filled.length > 0 && configField.text === filled) {
                    filled = dialog.provider.template
                    configField.text = filled
                }
                errorLabel.text = ""
            }
            Layout.fillWidth: true
        }

        Label {
            text: dialog.provider.steps
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            font.pixelSize: 13
            Layout.fillWidth: true
        }

        // Shown as text: Vapr has no downloads, so the file comes from another browser
        RowLayout {
            visible: dialog.provider.address.length > 0
            spacing: 8
            Layout.fillWidth: true

            TextField {
                id: addressField

                text: dialog.provider.address
                readOnly: true
                selectByMouse: true
                font.pixelSize: 13
                Layout.fillWidth: true
            }

            PushButton {
                text: qsTr("Copy")
                flat: true
                onClicked: {
                    addressField.selectAll()
                    addressField.copy()
                    addressField.deselect()
                }
            }
        }

        Label {
            visible: dialog.provider.supported && dialog.provider.address.length > 0
            text: qsTr("Open the page in another browser: Vapr cannot download files.")
            wrapMode: Text.WordWrap
            opacity: 0.7
            font.pixelSize: 12
            Layout.fillWidth: true
        }

        TextField {
            id: nameField

            visible: dialog.provider.supported
            placeholderText: qsTr("Profile name (optional)")
            maximumLength: 80
            selectByMouse: true
            Layout.fillWidth: true
        }

        RowLayout {
            visible: dialog.provider.supported
            spacing: 8
            Layout.fillWidth: true

            PushButton {
                text: qsTr("Import file...")
                highlighted: true
                onClicked: fileDialog.open()
            }

            PushButton {
                text: qsTr("Fill in by hand")
                enabled: configField.text.length === 0
                onClicked: {
                    providerBox.filled = dialog.provider.template
                    configField.text = providerBox.filled
                }
            }

            Item { Layout.fillWidth: true }
        }

        ScrollView {
            visible: dialog.provider.supported
            Layout.fillWidth: true
            Layout.fillHeight: true

            TextArea {
                id: configField

                placeholderText: qsTr("WireGuard configuration (import a file or paste it here)")
                textFormat: TextEdit.PlainText
                font.family: "Consolas"
                font.pixelSize: 13
                selectByMouse: true
                wrapMode: TextEdit.NoWrap
                inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                onTextChanged: errorLabel.text = ""
            }
        }

        Item {
            visible: !dialog.provider.supported
            Layout.fillHeight: true
        }

        Label {
            id: deleteHint

            visible: false
            text: qsTr("The file holds your private key. Delete it from your computer after saving the profile.")
            wrapMode: Text.WordWrap
            font.pixelSize: 12
            opacity: 0.8
            Layout.fillWidth: true
        }

        Label {
            id: errorLabel

            visible: text.length > 0
            color: Settings.darkMode ? "#ef9a9a" : "#c62828"
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        RowLayout {
            spacing: 8
            Layout.fillWidth: true

            Item { Layout.fillWidth: true }

            PushButton {
                text: qsTr("Cancel")
                flat: true
                onClicked: dialog.close()
            }

            PushButton {
                text: qsTr("Save")
                highlighted: true
                enabled: dialog.provider.supported && configField.text.length > 0
                onClicked: dialog.save()
            }
        }
    }
}
