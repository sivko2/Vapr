import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Menu item that shows its keyboard shortcut on the right
MenuItem {
    id: control

    // Shortcut shown to the user (the shortcut itself is set up elsewhere)
    property string keys: ""

    contentItem: RowLayout {
        spacing: 24
        opacity: control.enabled ? 1.0 : 0.4

        Label {
            text: control.text
            font: control.font
            elide: Text.ElideRight
            Layout.fillWidth: true
        }

        Label {
            text: control.keys
            visible: text.length > 0
            opacity: 0.6
            font.pixelSize: 12
        }
    }
}
