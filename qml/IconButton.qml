import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// Small button with an icon or a sign. It is lit up under the mouse, and a click
// lights it up strongly and shrinks it, then fades back, so also a very short
// click can be seen
ToolButton {
    id: control

    // Strength of the click effect (1 = pressed, 0 = none)
    property real flash: 0

    // Name for screen readers: a button with an icon has no text
    Accessible.name: text.length > 0 ? text : ToolTip.text
    scale: 1 - 0.15 * flash

    onDownChanged: {
        if (down) {
            fade.stop()
            flash = 1
        } else {
            fade.start()
        }
    }

    NumberAnimation {
        id: fade
        target: control
        property: "flash"
        to: 0
        duration: 300
        easing.type: Easing.OutQuad
    }

    background: Rectangle {
        implicitWidth: 48
        implicitHeight: 48
        radius: 8
        color: control.Material.foreground
        opacity: Math.max(control.hovered && control.enabled ? 0.15 : 0, 0.45 * control.flash)
    }
}
