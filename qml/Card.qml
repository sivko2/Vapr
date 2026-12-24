import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Elevated card with a title, optional subtitle, optional header controls and a body
Pane {
    id: card

    property string title
    property string subtitle
    default property alias content: body.data
    property alias headerExtras: extras.data

    Material.elevation: 2
    Material.roundedScale: Material.MediumScale
    padding: 16

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Label {
                    text: card.title
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }

                Label {
                    text: card.subtitle
                    visible: text.length > 0
                    opacity: 0.7
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
            }

            Row {
                id: extras
                spacing: 4
                Layout.alignment: Qt.AlignTop
            }
        }

        ColumnLayout {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8
        }
    }
}
