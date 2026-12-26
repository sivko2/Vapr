import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Vapr.Core

// One tab of a Vapr browser window: a Servo web view, letterboxed to a
// uniform size so the window size cannot be used to fingerprint the user.
// Servo draws into a native window over the page area, so everything shown
// above a page (dialogs, select lists) opens as a window of its own.
Item {
    id: tab

    // Address loaded when the tab opens ("" = start page)
    property string startUrl: ""
    // True when the tab shows a popup a page opened (Servo provides its web view)
    property bool popup: false

    readonly property alias view: view
    readonly property bool blank: !popup && (view.url.toString() === "" || view.url.toString() === "about:blank")
    readonly property string title: blank ? qsTr("New tab") : (view.title.length > 0 ? view.title : view.url.toString())
    readonly property bool secure: view.url.toString().startsWith("https://")

    // Letterboxing (Tor style): the page area grows in steps of 200 x 100 pixels
    readonly property int boxWidth: width >= 400 ? Math.floor(width / 200) * 200 : width
    readonly property int boxHeight: height >= 300 ? Math.floor(height / 100) * 100 : height

    // A page asked for a new tab or window (window.open, target="_blank"): set view.popupTarget in the handler
    signal openTabRequested()
    // A page entered or left full screen
    signal fullScreenToggled(bool on)
    // A browser shortcut was pressed while the page had the keyboard
    signal shortcutPressed(string sequence)

    Rectangle {
        anchors.fill: parent
        color: Settings.darkMode ? "#101317" : "#dfe3ea"
    }

    ServoView {
        id: view

        anchors.centerIn: parent
        width: tab.boxWidth
        height: tab.boxHeight
        visible: !tab.blank
        popup: tab.popup

        onPopupRequested: tab.openTabRequested()
        onFullScreenRequested: function(on) { tab.fullScreenToggled(on) }
        onShortcutPressed: function(sequence) { tab.shortcutPressed(sequence) }
        onCrashed: function(reason) { Engine.log("error", "", qsTr("A page stopped: %1").arg(reason)) }

        onDialogRequested: function(dialogId, kind, message, defaultText) {
            pageDialog.dialogId = dialogId
            pageDialog.kind = kind
            pageDialog.message = message
            promptField.text = defaultText
            pageDialog.open()
        }

        onSelectRequested: function(selectId, options, selected, x, y) {
            selectList.selectId = selectId
            selectList.options = options
            selectList.selected = selected
            selectList.x = view.x + x
            selectList.y = view.y + y
            selectList.answered = false
            selectList.open()
        }
    }

    // alert(), confirm() and prompt() of the page
    Dialog {
        id: pageDialog

        // Dialog number given by Servo
        property int dialogId: -1
        // 0 = alert, 1 = confirm, 2 = prompt
        property int kind: 0
        // Text of the page
        property string message: ""
        // True once answered (Servo is told exactly once)
        property bool answered: false

        popupType: Popup.Window
        modal: true
        anchors.centerIn: parent
        width: Math.min(tab.width - 40, 460)
        title: qsTr("%1 says").arg(tab.view.url.toString().split("/")[2] || qsTr("The page"))
        standardButtons: kind === 0 ? Dialog.Ok : (Dialog.Ok | Dialog.Cancel)
        onAboutToShow: {
            answered = false
            standardButton(Dialog.Ok).text = qsTr("OK")
            if (standardButton(Dialog.Cancel))
                standardButton(Dialog.Cancel).text = qsTr("Cancel")
        }

        ColumnLayout {
            width: parent.width
            spacing: 10

            Label {
                text: pageDialog.message
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                Layout.fillWidth: true
            }

            TextField {
                id: promptField
                visible: pageDialog.kind === 2
                selectByMouse: true
                Layout.fillWidth: true
                onAccepted: pageDialog.accept()
            }
        }

        onAccepted: {
            if (!answered) {
                answered = true
                tab.view.respondDialog(dialogId, true, promptField.text)
            }
        }
        onRejected: {
            if (!answered) {
                answered = true
                tab.view.respondDialog(dialogId, false, "")
            }
        }
        onClosed: {
            if (!answered) {
                answered = true
                tab.view.respondDialog(dialogId, false, "")
            }
        }
    }

    // The list of a <select> element
    Popup {
        id: selectList

        // List number given by Servo
        property int selectId: -1
        // One line per option ("-" first = disabled, "#" first = group label)
        property var options: []
        // Line of the selected option or -1
        property int selected: -1
        // True once answered (Servo is told exactly once)
        property bool answered: false

        function answer(index) {
            if (answered)
                return
            answered = true
            tab.view.respondSelect(selectId, index)
            close()
        }

        popupType: Popup.Window
        padding: 0
        width: Math.max(220, Math.min(420, tab.view.width - x))
        height: Math.min(optionList.contentHeight + 4, 360)

        onClosed: answer(-1)

        ListView {
            id: optionList

            anchors.fill: parent
            anchors.margins: 2
            clip: true
            model: selectList.options
            currentIndex: selectList.selected
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            delegate: ItemDelegate {
                required property string modelData
                required property int index

                readonly property bool group: modelData.startsWith("#")
                readonly property bool disabled: modelData.startsWith("-")

                width: optionList.width
                height: 30
                text: group || disabled ? modelData.substring(1) : modelData
                font.bold: group
                // Text of the page: never interpreted as HTML (an image in it would be loaded past the interceptor)
                contentItem: Label {
                    text: parent.text
                    textFormat: Text.PlainText
                    font: parent.font
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                    opacity: parent.enabled ? 1.0 : 0.5
                }
                enabled: !group && !disabled
                highlighted: index === selectList.selected
                leftPadding: group ? 8 : 18
                onClicked: selectList.answer(index)
            }
        }
    }

    // Start page of a new tab
    Pane {
        anchors.fill: parent
        visible: tab.blank
        Material.background: Settings.darkMode ? "#141a2e" : "#f4f6fb"

        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(parent.width - 48, 560)
            spacing: 14

            Image {
                source: "qrc:/qt/qml/Vapr/resources/icons/vapr.svg"
                sourceSize: Qt.size(96, 96)
                Layout.alignment: Qt.AlignHCenter
            }

            Label {
                text: qsTr("Private tab")
                font.pixelSize: 26
                font.weight: Font.DemiBold
                Layout.alignment: Qt.AlignHCenter
            }

            Label {
                text: qsTr("Nothing in this tab is stored unless you bookmark it. Cookies, cache and site data live in memory only and vanish when this window closes at the latest. Third-party cookies are always blocked.")
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
                opacity: 0.75
                Layout.fillWidth: true
            }

            Label {
                text: qsTr("Type an address or a search above. Only secure (HTTPS) sites open.")
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
                opacity: 0.55
                font.pixelSize: 12
                Layout.fillWidth: true
            }
        }
    }

    Component.onCompleted: {
        if (tab.startUrl.length > 0)
            view.url = tab.startUrl
    }
}
