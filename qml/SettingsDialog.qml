import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window
import Vapr.Core

// Settings window. Values are stored in HKCU\Software\Vapr\Vapr and every
// change is applied to the background functionality immediately.
Window {
    id: dialog

    // Main window (opens the VPN profiles)
    property var host: null

    title: qsTr("Settings")
    width: 560
    height: 600
    minimumWidth: 460
    minimumHeight: 380
    modality: Qt.ApplicationModal
    flags: Qt.Dialog | Qt.WindowTitleHint | Qt.WindowCloseButtonHint

    Material.theme: Settings.darkMode ? Material.Dark : Material.Light
    Material.accent: Material.Teal
    Material.primary: Material.Indigo
    color: Material.backgroundColor

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ScrollView {
            id: scroll

            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            // The scroll bar gets its own lane on the right (its width plus a gap),
            // so it never lies over the switches, drop boxes or fields
            rightPadding: ScrollBar.vertical.width + 12
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical.policy: ScrollBar.AlwaysOn
            ScrollBar.vertical.interactive: true

            ColumnLayout {
                // Content fills the space left of the scroll bar lane
                width: scroll.availableWidth - 20
                x: 20
                spacing: 6

                Item { height: 12; Layout.fillWidth: true }

                Label {
                    text: qsTr("Appearance")
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    color: Material.accentColor
                }

                Label { text: qsTr("Language") }

                ComboBox {
                    model: Language.names
                    currentIndex: Language.current
                    onActivated: function(index) { Language.current = index }
                    Layout.fillWidth: true
                }

                RowLayout {
                    Layout.fillWidth: true

                    Label {
                        text: qsTr("Dark mode")
                        Layout.fillWidth: true
                    }

                    Switch {
                        checked: Settings.darkMode
                        onToggled: Settings.darkMode = checked
                    }
                }

                MenuSeparator { Layout.fillWidth: true }

                Label {
                    text: qsTr("Network")
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    color: Material.accentColor
                }

                Label {
                    text: qsTr("Route")
                    Layout.topMargin: 6
                }

                ComboBox {
                    model: Settings.routeNames
                    currentIndex: Settings.route
                    onActivated: function(index) { Settings.route = index }
                    Layout.fillWidth: true
                }

                Label {
                    text: qsTr("With a Tor route, Tor must be running (start Tor Browser or the Tor service first). Host names are resolved by Tor.")
                    visible: Settings.route === 1 || Settings.route === 2
                    wrapMode: Text.WordWrap
                    opacity: 0.7
                    font.pixelSize: 12
                    Layout.fillWidth: true
                }

                ColumnLayout {
                    visible: Settings.route === 4
                    spacing: 4
                    Layout.fillWidth: true

                    RowLayout {
                        spacing: 8
                        Layout.fillWidth: true

                        ComboBox {
                            id: profileBox

                            model: Vpn.profiles
                            textRole: "name"
                            valueRole: "id"
                            enabled: count > 0
                            displayText: currentIndex < 0 ? (count > 0 ? qsTr("Choose a profile") : qsTr("No profiles yet")) : currentText
                            onActivated: Vpn.activeId = currentValue
                            Layout.fillWidth: true

                            // The list is rebuilt by every change, so the selection is put back
                            function select() { currentIndex = indexOfValue(Vpn.activeId) }

                            Component.onCompleted: select()
                            onModelChanged: Qt.callLater(select)

                            Connections {
                                target: Vpn
                                function onProfilesChanged() { Qt.callLater(profileBox.select) }
                            }
                        }

                        PushButton {
                            text: qsTr("VPN profiles...")
                            onClicked: dialog.host.openWindow("vpn", "VpnWindow.qml", dialog, { host: dialog.host })
                        }
                    }

                    Label {
                        text: Vpn.statusText
                        textFormat: Text.PlainText
                        color: Vpn.connected ? Material.accentColor : Material.foreground
                        wrapMode: Text.WordWrap
                        font.pixelSize: 12
                        Layout.fillWidth: true
                    }

                    Label {
                        text: qsTr("Only Vapr uses this VPN, other programs do not. Without the VPN nothing connects: Vapr never falls back to a direct connection.")
                        wrapMode: Text.WordWrap
                        opacity: 0.7
                        font.pixelSize: 12
                        Layout.fillWidth: true
                    }
                }

                RowLayout {
                    visible: Settings.route === 3
                    spacing: 8
                    Layout.fillWidth: true

                    TextField {
                        text: Settings.socksHost
                        placeholderText: qsTr("SOCKS5 host")
                        selectByMouse: true
                        Layout.fillWidth: true
                        onEditingFinished: Settings.socksHost = text
                    }

                    SpinBox {
                        from: 1
                        to: 65535
                        editable: true
                        value: Settings.socksPort
                        textFromValue: function(value) { return value.toString() }
                        valueFromText: function(text) { return parseInt(text) }
                        onValueModified: Settings.socksPort = value
                    }
                }

                Label {
                    text: qsTr("DNS over HTTPS resolver")
                    Layout.topMargin: 6
                }

                ComboBox {
                    model: Settings.dohProviderNames
                    currentIndex: Settings.dohProvider
                    // The VPN route uses it to find the VPN server
                    enabled: Settings.route === 0 || Settings.route === 4
                    onActivated: function(index) { Settings.dohProvider = index }
                    Layout.fillWidth: true
                }

                Label {
                    text: qsTr("Host names are never given to the Windows resolver, so your network cannot see which sites you visit.")
                    wrapMode: Text.WordWrap
                    opacity: 0.7
                    font.pixelSize: 12
                    Layout.fillWidth: true
                }

                MenuSeparator { Layout.fillWidth: true }

                Label {
                    text: qsTr("Security")
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    color: Material.accentColor
                }

                RowLayout {
                    Layout.fillWidth: true

                    ColumnLayout {
                        spacing: 0
                        Layout.fillWidth: true

                        Label { text: qsTr("Strict TLS 1.3 only") }

                        Label {
                            text: qsTr("Off by default: TLS 1.2 or newer is accepted. Turn on to refuse sites that only speak TLS 1.2. Applies to new connections.")
                            wrapMode: Text.WordWrap
                            opacity: 0.7
                            font.pixelSize: 12
                            Layout.fillWidth: true
                        }
                    }

                    Switch {
                        checked: Settings.strictTls13
                        onToggled: Settings.strictTls13 = checked
                    }
                }

                RowLayout {
                    Layout.fillWidth: true

                    ColumnLayout {
                        spacing: 0
                        Layout.fillWidth: true

                        Label { text: qsTr("Block all cookies") }

                        Label {
                            text: qsTr("Off by default: a site may keep its own cookies in memory while a tab shows it. Turn on to refuse every cookie, also of trusted sites. Signing in and shopping carts stop working, and some sites may not open.")
                            wrapMode: Text.WordWrap
                            opacity: 0.7
                            font.pixelSize: 12
                            Layout.fillWidth: true
                        }
                    }

                    Switch {
                        checked: Settings.blockAllCookies
                        onToggled: Settings.blockAllCookies = checked
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    // Without cookies there are no decoys: the trackers are blocked
                    enabled: !Settings.blockAllCookies

                    ColumnLayout {
                        spacing: 0
                        Layout.fillWidth: true

                        Label { text: qsTr("Decoy cookies for analytics trackers") }

                        Label {
                            text: qsTr("On: analytics trackers load, but only ever receive fresh random decoy cookies. Off, or when all cookies are blocked: they are blocked.")
                            wrapMode: Text.WordWrap
                            opacity: 0.7
                            font.pixelSize: 12
                            Layout.fillWidth: true
                        }
                    }

                    Switch {
                        checked: Settings.decoyCookies
                        onToggled: Settings.decoyCookies = checked
                    }
                }

                Item { height: 16; Layout.fillWidth: true }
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

            Item { Layout.fillWidth: true }

            PushButton {
                text: qsTr("Close")
                highlighted: true
                onClicked: dialog.close()
            }
        }
    }
}
