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
                    enabled: Settings.route === 0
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
