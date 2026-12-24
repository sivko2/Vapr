import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window
import Vapr.Core

// The Vapr private browser window (only one exists) with Servo tabs. Nothing
// is stored except bookmarks; cookies live in memory until this window closes at the latest.
ApplicationWindow {
    id: browser

    // Session number of this window
    required property int sessionId
    // Main window (opens the bookmark windows)
    property var host: null
    // Bookmark of the shown page (0 = not bookmarked); reads the revision to follow changes
    readonly property int bookmarkId: Bookmarks.revision >= 0 && currentView && !currentTab.blank
                                      ? Bookmarks.idOf(currentView.url.toString()) : 0
    // Address of the first tab ("" = start page)
    property string initialUrl: ""
    // Open tabs (BrowserTab items), in strip order
    property var tabs: []
    // Index of the shown tab
    property int currentIndex: 0
    // Text field that gets the keyboard once the menu has closed
    property var pendingField: null
    // Last size of the window while it was neither maximized nor full screen
    property size normalSize: Qt.size(0, 0)
    // Size of the white back, forward and reload icons
    readonly property int navigationIconSize: 32
    // Maximized state before a page went full screen
    property bool wasMaximized: false
    // Maximized state to go back to from the task bar
    property bool restoreMaximized: false
    // True once the window has closed (the session is reported only once)
    property bool ended: false

    readonly property var currentTab: tabs.length > 0 && currentIndex < tabs.length ? tabs[currentIndex] : null
    readonly property var currentView: currentTab ? currentTab.view : null

    title: (currentTab ? currentTab.title + " - " : "") + AppInfo.name + qsTr(" private window")
    minimumWidth: 640
    minimumHeight: 480
    visible: false

    Material.theme: Settings.darkMode ? Material.Dark : Material.Light
    Material.accent: Material.Teal
    Material.primary: Material.Indigo

    // Opens a tab. A popup tab gets its web view from the page that opened it.
    function newTab(url, popup, background) {
        var tab = tabComponent.createObject(pages, { popup: popup === true, startUrl: url ? url : "" })
        var list = tabs.slice()
        list.push(tab)
        tabs = list
        if (!background)
            currentIndex = tabs.length - 1
        Engine.setTabCount(sessionId, tabs.length)
        if (!background && tab.startUrl.length === 0 && !tab.popup)
            focusAddress()
        return tab
    }

    // Moves the keyboard to a text field, also when a page has it
    function focusField(field) {
        // A closing menu gives the keyboard back to its button: wait until it has closed
        if (browserMenu.visible) {
            pendingField = field
            return
        }
        if (currentView)
            currentView.releaseKeyboard()
        field.forceActiveFocus()
        field.selectAll()
    }

    // Moves the keyboard to the address bar, with the address of the current tab
    function focusAddress() {
        addressField.text = currentAddress()
        focusField(addressField)
    }

    // Returns the address of the current tab ("" = start page)
    function currentAddress() {
        return currentTab && currentView && !currentTab.blank ? currentView.url.toString() : ""
    }

    // Closes a tab and destroys its web view
    function closeTab(index) {
        if (index < 0 || index >= tabs.length)
            return
        var tab = tabs[index]
        var list = tabs.slice()
        list.splice(index, 1)
        tabs = list
        if (currentIndex > index || currentIndex >= tabs.length)
            currentIndex = Math.max(0, currentIndex - 1)
        tab.visible = false
        tab.destroy()
        if (tabs.length === 0) {
            browser.close()
            return
        }
        Engine.setTabCount(sessionId, tabs.length)
    }

    // Opens the address typed in the address bar
    function openAddress(text) {
        var url = Engine.addressFor(text)
        if (url.length === 0) {
            toast.show(qsTr("Only secure (https://) addresses can be opened."))
            return
        }
        if (!currentTab)
            newTab(url)
        else
            currentView.url = url
        currentView.forceActiveFocus()
    }

    // Shows the zoom of the page for two seconds
    function showZoom() {
        toast.show(qsTr("Zoom: %1%").arg(Math.round(currentView.zoomFactor * 100)), 2000)
    }

    // Zooms the page by a step (25% to 500%)
    function zoomBy(step) {
        if (currentView) {
            currentView.zoomFactor = Math.max(0.25, Math.min(5, Math.round((currentView.zoomFactor + step) * 100) / 100))
            showZoom()
        }
    }

    // Shows the page in its actual size
    function resetZoom() {
        if (currentView) {
            currentView.zoomFactor = 1.0
            showZoom()
        }
    }

    // Adds the shown page to the bookmarks, or edits its bookmark
    function bookmarkPage() {
        if (!currentTab || currentTab.blank)
            return
        host.openWindow("bookmark", "BookmarkDialog.qml", browser,
                        { entryId: bookmarkId, initialTitle: currentTab.title, initialUrl: currentView.url.toString() })
    }

    // Opens the dialog for a bookmark or folder
    function editBookmark(entry) {
        host.openWindow("bookmark", "BookmarkDialog.qml", browser, { entryId: entry.id, folder: entry.folder })
    }

    // Shows the address of the current tab (unless the user is typing)
    function syncAddress() {
        if (addressField.activeFocus)
            return
        addressField.text = currentAddress()
    }

    // Runs the browser shortcut a page passed on (it had the keyboard)
    function runShortcut(sequence) {
        var list = shortcutHost.resources
        for (var i = 0; i < list.length; ++i) {
            if (list[i].sequence === sequence) {
                Engine.markShortcutHandled()
                list[i].activated()
                return
            }
        }
    }

    // Brings the window to the front
    function bringToFront() {
        if (browser.visibility === Window.Minimized) {
            if (browser.restoreMaximized)
                browser.showMaximized()
            else
                browser.showNormal()
        }
        browser.raise()
        browser.requestActivate()
    }

    // Shows a tab and brings the window to the front
    function showTab(index) {
        currentIndex = index
        bringToFront()
    }

    onCurrentTabChanged: syncAddress()

    onVisibilityChanged: function(visibility) {
        if (visibility === Window.Maximized)
            restoreMaximized = true
        else if (visibility === Window.Windowed)
            restoreMaximized = false
        sizeTimer.restart()
    }

    // Remembers the size of the window for the next time it opens
    function rememberSize() {
        if (visibility === Window.Windowed)
            normalSize = Qt.size(width, height)
        Settings.setBrowserWindow(normalSize, restoreMaximized)
    }

    onWidthChanged: sizeTimer.restart()
    onHeightChanged: sizeTimer.restart()

    // Stores the size once it has settled: while the window is being maximized it already
    // has the full size but still counts as a normal window
    Timer {
        id: sizeTimer
        interval: 500
        onTriggered: browser.rememberSize()
    }

    onClosing: function(close) {
        if (ended)
            return
        ended = true

        // The size is used again the next time the window opens
        sizeTimer.stop()
        rememberSize()

        // Windows destroys the windows owned by this one with it
        host.closeWindow("bookmark")
        host.closeWindow("bookmarks")

        var list = tabs
        tabs = []
        for (var i = 0; i < list.length; ++i)
            list[i].destroy()
        Engine.sessionClosed(sessionId)
        browser.destroy()
    }

    Component.onCompleted: {
        // Remembered size (fitted to the screen) or 85% of the screen, centered
        var saved = Settings.browserWindowSize
        var w = saved.width > 0 ? saved.width : Math.round(Screen.width * 0.85)
        var h = saved.height > 0 ? saved.height : Math.round(Screen.height * 0.85)
        width = Math.max(minimumWidth, Math.min(w, Screen.desktopAvailableWidth))
        height = Math.max(minimumHeight, Math.min(h, Screen.desktopAvailableHeight))
        x = Screen.virtualX + Math.round((Screen.width - width) / 2)
        y = Screen.virtualY + Math.round((Screen.height - height) / 2)
        normalSize = Qt.size(width, height)

        if (Settings.browserWindowMaximized)
            showMaximized()
        else
            show()
        raise()
        requestActivate()
        newTab(initialUrl)
    }

    Connections {
        target: Engine
        function onBurnRequested(id) {
            if (id === browser.sessionId)
                browser.close()
        }
        function onTabRequested(id, url) {
            if (id === browser.sessionId) {
                browser.bringToFront()
                browser.newTab(url)
            }
        }
        function onShowRequested(id) {
            if (id === browser.sessionId)
                browser.bringToFront()
        }
        function onDownloadStarted(fileName, folder) {
            if (browser.active)
                toast.show(qsTr("Downloading %1 to %2").arg(fileName).arg(folder))
        }
    }

    Connections {
        target: browser.currentView
        function onUrlChanged() { browser.syncAddress() }
    }

    Component {
        id: tabComponent

        BrowserTab {
            id: tabItem

            anchors.fill: parent
            visible: browser.currentTab === tabItem

            // Called while Servo waits: the new tab exists before this returns
            onOpenTabRequested: {
                var opened = browser.newTab("", true, false)
                tabItem.view.popupTarget = opened.view
            }

            onShortcutPressed: function(sequence) { browser.runShortcut(sequence) }

            onFullScreenToggled: function(on) {
                if (on) {
                    browser.wasMaximized = browser.visibility === Window.Maximized
                    browser.showFullScreen()
                } else if (browser.wasMaximized) {
                    browser.showMaximized()
                } else {
                    browser.showNormal()
                }
            }
        }
    }

    // --- Keyboard shortcuts (also run when a page has the keyboard: runShortcut) ----

    Item {
        id: shortcutHost

    Shortcut { sequence: "Ctrl+T"; onActivated: browser.newTab("") }
    Shortcut { sequence: "Ctrl+W"; onActivated: browser.closeTab(browser.currentIndex) }
    Shortcut { sequence: "Ctrl+N"; onActivated: browser.newTab("") }
    Shortcut { sequence: "Ctrl+L"; onActivated: browser.focusField(addressField) }
    Shortcut { sequence: "Alt+D"; onActivated: browser.focusField(addressField) }
    Shortcut { sequence: "Ctrl+D"; onActivated: browser.bookmarkPage() }
    Shortcut { sequence: "Ctrl+Shift+O"; onActivated: browser.host.openBookmarks(browser) }
    Shortcut { sequence: "Ctrl+Shift+B"; onActivated: Bookmarks.toolbarVisible = !Bookmarks.toolbarVisible }
    Shortcut { sequence: "F5"; onActivated: if (browser.currentView) browser.currentView.reload() }
    Shortcut { sequence: "Ctrl+R"; onActivated: if (browser.currentView) browser.currentView.reload() }
    Shortcut { sequence: "Alt+Left"; onActivated: if (browser.currentView) browser.currentView.goBack() }
    Shortcut { sequence: "Alt+Right"; onActivated: if (browser.currentView) browser.currentView.goForward() }
    Shortcut { sequence: "Ctrl+Tab"; onActivated: browser.currentIndex = (browser.currentIndex + 1) % Math.max(1, browser.tabs.length) }
    Shortcut { sequence: "Ctrl+Shift+Tab"; onActivated: browser.currentIndex = (browser.currentIndex + browser.tabs.length - 1) % Math.max(1, browser.tabs.length) }
    Shortcut { sequence: "Ctrl+F"; onActivated: { findBar.visible = true; browser.focusField(findField) } }
    Shortcut { sequence: "Ctrl++"; onActivated: browser.zoomBy(0.1) }
    Shortcut { sequence: "Ctrl+="; onActivated: browser.zoomBy(0.1) }
    Shortcut { sequence: "Ctrl+Shift+="; onActivated: browser.zoomBy(0.1) }
    Shortcut { sequence: "Ctrl+-"; onActivated: browser.zoomBy(-0.1) }
    Shortcut { sequence: "Ctrl+0"; onActivated: browser.resetZoom() }
    Shortcut {
        sequence: "Escape"
        onActivated: {
            if (findBar.visible) {
                findBar.close()
            } else if (browser.visibility === Window.FullScreen && browser.currentView) {
                browser.currentView.exitFullScreen()
            } else if (browser.currentView && browser.currentView.loading) {
                browser.currentView.stop()
            }
        }
    }
    }

    // --- Tab strip and toolbar -----------------------------------------------------

    header: ToolBar {
        visible: browser.visibility !== Window.FullScreen
        Material.foreground: "white"
        height: visible ? implicitHeight : 0

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Tab strip
            RowLayout {
                spacing: 2
                Layout.fillWidth: true
                Layout.leftMargin: 6
                Layout.rightMargin: 6
                Layout.topMargin: 4

                ListView {
                    id: tabStrip

                    orientation: ListView.Horizontal
                    model: browser.tabs
                    clip: true
                    spacing: 2
                    interactive: contentWidth > width
                    currentIndex: browser.currentIndex
                    Layout.fillWidth: true
                    Layout.preferredHeight: 34

                    delegate: ItemDelegate {
                        id: tabButton

                        required property var modelData
                        required property int index

                        width: Math.max(120, Math.min(240, (tabStrip.width - 40) / Math.max(1, browser.tabs.length)))
                        height: 34
                        highlighted: index === browser.currentIndex
                        padding: 6
                        onClicked: browser.currentIndex = index

                        background: Rectangle {
                            radius: 6
                            color: tabButton.down ? "#73ffffff"
                                 : tabButton.highlighted ? (Settings.darkMode ? "#2b3350" : "#5c6bc0")
                                                         : (tabButton.hovered ? "#22ffffff" : "transparent")
                        }

                        contentItem: RowLayout {
                            spacing: 6

                            BusyIndicator {
                                running: tabButton.modelData.view.loading
                                visible: running
                                Layout.preferredWidth: 16
                                Layout.preferredHeight: 16
                                Material.accent: "white"
                            }

                            Label {
                                // Never interpreted as HTML: an image in a title would be loaded past the interceptor
                                text: tabButton.modelData.title
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: "white"
                                Layout.fillWidth: true
                            }

                            IconButton {
                                text: "✕"
                                font.pixelSize: 11
                                implicitWidth: 22
                                implicitHeight: 22
                                padding: 0
                                onClicked: browser.closeTab(tabButton.index)
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Close tab (Ctrl+W)")
                            }
                        }
                    }
                }

                IconButton {
                    text: "+"
                    font.pixelSize: 18
                    onClicked: browser.newTab("")
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("New tab (Ctrl+T)")
                }
            }

            // Navigation and address bar
            RowLayout {
                spacing: 2
                Layout.fillWidth: true
                Layout.leftMargin: 6
                Layout.rightMargin: 6
                Layout.bottomMargin: 4

                IconButton {
                    icon.source: "qrc:/qt/qml/Vapr/resources/icons/back.svg"
                    icon.width: browser.navigationIconSize
                    icon.height: browser.navigationIconSize
                    icon.color: "white"
                    opacity: enabled ? 1.0 : 0.4
                    enabled: browser.currentView !== null && browser.currentView.canGoBack
                    onClicked: browser.currentView.goBack()
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Back (Alt+Left)")
                }

                IconButton {
                    icon.source: "qrc:/qt/qml/Vapr/resources/icons/forward.svg"
                    icon.width: browser.navigationIconSize
                    icon.height: browser.navigationIconSize
                    icon.color: "white"
                    opacity: enabled ? 1.0 : 0.4
                    enabled: browser.currentView !== null && browser.currentView.canGoForward
                    onClicked: browser.currentView.goForward()
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Forward (Alt+Right)")
                }

                IconButton {
                    readonly property bool loading: browser.currentView !== null && browser.currentView.loading

                    icon.source: loading ? "qrc:/qt/qml/Vapr/resources/icons/stop.svg"
                                         : "qrc:/qt/qml/Vapr/resources/icons/reload.svg"
                    icon.width: browser.navigationIconSize
                    icon.height: browser.navigationIconSize
                    icon.color: "white"
                    opacity: enabled ? 1.0 : 0.4
                    enabled: browser.currentTab !== null && !browser.currentTab.blank
                    onClicked: loading ? browser.currentView.stop() : browser.currentView.reload()
                    ToolTip.visible: hovered
                    ToolTip.text: loading ? qsTr("Stop (Esc)") : qsTr("Reload (F5)")
                }

                // Padlock: shows the certificate of the page
                IconButton {
                    id: lockButton

                    text: "🔒"
                    visible: browser.currentTab !== null && browser.currentTab.secure
                    padding: 0
                    onClicked: certificatePopup.show(browser.currentView.url.toString())
                    Accessible.name: ToolTip.text
                    ToolTip.visible: hovered && !certificatePopup.visible
                    ToolTip.text: qsTr("Secure connection: show the certificate")
                    Layout.preferredWidth: 34
                    Layout.preferredHeight: 40

                    CertificatePopup {
                        id: certificatePopup
                        y: lockButton.height + 4
                    }
                }

                TextField {
                    id: addressField

                    selectByMouse: true
                    Material.accent: "white"
                    color: "white"
                    placeholderTextColor: "#9e9e9e"
                    selectionColor: "#5c6bc0"
                    selectedTextColor: "white"
                    verticalAlignment: TextInput.AlignVCenter
                    topPadding: 8
                    bottomPadding: 8
                    leftPadding: 12
                    rightPadding: 12
                    Layout.fillWidth: true

                    // Black address field (in light and dark mode)
                    background: Rectangle {
                        implicitHeight: 40
                        radius: 6
                        color: "black"
                        border.width: addressField.activeFocus ? 1 : 0
                        border.color: "white"
                    }
                    onAccepted: browser.openAddress(text)
                    onActiveFocusChanged: {
                        if (activeFocus)
                            selectAll()
                        else
                            browser.syncAddress()
                    }
                }

                IconButton {
                    text: browser.bookmarkId ? "★" : "☆"
                    font.pixelSize: 20
                    enabled: browser.currentTab !== null && !browser.currentTab.blank
                    opacity: enabled ? 1.0 : 0.4
                    onClicked: browser.bookmarkPage()
                    ToolTip.visible: hovered
                    ToolTip.text: browser.bookmarkId ? qsTr("Edit bookmark (Ctrl+D)") : qsTr("Bookmark this page (Ctrl+D)")
                }

                IconButton {
                    text: "🔥"
                    onClicked: Engine.burnSession(browser.sessionId)
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Burn this window: close every tab")
                }

                IconButton {
                    text: "⋮"
                    font.pixelSize: 18
                    onClicked: browserMenu.popup()

                    Menu {
                        id: browserMenu

                        popupType: Popup.Window
                        width: 300

                        onClosed: {
                            var field = browser.pendingField
                            browser.pendingField = null
                            if (field)
                                browser.focusField(field)
                        }

                        ShortcutMenuItem { text: qsTr("New tab"); keys: "Ctrl+T"; onTriggered: browser.newTab("") }
                        MenuSeparator {}
                        ShortcutMenuItem {
                            text: browser.bookmarkId ? qsTr("Edit bookmark") : qsTr("Bookmark this page")
                            keys: "Ctrl+D"
                            enabled: browser.currentTab !== null && !browser.currentTab.blank
                            onTriggered: browser.bookmarkPage()
                        }
                        ShortcutMenuItem { text: qsTr("Organize bookmarks"); keys: "Ctrl+Shift+O"; onTriggered: browser.host.openBookmarks(browser) }
                        ShortcutMenuItem {
                            text: Bookmarks.toolbarVisible ? qsTr("Hide bookmarks toolbar") : qsTr("Show bookmarks toolbar")
                            keys: "Ctrl+Shift+B"
                            onTriggered: Bookmarks.toolbarVisible = !Bookmarks.toolbarVisible
                        }
                        MenuSeparator {}
                        ShortcutMenuItem { text: qsTr("Find in page"); keys: "Ctrl+F"; onTriggered: { findBar.visible = true; browser.focusField(findField) } }
                        ShortcutMenuItem {
                            text: qsTr("Zoom in")
                            keys: "Ctrl++"
                            enabled: browser.currentView !== null
                            onTriggered: browser.zoomBy(0.1)
                        }
                        ShortcutMenuItem {
                            text: qsTr("Zoom out")
                            keys: "Ctrl+-"
                            enabled: browser.currentView !== null
                            onTriggered: browser.zoomBy(-0.1)
                        }
                        ShortcutMenuItem {
                            text: browser.currentView && browser.currentView.zoomFactor !== 1
                                  ? qsTr("Actual size (now %1%)").arg(Math.round(browser.currentView.zoomFactor * 100))
                                  : qsTr("Actual size")
                            keys: "Ctrl+0"
                            enabled: browser.currentView !== null
                            onTriggered: browser.resetZoom()
                        }
                        MenuSeparator {}
                        ShortcutMenuItem { text: qsTr("Vapr main window"); onTriggered: Tray.openRequested() }
                        ShortcutMenuItem { text: qsTr("Burn this window"); onTriggered: Engine.burnSession(browser.sessionId) }
                    }
                }
            }

            // Bookmarks toolbar
            ListView {
                id: bookmarkBar

                visible: Bookmarks.toolbarVisible
                orientation: ListView.Horizontal
                model: Bookmarks.toolbarItems
                clip: true
                spacing: 2
                interactive: contentWidth > width
                boundsBehavior: Flickable.StopAtBounds
                Layout.fillWidth: true
                Layout.preferredHeight: 30
                Layout.leftMargin: 6
                Layout.rightMargin: 6
                Layout.bottomMargin: 4

                // The mouse wheel moves a bar that is too long for the window
                WheelHandler {
                    onWheel: function(event) {
                        var step = event.angleDelta.y !== 0 ? event.angleDelta.y : event.angleDelta.x
                        bookmarkBar.contentX = Math.max(0, Math.min(bookmarkBar.contentWidth - bookmarkBar.width,
                                                                    bookmarkBar.contentX - step))
                    }
                }

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    leftPadding: 8
                    visible: Bookmarks.count === 0
                    text: qsTr("Bookmarks appear here. Press the star or Ctrl+D to add a page.")
                    color: "white"
                    opacity: 0.7
                    font.pixelSize: 12
                }

                delegate: ItemDelegate {
                    id: bookmarkButton

                    required property var modelData

                    Accessible.name: modelData.title
                    width: Math.min(200, implicitContentWidth + leftPadding + rightPadding)
                    height: 30
                    leftPadding: 8
                    rightPadding: 8
                    topPadding: 0
                    bottomPadding: 0
                    onClicked: {
                        if (modelData.folder)
                            folderMenu.show(modelData, bookmarkButton)
                        else
                            browser.openAddress(modelData.url)
                    }
                    ToolTip.visible: hovered && !modelData.folder
                    ToolTip.delay: 600
                    ToolTip.text: modelData.url

                    // Middle click: new tab. Right click: menu
                    TapHandler {
                        acceptedButtons: Qt.MiddleButton
                        onTapped: if (!bookmarkButton.modelData.folder) browser.newTab(bookmarkButton.modelData.url)
                    }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: entryMenu.show(bookmarkButton.modelData, bookmarkButton)
                    }

                    background: Rectangle {
                        radius: 6
                        color: bookmarkButton.down ? "#73ffffff" : (bookmarkButton.hovered ? "#22ffffff" : "transparent")
                    }

                    contentItem: RowLayout {
                        spacing: 6

                        Label {
                            text: bookmarkButton.modelData.folder ? "📁" : "★"
                            color: "white"
                            font.pixelSize: 12
                        }

                        Label {
                            text: bookmarkButton.modelData.title
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: "white"
                            font.pixelSize: 13
                            Layout.fillWidth: true
                        }
                    }
                }
            }

            ProgressBar {
                from: 0
                to: 100
                value: browser.currentView ? browser.currentView.loadProgress : 0
                visible: browser.currentView !== null && browser.currentView.loading
                Material.accent: "white"
                Layout.fillWidth: true
                Layout.preferredHeight: 3
            }
        }
    }

    // --- Bookmark menus -------------------------------------------------------------

    // Bookmarks of a folder
    Menu {
        id: folderMenu

        // Shown folder
        property int folderId: 0
        // Bookmarks in it; reads the revision to follow changes
        readonly property var entries: Bookmarks.revision >= 0 ? Bookmarks.itemsOf(folderId) : []

        function show(entry, item) {
            folderId = entry.id
            popup(item, 0, item.height)
        }

        popupType: Popup.Window
        width: 300

        Instantiator {
            model: folderMenu.entries
            onObjectAdded: function(index, object) { folderMenu.insertItem(index, object) }
            onObjectRemoved: function(index, object) { folderMenu.removeItem(object) }

            delegate: MenuItem {
                id: folderItem

                required property var modelData

                Accessible.name: modelData.title
                contentItem: Label {
                    text: folderItem.modelData.title
                    font: folderItem.font
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                }
                onTriggered: browser.openAddress(modelData.url)
            }
        }

        ShortcutMenuItem {
            text: qsTr("This folder is empty")
            enabled: false
            visible: folderMenu.entries.length === 0
            height: visible ? implicitHeight : 0
        }

        MenuSeparator {
            visible: folderMenu.entries.length > 1
            height: visible ? implicitHeight : 0
        }

        ShortcutMenuItem {
            text: qsTr("Open all in tabs")
            visible: folderMenu.entries.length > 1
            height: visible ? implicitHeight : 0
            onTriggered: {
                var list = folderMenu.entries
                for (var i = 0; i < list.length; ++i)
                    browser.newTab(list[i].url)
            }
        }
    }

    // Right click on an entry of the bookmarks toolbar
    Menu {
        id: entryMenu

        // Entry the menu is for
        property var entry: ({ id: 0, folder: false, url: "" })

        function show(target, item) {
            entry = target
            popup(item, 0, item.height)
        }

        popupType: Popup.Window

        ShortcutMenuItem {
            text: qsTr("Open in new tab")
            visible: !entryMenu.entry.folder
            height: visible ? implicitHeight : 0
            onTriggered: browser.newTab(entryMenu.entry.url)
        }
        ShortcutMenuItem {
            text: entryMenu.entry.folder ? qsTr("Rename...") : qsTr("Edit...")
            onTriggered: browser.editBookmark(entryMenu.entry)
        }
        ShortcutMenuItem {
            text: qsTr("Remove")
            // A folder that still holds bookmarks is removed in the organizer, which asks first
            onTriggered: {
                if (entryMenu.entry.folder && Bookmarks.itemsOf(entryMenu.entry.id).length > 0)
                    browser.host.openBookmarks(browser)
                else
                    Bookmarks.remove(entryMenu.entry.id)
            }
        }
        MenuSeparator {}
        ShortcutMenuItem { text: qsTr("Organize bookmarks"); onTriggered: browser.host.openBookmarks(browser) }
    }

    // --- Pages ---------------------------------------------------------------------

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Find in page
        Pane {
            id: findBar

            function close() {
                visible = false
                if (browser.currentView)
                    browser.currentView.findText("")
            }

            visible: false
            padding: 4
            Layout.fillWidth: true

            RowLayout {
                anchors.fill: parent
                spacing: 6

                TextField {
                    id: findField
                    placeholderText: qsTr("Find in page")
                    selectByMouse: true
                    Layout.preferredWidth: 280
                    onTextChanged: if (browser.currentView) browser.currentView.findText(text)
                    Keys.onUpPressed: if (browser.currentView) browser.currentView.findText(text, true)
                    onAccepted: if (browser.currentView) browser.currentView.findText(text)
                }

                IconButton {
                    text: "↑"
                    onClicked: if (browser.currentView) browser.currentView.findText(findField.text, true)
                }

                IconButton {
                    text: "↓"
                    onClicked: if (browser.currentView) browser.currentView.findText(findField.text)
                }

                Item { Layout.fillWidth: true }

                IconButton {
                    text: "✕"
                    onClicked: findBar.close()
                }
            }
        }

        // Tabs are stacked here; only the current one is visible
        Item {
            id: pages
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }

    // Short message at the bottom of the window
    Popup {
        id: toast

        // Shows a message; the duration in milliseconds is optional
        function show(message, duration) {
            toastLabel.text = message
            toastTimer.interval = duration || 4000
            open()
            toastTimer.restart()
        }

        popupType: Popup.Window
        x: Math.round((browser.width - width) / 2)
        y: browser.height - height - 60
        padding: 14
        Material.elevation: 6

        Label {
            id: toastLabel
            wrapMode: Text.WordWrap
            width: Math.min(implicitWidth, browser.width * 0.6)
        }

        Timer {
            id: toastTimer
            interval: 4000
            onTriggered: toast.close()
        }
    }
}
