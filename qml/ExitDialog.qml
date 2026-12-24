import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window
import Vapr.Core

// Yes / No question before Vapr exits
Window {
    id: dialog

    title: qsTr("Exit Vapr")
    width: 420
    height: 190
    minimumWidth: 420
    minimumHeight: 190
    maximumWidth: 420
    maximumHeight: 190
    modality: Qt.ApplicationModal
    flags: Qt.Dialog | Qt.WindowTitleHint | Qt.WindowCloseButtonHint

    Material.theme: Settings.darkMode ? Material.Dark : Material.Light
    Material.accent: Material.Teal
    color: Material.backgroundColor

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 10

        RowLayout {
            spacing: 14
            Layout.fillWidth: true

            Image {
                source: "qrc:/qt/qml/Vapr/resources/icons/vapr.svg"
                sourceSize: Qt.size(48, 48)
                Layout.alignment: Qt.AlignTop
            }

            ColumnLayout {
                spacing: 4
                Layout.fillWidth: true

                Label {
                    text: qsTr("Do you really want to exit Vapr?")
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }

                Label {
                    text: Engine.sessionCount > 0
                          ? qsTr("The private window and all its tabs will be closed and shredded.")
                          : qsTr("Everything disappears the moment you close it.")
                    wrapMode: Text.WordWrap
                    opacity: 0.8
                    Layout.fillWidth: true
                }
            }
        }

        Item { Layout.fillHeight: true }

        RowLayout {
            spacing: 8
            Layout.alignment: Qt.AlignRight

            PushButton {
                text: qsTr("Yes")
                highlighted: true
                onClicked: Qt.quit()
            }

            PushButton {
                text: qsTr("No")
                focus: true
                onClicked: dialog.close()
            }
        }
    }
}
