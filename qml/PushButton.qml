import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// Push button that visibly reacts to a click: it shrinks a little and is lit up,
// then fades back, so also a very short click can be seen
Button {
    id: control

    // Strength of the click effect (1 = pressed, 0 = none)
    property real flash: 0

    scale: 1 - 0.06 * flash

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

    // Light on coloured buttons, dark (or light in dark mode) on flat ones
    Rectangle {
        anchors.fill: parent
        anchors.topMargin: control.topInset
        anchors.bottomMargin: control.bottomInset
        radius: height / 2
        color: control.Material.foreground
        opacity: 0.3 * control.flash
        visible: opacity > 0
    }
}
