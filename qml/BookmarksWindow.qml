import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window
import Vapr.Core

// Organizes the bookmarks: open, add, edit, move, remove, folders
Window {
    id: organizer

    // Main window (opens the edit dialog)
    property var host: null

    // Opens the dialog for one entry (0 = new)
    function edit(id, folder) {
        host.openWindow("bookmark", "BookmarkDialog.qml", organizer, { entryId: id, folder: folder })
    }

    // Moves an entry; the list is rebuilt by the change, so its scroll position is put back
    function moveEntry(id, up) {
        var y = list.contentY
        Bookmarks.move(id, up)
        list.forceLayout()
        list.contentY = Math.max(0, Math.min(y, list.contentHeight - list.height))
    }

    title: qsTr("Bookmarks")
    width: 760
    height: 560
    minimumWidth: 560
    minimumHeight: 320
    flags: Qt.Dialog | Qt.WindowTitleHint | Qt.WindowCloseButtonHint

    Material.theme: Settings.darkMode ? Material.Dark : Material.Light
    Material.accent: Material.Teal
    Material.primary: Material.Indigo
    color: Material.backgroundColor

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            spacing: 8
            Layout.fillWidth: true
            Layout.margins: 12

            PushButton {
                text: qsTr("Add bookmark")
                highlighted: true
                onClicked: organizer.edit(0, false)
            }

            PushButton {
                text: qsTr("New folder")
                onClicked: organizer.edit(0, true)
            }

            Item { Layout.fillWidth: true }

            CheckBox {
                text: qsTr("Show bookmarks toolbar")
                checked: Bookmarks.toolbarVisible
                onToggled: Bookmarks.toolbarVisible = checked
            }
        }

        Label {
            visible: Bookmarks.count === 0
            text: qsTr("There are no bookmarks yet. Press the star next to the address bar (Ctrl+D) to add the page you are on.")
            wrapMode: Text.WordWrap
            opacity: 0.6
            Layout.fillWidth: true
            Layout.margins: 20
        }

        ListView {
            id: list

            model: Bookmarks.rows
            clip: true
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 12
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            delegate: ItemDelegate {
                id: row

                required property var modelData

                width: list.width - 14
                height: 46
                topPadding: 0
                bottomPadding: 0
                leftPadding: modelData.parentId ? 40 : 10
                onDoubleClicked: if (!modelData.folder) Engine.newSession(modelData.url)

                contentItem: RowLayout {
                    spacing: 6

                    Label {
                        text: row.modelData.folder ? "📁" : "★"
                        color: Material.accentColor
                        Layout.preferredWidth: 22
                    }

                    // Titles come from web pages: always shown as plain text
                    Label {
                        text: row.modelData.title
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        font.weight: row.modelData.folder ? Font.DemiBold : Font.Normal
                        Layout.fillWidth: true
                        Layout.preferredWidth: 3
                    }

                    Label {
                        text: row.modelData.folder ? qsTr("Bookmarks: %1").arg(row.modelData.children) : row.modelData.url
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        opacity: 0.6
                        font.pixelSize: 12
                        Layout.fillWidth: true
                        Layout.preferredWidth: 3
                    }

                    IconButton {
                        text: "↑"
                        enabled: !row.modelData.first
                        onClicked: organizer.moveEntry(row.modelData.id, true)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Move up")
                    }

                    IconButton {
                        text: "↓"
                        enabled: !row.modelData.last
                        onClicked: organizer.moveEntry(row.modelData.id, false)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Move down")
                    }

                    IconButton {
                        text: "✎"
                        onClicked: organizer.edit(row.modelData.id, row.modelData.folder)
                        ToolTip.visible: hovered
                        ToolTip.text: row.modelData.folder ? qsTr("Rename") : qsTr("Edit or move to a folder")
                    }

                    IconButton {
                        text: "✕"
                        onClicked: {
                            if (row.modelData.folder && row.modelData.children > 0)
                                removeDialog.ask(row.modelData)
                            else
                                Bookmarks.remove(row.modelData.id)
                        }
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Remove")
                    }
                }
            }
        }

        Rectangle {
            height: 1
            color: Material.dividerColor
            Layout.fillWidth: true
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 12

            Label {
                text: qsTr("Bookmarks are kept on this computer, encrypted for your Windows account.")
                opacity: 0.6
                font.pixelSize: 12
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            PushButton {
                text: qsTr("Close")
                highlighted: true
                onClicked: organizer.close()
            }
        }
    }

    // Asks before a folder is removed together with its bookmarks
    Dialog {
        id: removeDialog

        // Folder to remove
        property int folderId: 0
        // Number of bookmarks in it
        property int children: 0

        function ask(entry) {
            folderId = entry.id
            children = entry.children
            open()
        }

        anchors.centerIn: parent
        modal: true
        title: qsTr("Remove folder")
        standardButtons: Dialog.Yes | Dialog.No
        onAboutToShow: {
            standardButton(Dialog.Yes).text = qsTr("Yes")
            standardButton(Dialog.No).text = qsTr("No")
        }

        Label {
            text: qsTr("Remove this folder and the bookmarks in it (%1)?").arg(removeDialog.children)
        }

        onAccepted: Bookmarks.remove(folderId)
    }
}
