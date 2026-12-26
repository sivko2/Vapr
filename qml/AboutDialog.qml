import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window
import Vapr.Core

// About dialog: product, version, copyright, Qt and engine credits
Window {
    id: dialog

    title: AppInfo.fullTitle
    width: 480
    height: 470
    minimumWidth: 480
    minimumHeight: 470
    maximumWidth: 480
    maximumHeight: 470
    modality: Qt.ApplicationModal
    flags: Qt.Dialog | Qt.WindowTitleHint | Qt.WindowCloseButtonHint

    Material.theme: Settings.darkMode ? Material.Dark : Material.Light
    Material.accent: Material.Teal
    color: Material.backgroundColor

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 24
        spacing: 8

        Image {
            source: "qrc:/qt/qml/Vapr/resources/icons/vapr.svg"
            sourceSize: Qt.size(96, 96)
            Layout.alignment: Qt.AlignHCenter
        }

        Label {
            text: AppInfo.productName
            font.pixelSize: 22
            font.weight: Font.DemiBold
            Layout.alignment: Qt.AlignHCenter
        }

        Label {
            text: qsTr("Version %1").arg(AppInfo.version)
            opacity: 0.75
            Layout.alignment: Qt.AlignHCenter
        }

        Label {
            text: AppInfo.tagline
            font.italic: true
            opacity: 0.85
            Layout.alignment: Qt.AlignHCenter
        }

        Label {
            text: qsTr("A zero-trace browser")
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            Layout.fillWidth: true
            Layout.topMargin: 6
        }

        Label {
            text: qsTr("Built with Qt %1 (C++ and QML)\nWeb engine: %2 (Servo, Rust; embedded through vapr_servo).").arg(AppInfo.qtVersion).arg(Engine.engineName)
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            opacity: 0.75
            font.pixelSize: 10
            Layout.fillWidth: true
        }

        Item { Layout.fillHeight: true }

        RowLayout {
            spacing: 8
            Layout.alignment: Qt.AlignHCenter
            Layout.fillWidth: true
            Layout.maximumWidth: implicitWidth

            Image {
                source: "qrc:/qt/qml/Vapr/resources/images/pronic_apps_logo.png"
                sourceSize.height: 48
                Layout.preferredHeight: 24
                Layout.preferredWidth: 24 * implicitWidth / Math.max(1, implicitHeight)
                fillMode: Image.PreserveAspectFit
                mipmap: true
            }

            Label {
                text: AppInfo.copyright
                font.pixelSize: 10
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
        }

        PushButton {
            text: qsTr("OK")
            highlighted: true
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 8
            onClicked: dialog.close()
        }
    }
}
