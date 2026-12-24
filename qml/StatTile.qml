import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Counter tile of the network interceptor
Pane {
    id: tile

    property int value: 0
    property string label
    property color accent: Material.accent

    Material.elevation: 1
    Material.roundedScale: Material.SmallScale
    padding: 12
    implicitHeight: 76

    Rectangle {
        width: 4
        radius: 2
        color: tile.accent
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        spacing: 0

        Label {
            text: tile.value.toLocaleString(Qt.locale(), "f", 0)
            font.pixelSize: 24
            font.weight: Font.DemiBold
            color: tile.accent
        }

        Label {
            text: tile.label
            font.pixelSize: 12
            opacity: 0.75
            elide: Text.ElideRight
            Layout.fillWidth: true
        }
    }
}
