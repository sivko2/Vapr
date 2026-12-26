import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window
import Vapr.Core

// Main window of Vapr: protection status, open tabs, cookie trust list
// and the live log of the network interceptor. Closing it hides Vapr in the tray.
ApplicationWindow {
    id: mainWindow

    // Open dialog windows (one of each)
    property var dialogs: ({})
    // The private browser window, null while closed (kept referenced so the garbage collector leaves it alone)
    property var browserWindow: null
    // Intro window while it is shown (kept referenced for the same reason)
    property var splashWindow: null
    // Kind shown in the interceptor log ("" = all)
    property string logFilter: ""

    title: AppInfo.fullTitle
    // Size and position are set once in Component.onCompleted (remembered size or 85% of the screen)
    minimumWidth: 900
    minimumHeight: 560
    visible: false

    Material.theme: Settings.darkMode ? Material.Dark : Material.Light
    Material.accent: Material.Teal
    Material.primary: Material.Indigo

    // Name of an interceptor event kind
    function kindName(kind) {
        switch (kind) {
        case "allowed": return qsTr("allowed")
        case "blocked": return qsTr("blocked")
        case "insecure": return qsTr("insecure")
        case "cookie-stripped": return qsTr("cookie-stripped")
        case "decoy": return qsTr("decoy")
        case "session": return qsTr("session")
        case "error": return qsTr("error")
        case "engine": return qsTr("engine")
        default: return kind
        }
    }

    // Colour of an interceptor event kind
    function kindColor(kind) {
        switch (kind) {
        case "allowed": return Settings.darkMode ? "#81c784" : "#2e7d32"
        case "blocked": return Settings.darkMode ? "#ef9a9a" : "#c62828"
        case "insecure": return Settings.darkMode ? "#ffb74d" : "#e65100"
        case "decoy": return Settings.darkMode ? "#ce93d8" : "#7b1fa2"
        case "cookie-stripped": return Settings.darkMode ? "#90caf9" : "#1565c0"
        case "error": return Settings.darkMode ? "#ef9a9a" : "#b71c1c"
        default: return Settings.darkMode ? "#80cbc4" : "#00796b"
        }
    }

    // Shows the main window from the tray
    function showMain() {
        if (mainWindow.visibility === Window.Minimized)
            mainWindow.showNormal()
        else if (mainWindow.visibility === Window.Hidden && Settings.mainWindowMaximized)
            mainWindow.showMaximized()
        else
            mainWindow.show()
        mainWindow.raise()
        mainWindow.requestActivate()
    }

    // Opens a dialog window once; a second request brings it to the front, or replaces it when
    // it comes with properties. "owner" is the window it stays above (default: this one)
    function openWindow(name, file, owner, properties) {
        var existing = dialogs[name]
        if (existing && properties) {
            existing.close()
        } else if (existing) {
            existing.show()
            existing.raise()
            existing.requestActivate()
            return existing
        }
        var component = Qt.createComponent(file)
        if (component.status !== Component.Ready) {
            console.warn("Cannot open", file, component.errorString())
            return null
        }
        var window = component.createObject(null, Object.assign({ transientParent: owner || (mainWindow.visible ? mainWindow : null) },
                                                                properties || {}))
        dialogs[name] = window
        window.closing.connect(function() {
            dialogs[name] = undefined
            window.destroy()
        })
        window.show()
        window.raise()
        window.requestActivate()
        return window
    }

    // Closes a dialog window when it is open
    function closeWindow(name) {
        if (dialogs[name])
            dialogs[name].close()
    }

    // Opens the bookmark organizer above a window
    function openBookmarks(owner) {
        openWindow("bookmarks", "BookmarksWindow.qml", owner, { host: mainWindow })
    }

    function openSettings() {
        var window = openWindow("settings", "SettingsDialog.qml")
        if (window)
            window.host = mainWindow
    }
    function openHelp() { openWindow("help", "HelpDialog.qml") }
    function openAbout() { openWindow("about", "AboutDialog.qml") }
    function openExit() { openWindow("exit", "ExitDialog.qml") }

    // Opens a new tab (optionally with an address); the private window opens when it is closed
    function openTab(address) {
        var error = Engine.newSession(address)
        if (error.length > 0)
            toast.show(error)
        else
            addressField.text = ""
    }

    // Remembers the size of the main window for the next start-up
    function rememberSize() {
        if (mainWindow.visibility === Window.Windowed)
            Settings.mainWindowSize = Qt.size(mainWindow.width, mainWindow.height)
    }

    onWidthChanged: sizeTimer.restart()
    onHeightChanged: sizeTimer.restart()
    onVisibilityChanged: function(visibility) {
        if (visibility === Window.Maximized)
            Settings.mainWindowMaximized = true
        else if (visibility === Window.Windowed)
            Settings.mainWindowMaximized = false
    }

    // Stores the size once the user stops resizing
    Timer {
        id: sizeTimer
        interval: 500
        onTriggered: mainWindow.rememberSize()
    }

    onClosing: function(close) {
        close.accepted = false
        mainWindow.rememberSize()
        mainWindow.hide()
    }

    Component.onCompleted: {
        // Remembered size (fitted to the screen) or 85% of the screen, centered
        var saved = Settings.mainWindowSize
        var w = saved.width > 0 ? saved.width : Math.round(Screen.width * 0.85)
        var h = saved.height > 0 ? saved.height : Math.round(Screen.height * 0.85)
        mainWindow.width = Math.max(mainWindow.minimumWidth, Math.min(w, Screen.desktopAvailableWidth))
        mainWindow.height = Math.max(mainWindow.minimumHeight, Math.min(h, Screen.desktopAvailableHeight))
        mainWindow.x = Screen.virtualX + Math.round((Screen.width - mainWindow.width) / 2)
        mainWindow.y = Screen.virtualY + Math.round((Screen.height - mainWindow.height) / 2)

        var component = Qt.createComponent("SplashWindow.qml")
        var splash = component.createObject(null)
        mainWindow.splashWindow = splash
        splash.finished.connect(function() {
            splash.close()
            splash.destroy()
            mainWindow.splashWindow = null
            Tray.show()
            Tray.notify(AppInfo.name, qsTr("Vapr is running in the system tray. Only bookmarks you add are kept."))
        })
        splash.show()
    }

    Connections {
        target: Tray
        function onOpenRequested() { mainWindow.showMain() }
        function onNewSessionRequested() { mainWindow.openTab("") }
        function onSettingsRequested() { mainWindow.openSettings() }
        function onHelpRequested() { mainWindow.openHelp() }
        function onAboutRequested() { mainWindow.openAbout() }
        function onExitRequested() { mainWindow.openExit() }
    }

    // Opens the private browser window
    function openBrowserWindow(sessionId, url) {
        var component = Qt.createComponent("BrowserWindow.qml")
        if (component.status !== Component.Ready) {
            console.warn("Cannot open BrowserWindow.qml", component.errorString())
            Engine.sessionClosed(sessionId)
            toast.show(qsTr("The browser window could not be opened."))
            return
        }
        // A window without a parent is owned by the JavaScript engine: it must stay referenced
        // here, or the garbage collector destroys it (the window vanishes on heavy pages)
        var window = component.createObject(null, { sessionId: sessionId, initialUrl: url, host: mainWindow })
        browserWindow = window
        window.closing.connect(function() { mainWindow.browserWindow = null })
    }

    Connections {
        target: Engine
        function onSessionRequested(sessionId, url) {
            mainWindow.openBrowserWindow(sessionId, url)
        }
        function onSessionCountChanged() {
            Tray.setToolTip(Engine.sessionCount === 0
                            ? AppInfo.productName
                            : qsTr("%1 - private window open").arg(AppInfo.productName))
        }
    }

    // Same as Ctrl+T: there are no further windows
    Shortcut { sequence: "Ctrl+N"; onActivated: mainWindow.openTab("") }

    menuBar: MenuBar {
        Menu {
            title: qsTr("&Vapr")

            Action {
                text: qsTr("&New tab")
                shortcut: "Ctrl+T"
                onTriggered: mainWindow.openTab("")
            }

            Action {
                text: qsTr("Bookmar&ks")
                shortcut: "Ctrl+Shift+O"
                onTriggered: mainWindow.openBookmarks(mainWindow)
            }

            Action {
                text: qsTr("&Burn all tabs")
                enabled: Engine.sessionCount > 0
                onTriggered: Engine.burnAll()
            }

            MenuSeparator {}

            Action {
                text: qsTr("&Settings")
                shortcut: "Ctrl+,"
                onTriggered: mainWindow.openSettings()
            }

            MenuSeparator {}

            Action {
                text: qsTr("E&xit")
                onTriggered: mainWindow.openExit()
            }
        }

        Menu {
            title: qsTr("&Help")

            Action {
                text: qsTr("&Help")
                shortcut: "F1"
                onTriggered: mainWindow.openHelp()
            }

            Action {
                text: qsTr("&About")
                onTriggered: mainWindow.openAbout()
            }
        }
    }

    header: ToolBar {
        Material.foreground: "white"

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 12

            Image {
                source: "qrc:/qt/qml/Vapr/resources/icons/vapr.svg"
                sourceSize: Qt.size(32, 32)
                Layout.preferredWidth: 32
                Layout.preferredHeight: 32
            }

            Label {
                text: AppInfo.name
                font.pixelSize: 20
                font.weight: Font.DemiBold
            }

            TextField {
                id: addressField
                Layout.fillWidth: true
                Layout.maximumWidth: 720
                Layout.alignment: Qt.AlignVCenter
                Material.containerStyle: Material.Filled
                Material.accent: "black"
                // Black text on a light field, in light and dark mode
                Material.theme: Material.Light
                color: "black"
                selectByMouse: true
                enabled: Interceptor.running
                onAccepted: mainWindow.openTab(text)
            }

            PushButton {
                text: qsTr("New tab")
                highlighted: true
                Material.accent: Material.Teal
                enabled: Interceptor.running
                onClicked: mainWindow.openTab(addressField.text)
            }

            Item { Layout.fillWidth: true }
        }
    }

    footer: Pane {
        padding: 6
        leftPadding: 16
        rightPadding: 16
        Material.elevation: 0

        RowLayout {
            anchors.fill: parent
            spacing: 8

            Label {
                text: qsTr("History, cookies and site data live in memory only. Vapr keeps just your settings, trust list, bookmarks and VPN profiles.")
                opacity: 0.7
                font.pixelSize: 12
                elide: Text.ElideRight
                Layout.fillWidth: true
            }

            Image {
                source: "qrc:/qt/qml/Vapr/resources/images/pronic_apps_logo.png"
                sourceSize.height: 32
                Layout.preferredHeight: 16
                Layout.preferredWidth: 16 * implicitWidth / Math.max(1, implicitHeight)
                fillMode: Image.PreserveAspectFit
                mipmap: true
            }

            Label {
                text: "Pronic Apps"
                opacity: 0.7
                font.pixelSize: 12
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 16

        // Left column: protection, open tabs, trust list
        ColumnLayout {
            Layout.preferredWidth: Math.max(360, mainWindow.width * 0.36)
            Layout.maximumWidth: Math.max(360, mainWindow.width * 0.36)
            Layout.fillHeight: true
            spacing: 16

            Card {
                title: qsTr("Protection")
                Layout.fillWidth: true

                GridLayout {
                    id: protectionGrid
                    columns: 2
                    columnSpacing: 12
                    rowSpacing: 6
                    Layout.fillWidth: true

                    // Width of the names: the longest one, which depends on the language
                    readonly property real nameWidth: Math.max(84, ...protectionRows.model.map(row => Math.ceil(nameMetrics.advanceWidth(row.name))))

                    FontMetrics {
                        id: nameMetrics
                        font.family: mainWindow.font.family
                        font.pixelSize: mainWindow.font.pixelSize
                        font.weight: Font.DemiBold
                    }

                    Repeater {
                        id: protectionRows
                        model: [
                            { name: qsTr("Engine"), ok: true, value: Engine.engineName + qsTr(", hardened, written in Rust") },
                            { name: qsTr("Interceptor"), ok: Interceptor.running,
                              value: Interceptor.running ? qsTr("127.0.0.1:%1, %2 open connections").arg(Interceptor.port).arg(Interceptor.activeConnections) : qsTr("Not running") },
                            { name: qsTr("Route"), ok: Settings.route !== 4 || Vpn.connected,
                              value: Settings.route === 4 ? Vpn.statusText : Settings.routeDescription },
                            { name: qsTr("Transport"), ok: true, value: Settings.strictTls13 ? qsTr("HTTPS only, TLS 1.3 only") : qsTr("HTTPS only, TLS 1.2 or newer") },
                            { name: qsTr("Filter"), ok: true, value: qsTr("%1 rules: ads, trackers, miners, malware").arg(RequestFilter.ruleCount) },
                            { name: qsTr("Storage"), ok: true, value: qsTr("Memory only, a site is wiped when no tab shows it") },
                            { name: qsTr("Fingerprint"), ok: true, value: qsTr("Uniform profile, letterboxing, canvas/WebGL/audio noise, no WebRTC") }
                        ]

                        delegate: RowLayout {
                            Layout.columnSpan: 2
                            Layout.fillWidth: true
                            spacing: 8

                            Rectangle {
                                width: 8
                                height: 8
                                radius: 4
                                color: modelData.ok ? mainWindow.kindColor("allowed") : mainWindow.kindColor("blocked")
                            }

                            Label {
                                text: modelData.name
                                font.weight: Font.DemiBold
                                Layout.preferredWidth: protectionGrid.nameWidth
                            }

                            Label {
                                text: modelData.value
                                elide: Text.ElideRight
                                opacity: 0.85
                                Layout.fillWidth: true
                            }
                        }
                    }
                }
            }

            Card {
                title: qsTr("Open tabs")
                subtitle: qsTr("All tabs share one memory-only cookie jar; a site's cookies are wiped when no tab shows it any more.")
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 1

                headerExtras: PushButton {
                    text: qsTr("Burn all")
                    flat: true
                    enabled: Engine.sessionCount > 0
                    Material.foreground: mainWindow.kindColor("blocked")
                    onClicked: Engine.burnAll()
                }

                Label {
                    visible: Engine.sessionCount === 0
                    text: qsTr("No tab is open. Press \"New tab\" to open one.")
                    opacity: 0.6
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }

                ListView {
                    id: tabList
                    model: mainWindow.browserWindow ? mainWindow.browserWindow.tabs : []
                    clip: true
                    spacing: 4
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ScrollBar.vertical: ScrollBar {}

                    delegate: ItemDelegate {
                        id: tabRow

                        required property var modelData
                        required property int index

                        width: ListView.view.width
                        height: 44
                        onClicked: mainWindow.browserWindow.showTab(index)

                        contentItem: RowLayout {
                            spacing: 10

                            Image {
                                source: "qrc:/qt/qml/Vapr/resources/icons/vapr.svg"
                                sourceSize: Qt.size(20, 20)
                            }

                            Label {
                                text: tabRow.modelData ? tabRow.modelData.title : ""
                                textFormat: Text.PlainText
                                font.weight: mainWindow.browserWindow && mainWindow.browserWindow.currentIndex === tabRow.index
                                             ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }

                            PushButton {
                                text: qsTr("Close")
                                flat: true
                                Material.foreground: mainWindow.kindColor("blocked")
                                onClicked: mainWindow.browserWindow.closeTab(tabRow.index)
                            }
                        }
                    }
                }
            }

            Card {
                title: qsTr("Cookie trust list")
                subtitle: Settings.blockAllCookies
                          ? qsTr("All cookies are blocked in Settings, also those of the sites on this list.")
                          : qsTr("These sites keep their own cookies, in memory only, until the private window closes. Third-party cookies are always blocked.")
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 1

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    TextField {
                        id: trustField
                        placeholderText: qsTr("example.com")
                        selectByMouse: true
                        Layout.fillWidth: true
                        onAccepted: trustButton.clicked()
                    }

                    PushButton {
                        id: trustButton
                        text: qsTr("Trust")
                        enabled: trustField.text.trim().length > 0
                        onClicked: {
                            var error = TrustList.add(trustField.text)
                            trustError.text = error
                            if (error.length === 0)
                                trustField.text = ""
                        }
                    }
                }

                Label {
                    id: trustError
                    visible: text.length > 0
                    color: mainWindow.kindColor("blocked")
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }

                Label {
                    visible: TrustList.count === 0
                    text: qsTr("No site is trusted: the cookies of every site are wiped when no tab shows it any more.")
                    opacity: 0.6
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }

                ListView {
                    model: TrustList
                    clip: true
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ScrollBar.vertical: ScrollBar {}

                    delegate: ItemDelegate {
                        required property string domain
                        required property int index

                        width: ListView.view.width
                        height: 40

                        contentItem: RowLayout {
                            spacing: 8

                            Label {
                                text: "✓"
                                color: mainWindow.kindColor("allowed")
                            }

                            Label {
                                text: domain
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }

                            IconButton {
                                text: "✕"
                                onClicked: TrustList.remove(index)
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Remove %1").arg(domain)
                            }
                        }
                    }
                }
            }
        }

        // Right column: counters and interceptor log
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 16

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                StatTile { label: qsTr("Allowed"); value: EventLog.allowed; accent: mainWindow.kindColor("allowed"); Layout.fillWidth: true }
                StatTile { label: qsTr("Blocked"); value: EventLog.blocked; accent: mainWindow.kindColor("blocked"); Layout.fillWidth: true }
                StatTile { label: qsTr("Insecure dropped"); value: EventLog.insecure; accent: mainWindow.kindColor("insecure"); Layout.fillWidth: true }
                StatTile { label: qsTr("Cookies stripped"); value: EventLog.cookiesStripped; accent: mainWindow.kindColor("cookie-stripped"); Layout.fillWidth: true }
                StatTile { label: qsTr("Decoys sent"); value: EventLog.decoys; accent: mainWindow.kindColor("decoy"); Layout.fillWidth: true }
            }

            Card {
                title: qsTr("Network interceptor")
                subtitle: qsTr("Every connection of the browser, live. Kept in memory only and wiped when Vapr exits.")
                Layout.fillWidth: true
                Layout.fillHeight: true

                headerExtras: [
                    ComboBox {
                        id: filterBox
                        // The texts differ in length between the languages
                        implicitContentWidthPolicy: ComboBox.WidestText
                        textRole: "text"
                        valueRole: "value"
                        model: [
                            { text: qsTr("All events"), value: "" },
                            { text: qsTr("Blocked"), value: "blocked" },
                            { text: qsTr("Allowed"), value: "allowed" },
                            { text: qsTr("Cookies stripped"), value: "cookie-stripped" },
                            { text: qsTr("Decoys"), value: "decoy" },
                            { text: qsTr("Insecure"), value: "insecure" },
                            { text: qsTr("Sessions & errors"), value: "session" }
                        ]
                        onActivated: mainWindow.logFilter = currentValue
                        // A new language rebuilds the list: the selection is put back
                        onModelChanged: Qt.callLater(function() { currentIndex = Math.max(0, indexOfValue(mainWindow.logFilter)) })
                    },
                    PushButton {
                        text: qsTr("Clear")
                        flat: true
                        onClicked: EventLog.clear()
                    }
                ]

                ListView {
                    id: logView
                    model: EventLog
                    clip: true
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AlwaysOn }

                    delegate: Item {
                        required property string time
                        required property string kind
                        required property string host
                        required property string detail
                        required property int index

                        readonly property bool shown: mainWindow.logFilter === ""
                            || mainWindow.logFilter === kind
                            || (mainWindow.logFilter === "session" && (kind === "session" || kind === "error" || kind === "engine"))

                        width: ListView.view.width - 14
                        height: shown ? 30 : 0
                        visible: shown

                        Rectangle {
                            anchors.fill: parent
                            color: index % 2 === 0 ? "transparent" : (Settings.darkMode ? "#10ffffff" : "#08000000")
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            spacing: 10

                            Label {
                                text: time
                                font.family: "Consolas"
                                opacity: 0.6
                            }

                            Rectangle {
                                radius: 4
                                color: mainWindow.kindColor(kind)
                                Layout.preferredWidth: 112
                                Layout.preferredHeight: 20

                                Label {
                                    anchors.centerIn: parent
                                    text: mainWindow.kindName(kind)
                                    width: Math.min(implicitWidth, parent.width - 8)
                                    fontSizeMode: Text.HorizontalFit
                                    minimumPixelSize: 7
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                    color: Settings.darkMode ? "#1b1b1b" : "white"
                                }
                            }

                            Label {
                                text: host
                                font.weight: Font.DemiBold
                                elide: Text.ElideMiddle
                                Layout.preferredWidth: Math.min(implicitWidth, logView.width * 0.38)
                            }

                            Label {
                                text: detail
                                opacity: 0.8
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }
                    }
                }
            }
        }
    }

    // Short message at the bottom of the window
    Popup {
        id: toast

        function show(message) {
            toastLabel.text = message
            open()
            toastTimer.restart()
        }

        x: Math.round((mainWindow.width - width) / 2)
        y: mainWindow.height - height - 90
        padding: 14
        Material.elevation: 6
        Material.roundedScale: Material.SmallScale

        Label {
            id: toastLabel
            wrapMode: Text.WordWrap
            width: Math.min(implicitWidth, mainWindow.width * 0.6)
        }

        Timer {
            id: toastTimer
            interval: 5000
            onTriggered: toast.close()
        }
    }
}
