import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window
import Vapr.Core

// Lists the VPN profiles: choose the one in use, add, edit, remove
Window {
    id: window

    // Main window (opens the profile dialog)
    property var host: null

    // Opens the dialog for one profile (0 = new)
    function edit(id) {
        host.openWindow("vpnProfile", "VpnProfileDialog.qml", window, { profileId: id })
    }

    title: qsTr("VPN profiles")
    width: 620
    height: 440
    minimumWidth: 460
    minimumHeight: 300
    modality: Qt.ApplicationModal
    flags: Qt.Dialog | Qt.WindowTitleHint | Qt.WindowCloseButtonHint

    Material.theme: Settings.darkMode ? Material.Dark : Material.Light
    Material.accent: Material.Teal
    Material.primary: Material.Indigo
    color: Material.backgroundColor

    Shortcut { sequence: "Escape"; onActivated: window.close() }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            spacing: 12
            Layout.fillWidth: true
            Layout.margins: 12

            PushButton {
                text: qsTr("Add profile")
                highlighted: true
                onClicked: window.edit(0)
            }

            Label {
                text: Vpn.statusText
                textFormat: Text.PlainText
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
                opacity: 0.8
                Layout.fillWidth: true
            }
        }

        Label {
            visible: list.count === 0
            text: qsTr("There are no VPN profiles yet. Add one with the WireGuard configuration of your VPN provider, for example NordVPN, Proton VPN, Surfshark or Mullvad.")
            wrapMode: Text.WordWrap
            opacity: 0.6
            Layout.fillWidth: true
            Layout.margins: 20
        }

        ListView {
            id: list

            model: Vpn.profiles
            clip: true
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 12
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            delegate: ItemDelegate {
                id: row

                required property var modelData

                width: list.width - 14
                height: 54
                topPadding: 0
                bottomPadding: 0
                leftPadding: 4
                onClicked: Vpn.activeId = modelData.id
                onDoubleClicked: window.edit(modelData.id)

                contentItem: RowLayout {
                    spacing: 6

                    RadioButton {
                        checked: row.modelData.id === Vpn.activeId
                        autoExclusive: false
                        // The list decides what is checked, not the click
                        onClicked: {
                            Vpn.activeId = row.modelData.id
                            checked = Qt.binding(function() { return row.modelData.id === Vpn.activeId })
                        }
                    }

                    ColumnLayout {
                        spacing: 0
                        Layout.fillWidth: true

                        Label {
                            text: row.modelData.name
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font.weight: Font.DemiBold
                            Layout.fillWidth: true
                        }

                        Label {
                            text: row.modelData.provider + "  ·  " + row.modelData.server
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            opacity: 0.6
                            font.pixelSize: 12
                            Layout.fillWidth: true
                        }
                    }

                    IconButton {
                        text: "✎"
                        onClicked: window.edit(row.modelData.id)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Edit")
                    }

                    IconButton {
                        text: "✕"
                        onClicked: removeDialog.ask(row.modelData)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Remove")
                    }
                }
            }
        }

        Rectangle {
            height: 1
            color: Material.dividerColor
            Layout.fillWidth: true
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 12

            Label {
                text: qsTr("Profiles are kept on this computer, encrypted for your Windows account.")
                opacity: 0.6
                font.pixelSize: 12
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            PushButton {
                text: qsTr("Close")
                highlighted: true
                onClicked: window.close()
            }
        }
    }

    // Asks before a profile is removed: its key cannot be brought back
    Dialog {
        id: removeDialog

        // Profile to remove
        property int profileId: 0

        function ask(entry) {
            profileId = entry.id
            question.text = qsTr("Remove the profile \"%1\" and its key?").arg(entry.name)
            open()
        }

        anchors.centerIn: parent
        width: Math.min(420, window.width - 40)
        modal: true
        title: qsTr("Remove VPN profile")
        standardButtons: Dialog.Yes | Dialog.No
        onAboutToShow: {
            standardButton(Dialog.Yes).text = qsTr("Yes")
            standardButton(Dialog.No).text = qsTr("No")
        }

        Label {
            id: question

            width: parent.width
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
        }

        onAccepted: Vpn.removeProfile(profileId)
    }
}
