import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window
import Vapr.Core

// Help window: header, contents list (one entry per <h2>), the sections as
// cards and a Close button. The help text is built into Vapr (help.html).
Window {
    id: dialog

    readonly property bool dark: Settings.darkMode
    // Theme colours for the {{name}} placeholders of help.html
    readonly property var colors: ({
        accent: dark ? "#80cbc4" : "#00796b",
        text: dark ? "#e8eaed" : "#1f2328",
        muted: dark ? "#a8adb4" : "#5f6670",
        code: dark ? "#2b3138" : "#eef1f4",
        highlight: dark ? "#ffd54f" : "#8a5a00"
    })
    // Loaded again when the language changes
    readonly property var sections: Language.code.length > 0 ? Help.sections(colors) : []

    // Colours of the styled blocks
    function calloutColor(variant) {
        if (variant === "tip") return dark ? "#4fc3f7" : "#0277bd"
        if (variant === "ok") return dark ? "#81c784" : "#2e7d32"
        return dark ? "#ffb74d" : "#e65100"
    }

    function calloutLabel(variant) {
        if (variant === "tip") return qsTr("Tip")
        if (variant === "ok") return qsTr("Good to know")
        return qsTr("Note")
    }

    function trustColor(level) {
        if (level === "high") return dark ? "#81c784" : "#2e7d32"
        if (level === "low") return dark ? "#ef9a9a" : "#c62828"
        return dark ? "#ffb74d" : "#e65100"
    }

    function trustLabel(level) {
        if (level === "high") return qsTr("HIGH")
        if (level === "low") return qsTr("LOW")
        return qsTr("MEDIUM")
    }

    title: qsTr("Vapr Help")
    width: Math.round(Math.min(Screen.width * 0.62, 1100))
    height: Math.round(Screen.height * 0.72)
    minimumWidth: 720
    minimumHeight: 480
    modality: Qt.ApplicationModal
    flags: Qt.Dialog | Qt.WindowTitleHint | Qt.WindowCloseButtonHint | Qt.WindowMaximizeButtonHint

    Material.theme: dark ? Material.Dark : Material.Light
    Material.accent: Material.Teal
    color: Material.backgroundColor

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Header
        Pane {
            Layout.fillWidth: true
            padding: 16
            Material.elevation: 2
            Material.background: dialog.dark ? "#26304d" : "#3949ab"

            RowLayout {
                anchors.fill: parent
                spacing: 14

                Image {
                    source: "qrc:/qt/qml/Vapr/resources/icons/vapr.svg"
                    sourceSize: Qt.size(44, 44)
                }

                ColumnLayout {
                    spacing: 0
                    Layout.fillWidth: true

                    Label {
                        text: qsTr("Vapr Help")
                        color: "white"
                        font.pixelSize: 22
                        font.weight: Font.DemiBold
                        Layout.fillWidth: true
                    }

                    Label {
                        text: AppInfo.fullTitle
                        color: "white"
                        opacity: 0.8
                        Layout.fillWidth: true
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // Contents
            ListView {
                id: contents
                Layout.preferredWidth: 230
                Layout.fillHeight: true
                Layout.topMargin: 12
                clip: true
                model: dialog.sections
                currentIndex: sectionView.indexAt(40, sectionView.contentY + 40) >= 0
                              ? sectionView.indexAt(40, sectionView.contentY + 40) : 0
                ScrollBar.vertical: ScrollBar {}

                delegate: ItemDelegate {
                    required property var modelData
                    required property int index

                    width: ListView.view.width
                    text: modelData.title
                    highlighted: ListView.isCurrentItem
                    font.weight: ListView.isCurrentItem ? Font.DemiBold : Font.Normal
                    onClicked: sectionView.positionViewAtIndex(index, ListView.Beginning)
                }
            }

            Rectangle {
                width: 1
                color: Material.dividerColor
                Layout.fillHeight: true
            }

            // Sections as cards
            ListView {
                id: sectionView
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 16
                topMargin: 16
                bottomMargin: 16
                model: dialog.sections
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AlwaysOn }

                delegate: Pane {
                    id: sectionCard

                    required property var modelData

                    x: 16
                    width: ListView.view.width - 46
                    padding: 20
                    Material.elevation: 2
                    Material.roundedScale: Material.MediumScale

                    Column {
                        id: blocksColumn
                        width: parent.width
                        spacing: 12

                        Label {
                            text: sectionCard.modelData.title
                            font.pixelSize: 20
                            font.weight: Font.DemiBold
                            color: Material.accentColor
                            width: parent.width
                            wrapMode: Text.WordWrap
                        }

                        Repeater {
                            model: sectionCard.modelData.blocks

                            delegate: Loader {
                                required property var modelData

                                width: blocksColumn.width
                                sourceComponent: modelData.type === "callout" ? calloutBlock
                                               : modelData.type === "cards" ? cardsBlock
                                               : modelData.type === "defs" ? defsBlock
                                               : modelData.type === "trust" ? trustBlock
                                               : htmlBlock
                                onLoaded: item.block = modelData
                            }
                        }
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

            Item { Layout.fillWidth: true }

            PushButton {
                text: qsTr("Close")
                highlighted: true
                onClicked: dialog.close()
            }
        }
    }

    // Ordinary HTML as rich text
    Component {
        id: htmlBlock

        Text {
            property var block: null

            text: block ? block.html : ""
            textFormat: Text.RichText
            wrapMode: Text.WordWrap
            color: dialog.colors.text
            font.pixelSize: 14
            lineHeight: 1.15
        }
    }

    // <div class="callout tip|note|ok">: coloured box
    Component {
        id: calloutBlock

        Rectangle {
            property var block: null
            readonly property color tone: dialog.calloutColor(block ? block.variant : "")

            implicitHeight: calloutText.implicitHeight + 24
            radius: 8
            color: Qt.rgba(tone.r, tone.g, tone.b, 0.12)

            Rectangle {
                width: 4
                radius: 2
                color: parent.tone
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
            }

            Text {
                id: calloutText
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 18
                anchors.rightMargin: 14
                text: block ? "<b style=\"color:" + parent.tone + "\">" + dialog.calloutLabel(block.variant) + ":</b> " + block.html : ""
                textFormat: Text.RichText
                wrapMode: Text.WordWrap
                color: dialog.colors.text
                font.pixelSize: 14
            }
        }
    }

    // <div class="cards">: tiles
    Component {
        id: cardsBlock

        Flow {
            id: flow

            property var block: null
            readonly property int columns: width > 640 ? 3 : 2

            spacing: 10

            Repeater {
                model: flow.block ? flow.block.items : []

                delegate: Rectangle {
                    required property var modelData

                    width: Math.floor((flow.width - flow.spacing * (flow.columns - 1)) / flow.columns) - 1
                    height: tileColumn.implicitHeight + 24
                    radius: 10
                    color: dialog.colors.code
                    border.color: Qt.rgba(0.5, 0.5, 0.5, 0.25)

                    Column {
                        id: tileColumn
                        x: 12
                        y: 12
                        width: parent.width - 24
                        spacing: 4

                        Text {
                            text: modelData.title
                            width: parent.width
                            wrapMode: Text.WordWrap
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                            color: dialog.colors.accent
                        }

                        Text {
                            text: modelData.html
                            width: parent.width
                            textFormat: Text.RichText
                            wrapMode: Text.WordWrap
                            font.pixelSize: 13
                            color: dialog.colors.text
                        }
                    }
                }
            }
        }
    }

    // <div class="defs">: striped term / definition rows
    Component {
        id: defsBlock

        Column {
            id: defs

            property var block: null

            Repeater {
                model: defs.block ? defs.block.items : []

                delegate: Rectangle {
                    required property var modelData
                    required property int index

                    width: defs.width
                    height: Math.max(termText.implicitHeight, defText.implicitHeight) + 16
                    color: index % 2 === 0 ? dialog.colors.code : "transparent"
                    radius: 4

                    Text {
                        id: termText
                        x: 10
                        y: 8
                        width: 170
                        text: modelData.term
                        wrapMode: Text.WordWrap
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        color: dialog.colors.text
                    }

                    Text {
                        id: defText
                        x: 190
                        y: 8
                        width: parent.width - 200
                        text: modelData.html
                        textFormat: Text.RichText
                        wrapMode: Text.WordWrap
                        font.pixelSize: 13
                        color: dialog.colors.text
                    }
                }
            }
        }
    }

    // <div class="trust" level="high|medium|low">: trust badge with text
    Component {
        id: trustBlock

        Item {
            property var block: null
            readonly property color tone: dialog.trustColor(block ? block.level : "")

            implicitHeight: Math.max(badge.height, trustText.implicitHeight)

            Rectangle {
                id: badge
                width: 86
                height: 26
                radius: 13
                color: parent.tone

                Text {
                    anchors.centerIn: parent
                    text: parent.parent.block ? dialog.trustLabel(parent.parent.block.level) : ""
                    width: Math.min(implicitWidth, parent.width - 8)
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 7
                    color: dialog.dark ? "#1b1b1b" : "white"
                    font.pixelSize: 11
                    font.weight: Font.Bold
                    font.letterSpacing: 1
                }
            }

            Text {
                id: trustText
                anchors.left: badge.right
                anchors.right: parent.right
                anchors.leftMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                text: parent.block ? parent.block.html : ""
                textFormat: Text.RichText
                wrapMode: Text.WordWrap
                font.pixelSize: 14
                color: dialog.colors.text
            }
        }
    }
}
