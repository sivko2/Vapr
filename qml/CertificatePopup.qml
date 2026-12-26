import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Vapr.Core

// Connection and certificate of the shown page (click on the padlock).
// Texts in a certificate come from outside: they are always shown as plain text.
Popup {
    id: popup

    // Details of the page (Engine.certificateOf)
    property var info: ({ available: false, host: "", certificates: [] })
    // Shown certificate of the chain (0 = the one of the site)
    property int selected: 0
    readonly property var certificate: info.available && selected < info.certificates.length ? info.certificates[selected] : null

    // Opens the details of a page
    function show(url) {
        info = Engine.certificateOf(url)
        selected = 0
        open()
    }

    popupType: Popup.Window
    width: 500
    padding: 18
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    // One line of the details; the value can be selected and copied
    component Detail: RowLayout {
        id: detail

        property string name: ""
        property string value: ""

        visible: value.length > 0
        spacing: 12
        Layout.fillWidth: true

        Label {
            text: detail.name
            opacity: 0.6
            font.pixelSize: 12
            wrapMode: Text.Wrap
            Layout.preferredWidth: 120
            Layout.alignment: Qt.AlignTop
        }

        TextEdit {
            text: detail.value
            textFormat: TextEdit.PlainText
            readOnly: true
            selectByMouse: true
            wrapMode: TextEdit.Wrap
            color: popup.Material.foreground
            selectionColor: popup.Material.accentColor
            font.pixelSize: 12
            Accessible.name: detail.name + ": " + detail.value
            Layout.fillWidth: true
        }
    }

    contentItem: ColumnLayout {
        spacing: 10

        RowLayout {
            spacing: 10
            Layout.fillWidth: true

            Label {
                text: popup.info.available ? "🔒" : "⚠"
                font.pixelSize: 24
            }

            ColumnLayout {
                spacing: 0
                Layout.fillWidth: true

                Label {
                    text: popup.info.host
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                }

                Label {
                    text: popup.info.available ? qsTr("The connection is secure and the certificate is valid.")
                                               : qsTr("There is no certificate for this page: it was not loaded from the site. Reload it to try again.")
                    wrapMode: Text.WordWrap
                    opacity: 0.8
                    Layout.fillWidth: true
                }
            }
        }

        MenuSeparator { visible: popup.info.available; padding: 0; Layout.fillWidth: true }

        ColumnLayout {
            visible: popup.info.available
            spacing: 4
            Layout.fillWidth: true

            Detail { name: qsTr("Protocol"); value: popup.info.protocol || "" }
            Detail { name: qsTr("Encryption"); value: popup.info.cipher || "" }
            Detail { name: qsTr("Key exchange"); value: popup.info.keyExchange || "" }
        }

        MenuSeparator { visible: popup.info.available; padding: 0; Layout.fillWidth: true }

        // Chain: the certificate of the site first, then the ones that vouch for it
        Label {
            visible: popup.info.available
            text: qsTr("Certificates (click one for its details)")
            font.weight: Font.DemiBold
        }

        Repeater {
            model: popup.info.certificates

            delegate: ItemDelegate {
                id: chainItem

                required property var modelData
                required property int index

                highlighted: index === popup.selected
                height: 30
                topPadding: 0
                bottomPadding: 0
                leftPadding: 8 + 14 * index
                Accessible.name: modelData.subject
                onClicked: popup.selected = index
                Layout.fillWidth: true
                Layout.preferredHeight: 30

                contentItem: Label {
                    text: (chainItem.index > 0 ? "↳ " : "") + chainItem.modelData.subject
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                    font.weight: chainItem.highlighted ? Font.DemiBold : Font.Normal
                }
            }
        }

        ScrollView {
            id: scroll

            visible: popup.certificate !== null
            contentWidth: availableWidth
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(details.implicitHeight, 300)

            ColumnLayout {
                id: details

                readonly property var shown: popup.certificate || ({})

                width: scroll.availableWidth - 14
                spacing: 4

                Detail { name: qsTr("Issued to"); value: details.shown.subject || "" }
                Detail { name: qsTr("Organization"); value: details.shown.organization || "" }
                Detail { name: qsTr("Issued by"); value: details.shown.issuer || "" }
                Detail { name: qsTr("Issuer organization"); value: details.shown.issuerOrganization || "" }
                Detail { name: qsTr("Valid from"); value: details.shown.validFrom || "" }
                Detail { name: qsTr("Valid until"); value: details.shown.validUntil || "" }
                Detail { name: qsTr("Public key"); value: details.shown.key || "" }
                Detail { name: qsTr("Serial number"); value: details.shown.serial || "" }
                Detail { name: qsTr("SHA-256 fingerprint"); value: details.shown.sha256 || "" }
                Detail { name: qsTr("Valid for"); value: details.shown.names || "" }
            }
        }

        RowLayout {
            Layout.fillWidth: true

            Item { Layout.fillWidth: true }

            PushButton {
                text: qsTr("Close")
                highlighted: true
                onClicked: popup.close()
            }
        }
    }
}
