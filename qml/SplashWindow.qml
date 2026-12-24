import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Window
import Vapr.Core

// Intro shown for 2 seconds at start-up; afterwards Vapr hides in the system tray
Window {
    id: splash

    signal finished()

    width: 560
    height: 340
    x: Screen.virtualX + Math.round((Screen.width - width) / 2)
    y: Screen.virtualY + Math.round((Screen.height - height) / 2)
    flags: Qt.SplashScreen | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    color: "transparent"
    title: AppInfo.productName

    Item {
        id: content
        anchors.fill: parent
        opacity: 0

        Image {
            anchors.fill: parent
            source: "qrc:/qt/qml/Vapr/resources/images/splash.svg"
            sourceSize: Qt.size(splash.width, splash.height)
        }

        Column {
            x: 262
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: -6
            spacing: 4

            Text {
                text: AppInfo.name
                color: "white"
                font.pixelSize: 64
                font.weight: Font.Bold
                font.letterSpacing: 2
            }

            Text {
                text: qsTr("Private Browser")
                color: "#b8fff5"
                font.pixelSize: 20
            }

            Text {
                text: "v" + AppInfo.version
                color: "#e8ecf6"
                opacity: 0.7
                font.pixelSize: 13
            }

            Item { width: 1; height: 14 }

            Text {
                text: AppInfo.tagline
                color: "#e8ecf6"
                opacity: 0.85
                font.pixelSize: 13
                font.italic: true
                width: 270
                wrapMode: Text.WordWrap
            }
        }

        Row {
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 16
            spacing: 6

            Image {
                source: "qrc:/qt/qml/Vapr/resources/images/pronic_apps_logo.png"
                sourceSize.height: 36
                height: 18
                width: 18 * implicitWidth / Math.max(1, implicitHeight)
                fillMode: Image.PreserveAspectFit
                mipmap: true
                anchors.verticalCenter: parent.verticalCenter
            }

            Text {
                text: "Pronic Apps"
                color: "#e8ecf6"
                opacity: 0.75
                font.pixelSize: 11
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    SequentialAnimation {
        running: true

        NumberAnimation { target: content; property: "opacity"; from: 0; to: 1; duration: 250 }
        PauseAnimation { duration: 1500 }
        NumberAnimation { target: content; property: "opacity"; to: 0; duration: 250 }
        ScriptAction { script: splash.finished() }
    }
}
