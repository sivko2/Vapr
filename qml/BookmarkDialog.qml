import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window
import Vapr.Core

// Adds or edits one bookmark or bookmark folder
Window {
    id: dialog

    // Entry to edit (0 = add a new one)
    property int entryId: 0
    // True for a folder
    property bool folder: false
    // Title and address of a new bookmark
    property string initialTitle: ""
    property string initialUrl: ""
    // Places of the folder list (the last one adds a folder)
    readonly property var places: Bookmarks.folders.concat([{ id: -1, title: qsTr("New folder...") }])

    // Stores the entry and closes the window
    function save() {
        if (folder) {
            if (Bookmarks.saveFolder(entryId, titleField.text) === 0)
                errorLabel.text = qsTr("Enter a name for the folder.")
            else
                dialog.close()
            return
        }

        // The address is checked first, so a refused one does not leave an empty folder behind
        var place = folderBox.currentValue
        var error = Bookmarks.checkAddress(urlField.text)
        if (error.length === 0 && place === -1) {
            place = Bookmarks.saveFolder(0, newFolderField.text)
            if (place === 0)
                error = qsTr("Enter a name for the folder.")
        }
        if (error.length === 0)
            error = Bookmarks.saveBookmark(entryId, titleField.text, urlField.text, place)
        errorLabel.text = error
        if (error.length === 0)
            dialog.close()
    }

    title: folder ? (entryId ? qsTr("Rename folder") : qsTr("New folder"))
                  : (entryId ? qsTr("Edit bookmark") : qsTr("Add bookmark"))
    width: 460
    height: content.implicitHeight + 40
    minimumWidth: 380
    modality: Qt.ApplicationModal
    flags: Qt.Dialog | Qt.WindowTitleHint | Qt.WindowCloseButtonHint

    Material.theme: Settings.darkMode ? Material.Dark : Material.Light
    Material.accent: Material.Teal
    Material.primary: Material.Indigo
    color: Material.backgroundColor

    Component.onCompleted: {
        var entry = Bookmarks.entry(entryId)
        titleField.text = entryId ? entry.title : initialTitle
        if (!folder) {
            urlField.text = entryId ? entry.url : initialUrl
            folderBox.currentIndex = Math.max(0, folderBox.indexOfValue(entryId ? entry.parentId : 0))
        }
        titleField.forceActiveFocus()
        titleField.selectAll()
    }

    Shortcut { sequence: "Escape"; onActivated: dialog.close() }

    ColumnLayout {
        id: content

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 20
        spacing: 12

        TextField {
            id: titleField
            placeholderText: qsTr("Name")
            selectByMouse: true
            maximumLength: 200
            Layout.fillWidth: true
            onAccepted: dialog.save()
        }

        TextField {
            id: urlField
            visible: !dialog.folder
            placeholderText: qsTr("Address (https://)")
            selectByMouse: true
            Layout.fillWidth: true
            onAccepted: dialog.save()
        }

        ComboBox {
            id: folderBox
            visible: !dialog.folder
            textRole: "title"
            valueRole: "id"
            model: dialog.places
            popup.popupType: Popup.Window
            Layout.fillWidth: true
        }

        TextField {
            id: newFolderField
            visible: !dialog.folder && folderBox.currentValue === -1
            placeholderText: qsTr("Name of the new folder")
            selectByMouse: true
            maximumLength: 200
            Layout.fillWidth: true
            onAccepted: dialog.save()
        }

        Label {
            id: errorLabel
            visible: text.length > 0
            color: Settings.darkMode ? "#ef9a9a" : "#c62828"
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        RowLayout {
            spacing: 8
            Layout.fillWidth: true

            PushButton {
                visible: dialog.entryId !== 0 && !dialog.folder
                text: qsTr("Remove")
                flat: true
                Material.foreground: Settings.darkMode ? "#ef9a9a" : "#c62828"
                onClicked: {
                    Bookmarks.remove(dialog.entryId)
                    dialog.close()
                }
            }

            Item { Layout.fillWidth: true }

            PushButton {
                text: qsTr("Cancel")
                flat: true
                onClicked: dialog.close()
            }

            PushButton {
                text: qsTr("Save")
                highlighted: true
                onClicked: dialog.save()
            }
        }
    }
}
