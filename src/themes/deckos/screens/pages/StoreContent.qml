// DECKOS: the Store. EMULATORS: the ones DeckOS gets and keeps up to date (deckos.updates and its catalog,
// catalog/emulator-sources.json), plus DeckOS itself. RECOMPS: console and PC games as native Android ports
// (RecompsView.qml). INSTALLED and UPDATES hold both. LB / RB change the tab. A installs, updates or opens,
// X opens the project's page, Y looks for new versions (in Recomps: search).
// Play Store apps are updated in the Play Store; emulators without a download open their website.
import QtQuick 2.15
import "../settings/parts"

FocusScope {
    id: store
    focus: true
    property var theme

    readonly property var u: (typeof deckos !== "undefined" && deckos) ? deckos.updates : null
    readonly property var rc: (typeof deckos !== "undefined" && deckos) ? deckos.recomps : null
    readonly property var tabNames: ["EMULATORS", "RECOMPS", "INSTALLED", "UPDATES"]
    property int tab: 0
    property int current: 0
    readonly property int perRow: 3

    readonly property var all: u ? u.emulators : []
    readonly property var appRow: u ? u.app : ({})
    // counted again whenever a port is installed or goes
    property int portsRevision: 0
    readonly property var ports: {
        portsRevision
        var out = [], ids = u ? u.installedRecomps() : []
        for (var i = 0; i < ids.length; i++) {
            var e = u.state(ids[i]), it = rc ? rc.item(ids[i]) : {}
            e.icon = it.icon || ""
            e.note = it.game || ""
            out.push(e)
        }
        return out
    }
    readonly property var rows: {
        var out = [], a = appRow, i
        function busy(e) { return e.state === "ready" || e.state === "downloading" || e.state === "installing" }
        if (tab === 1) return out
        if (tab !== 3 || a.update || busy(a)) out.push({ isApp: true, data: a })
        for (i = 0; i < all.length; i++)
            if (tab === 0 || (tab === 2 && all[i].installed) || (tab === 3 && (all[i].update || busy(all[i])))) out.push({ data: all[i] })
        if (tab > 1)
            for (i = 0; i < ports.length; i++)
                if (tab === 2 || ports[i].update || busy(ports[i])) out.push({ isPort: true, data: ports[i] })
        // more than DeckOS knows
        if (tab === 0)
            out.push({ isLink: true, data: { name: "EmuHub", link: "https://getemuhub.app/", note: "More Android emulators, straight from their developers" } })
        return out
    }
    readonly property int updateCount: {
        var n = (appRow.update ? 1 : 0) + (u ? u.emulatorUpdates.length : 0)
        return n
    }

    onRowsChanged: if (current >= rows.length) current = Math.max(0, rows.length - 1)
    Component.onCompleted: if (u && Date.now() - u.lastCheck > 60 * 60 * 1000) u.check(false)
    Connections {
        target: store.u
        function onInstalledChanged() { store.portsRevision++ }
        function onStateChanged(id) { if (String(id).indexOf("recomp:") === 0) store.portsRevision++ }
    }

    function ago(ms) {
        if (!ms) return ""
        var s = Math.max(0, (Date.now() - ms) / 1000)
        if (s < 3600) return "just now"
        if (s < 86400) return Math.round(s / 3600) + " h ago"
        var d = Math.round(s / 86400)
        return d === 1 ? "yesterday" : d < 60 ? d + " days ago" : Math.round(d / 30) + " months ago"
    }
    function lineFor(r) {
        var e = r.data
        if (r.isLink) return e.note
        if (e.state === "downloading") return "Downloading " + Math.round(e.progress * 100) + "%" + (e.size ? " of " + e.size : "")
        if (e.state === "installing") return "Installing…"
        if (e.state === "ready") return e.error || "Downloaded, ready to install"
        if (e.state === "error") return e.error
        if (r.isApp) return e.update ? e.installedVersion + "  →  " + e.latest : "Version " + e.installedVersion
        // another build under the same app id: Android can't tell which one is installed
        if (e.installed && e.mainBuild === false && !r.isPort) return "Same app id as a build you have"
        if (e.installed) return e.update ? (e.installedVersion || "?") + "  →  " + e.latest : "Version " + (e.installedVersion || "?")
        if (e.canInstall) return [e.latest, e.size].filter(function (s) { return !!s }).join("  ·  ")
        if (e.hasDownload && !e.fromStore) return "Newest version not looked up yet"
        return e.latest ? e.latest + "  ·  from its website" : "From its website"
    }
    function actionFor(r) {
        var e = r.data
        if (r.isLink) return "Website"
        if (e.state === "downloading") return "Cancel"
        if (e.state === "ready") return "Install"
        if (e.state === "installing") return "…"
        if (r.isApp) return e.update ? "Update" : "Up to date"
        if (e.installed) return e.update ? (e.fromStore ? "Play Store" : "Update") : (r.isPort ? "Open" : e.latest ? "Up to date" : "Installed")
        return e.canInstall ? "Install" : "Website"
    }
    function act(r) {
        if (!r) return
        if (r.isLink) { Qt.openUrlExternally(r.data.link); return }
        if (!u) return
        var e = r.data
        if (e.state === "installing") return
        if (e.state === "downloading") { u.cancel(r.isApp ? "app" : (e.id || e.package)); return }
        if (r.isApp) { if (e.update || e.state === "ready") u.updateApp(); else u.check(true); return }
        if (r.isPort && !e.update && e.state !== "ready") { u.start(e.id); return }
        if (e.installed && !e.update && e.state !== "ready") { u.openPage(e.id || e.package); return }
        u.updateEmulator(e.id || e.package)
    }

    function sound(s) { try { s.stop(); s.play() } catch (e) {} }
    onThemeChanged: if (theme && theme.pendingPort !== "") { setTab(1); recomps.openPending() }
    function setTab(t) {
        t = Math.max(0, Math.min(tabNames.length - 1, t))
        if (t === tab) return
        tab = t
        current = 0
        sound(sTab)
        if (tab === 1) recomps.forceActiveFocus(); else grid.forceActiveFocus()
    }

    Keys.onPressed: {
        if (api.keys.isPrevPage(event) || api.keys.isNextPage(event)) {
            setTab(tab + (api.keys.isPrevPage(event) ? -1 : 1))
            event.accepted = true
        }
    }

    // ---- tabs, as on Steam's pages: a white pill on the chosen one ----
    Row {
        id: tabs
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 113 }
        spacing: 8
        z: 5
        visible: !recomps.pageOpen
        Repeater {
            model: store.tabNames.length
            Rectangle {
                readonly property bool on: store.tab === index
                width: tabText.implicitWidth + 52
                height: 48
                radius: 24
                color: on ? "white" : "transparent"
                Text {
                    id: tabText
                    anchors.centerIn: parent
                    text: store.tabNames[index] + (index === 3 && store.updateCount > 0 ? "  " + store.updateCount : "")
                    color: parent.on ? "#0e141b" : "#b8bcbf"
                    font.family: bold.name
                    font.pixelSize: 21
                }
                MouseArea { anchors.fill: parent; onClicked: store.setTab(index) }
            }
        }
    }

    // ---- emulators, installed, updates ----
    Item {
        anchors { fill: parent; topMargin: 180; bottomMargin: 95 }
        visible: store.tab !== 1

        Text {
            id: heading
            anchors { left: parent.left; leftMargin: 60 }
            text: store.tab === 0 ? "Emulators" : store.tab === 2 ? "On this device" : "Updates"
            color: "white"
            font.family: extrabold.name
            font.pixelSize: 30
        }
        Text {
            anchors { left: heading.right; leftMargin: 18; right: checkBox.left; rightMargin: 20; baseline: heading.baseline }
            text: u ? (u.checking ? "Looking for new versions…" : u.error ? u.error : u.lastCheck ? "Checked " + store.ago(u.lastCheck) : "") : ""
            color: "#8b929a"
            elide: Text.ElideRight
            font.family: bold.name
            font.pixelSize: 18
        }
        Rectangle {
            id: checkBox
            anchors { right: parent.right; rightMargin: 60; verticalCenter: heading.verticalCenter }
            width: checkText.implicitWidth + 40; height: 42; radius: 3
            color: "#23262e"
            Text { id: checkText; anchors.centerIn: parent; text: "Y   Check now"; color: "#dcdedf"; font.family: bold.name; font.pixelSize: 18 }
            MouseArea { anchors.fill: parent; onClicked: if (u) u.check(true) }
        }

        GridView {
            id: grid
            anchors { fill: parent; topMargin: 58; leftMargin: 52; rightMargin: 52 }
            focus: store.tab !== 1
            clip: true
            model: store.rows
            cellWidth: width / store.perRow
            cellHeight: 164
            currentIndex: store.current
            boundsBehavior: Flickable.StopAtBounds
            highlightFollowsCurrentItem: true
            highlightMoveDuration: 140
            highlightRangeMode: GridView.ApplyRange
            preferredHighlightBegin: 0
            preferredHighlightEnd: height - 40

            Keys.onPressed: {
                var n = store.rows.length, c = store.current, to = -1
                if (event.key === Qt.Key_Left) { if (c % store.perRow > 0) to = c - 1; else to = c }
                else if (event.key === Qt.Key_Right) { to = c % store.perRow < store.perRow - 1 && c + 1 < n ? c + 1 : c }
                else if (event.key === Qt.Key_Up) to = c >= store.perRow ? c - store.perRow : c
                else if (event.key === Qt.Key_Down) to = c + store.perRow < n ? c + store.perRow : Math.floor(c / store.perRow) < Math.floor((n - 1) / store.perRow) ? n - 1 : c
                if (to >= 0) {
                    if (to !== c) { store.current = to; store.sound(sNav) }
                    event.accepted = true
                } else if (event.isAutoRepeat) {
                    return
                } else if (api.keys.isAccept(event)) {
                    store.sound(sAccept)
                    store.act(store.rows[c])
                    event.accepted = true
                } else if (api.keys.isDetails(event)) {
                    var r = store.rows[c]
                    if (r && r.isLink) Qt.openUrlExternally(r.data.link)
                    else if (r && !r.isApp && u) u.openPage(r.data.id || r.data.package)
                    event.accepted = true
                } else if (api.keys.isFilters(event)) {
                    if (u) u.check(true)
                    event.accepted = true
                }
            }

            delegate: Item {
                id: cell
                readonly property var e: modelData.data || ({})
                readonly property bool sel: grid.activeFocus && index === store.current
                readonly property bool hot: !!e.update || e.state === "ready" || (!e.installed && !!e.canInstall)
                width: grid.cellWidth
                height: grid.cellHeight
                Rectangle {
                    anchors { fill: parent; margins: 8 }
                    radius: 4
                    color: cell.sel ? "#3d4450" : "#23262e"
                    border.width: cell.sel ? 2 : 0
                    border.color: "#dcdedf"

                    Rectangle {
                        id: tile
                        x: 18; y: 18
                        width: 76; height: 76; radius: 14
                        color: pic.status === Image.Ready ? "transparent" : "#3a4a5f"
                        Text {
                            visible: pic.status !== Image.Ready
                            anchors.centerIn: parent
                            text: modelData.isApp ? "D" : modelData.isLink ? "+" : String(cell.e.name || "?").charAt(0).toUpperCase()
                            color: "white"; font.family: extrabold.name; font.pixelSize: 36
                        }
                        Image {
                            id: pic
                            anchors.fill: parent
                            source: cell.e.icon ? cell.e.icon : cell.e.installed && !modelData.isApp && !modelData.isLink ? "image://androidicons/" + cell.e.package : ""
                            sourceSize: Qt.size(152, 152)
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                        }
                    }
                    Column {
                        anchors { left: tile.right; leftMargin: 18; right: parent.right; rightMargin: 16; top: tile.top }
                        spacing: 5
                        Text { width: parent.width; text: modelData.isApp ? "DeckOS" : (cell.e.name || ""); color: "white"; elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 24 }
                        Text {
                            width: parent.width
                            text: modelData.isApp ? "This app" : modelData.isLink ? "getemuhub.app"
                                : [cell.e.deprecated ? "Deprecated" : "", modelData.isPort ? cell.e.note : (cell.e.systems || []).join(", ")].filter(function (s) { return !!s }).join("  ·  ")
                            color: "#a0a5ab"; elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 16
                        }
                        Text { width: parent.width - 0; text: store.lineFor(modelData); color: cell.e.state === "error" ? "#ffb13d" : cell.e.update ? "#8bd86f" : "#8b929a"; elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 16 }
                    }
                    Rectangle {
                        anchors { right: parent.right; bottom: parent.bottom; margins: 14 }
                        width: actionText.implicitWidth + 32; height: 34; radius: 3
                        color: cell.hot ? store.theme.accent : cell.sel ? "#5d6472" : "#31353f"
                        Text { id: actionText; anchors.centerIn: parent; text: store.actionFor(modelData); color: "white"; font.family: bold.name; font.pixelSize: 16 }
                    }
                    Text {
                        anchors { left: tile.left; bottom: parent.bottom; bottomMargin: 20; right: parent.right; rightMargin: 180 }
                        text: modelData.isApp ? (cell.e.date ? "Released " + store.ago(cell.e.date) : "") : modelData.isLink ? "" : cell.e.date ? "Released " + store.ago(cell.e.date) : ""
                        color: "#67707b"; elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 15
                    }
                    Rectangle {
                        visible: cell.e.state === "downloading"
                        anchors { left: parent.left; bottom: parent.bottom }
                        height: 4
                        width: parent.width * Math.max(0.02, cell.e.progress || 0)
                        color: store.theme.accent
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: { grid.forceActiveFocus(); if (store.current === index) store.act(modelData); else { store.current = index; store.sound(sNav) } }
                    }
                }
            }
        }
        Text {
            visible: store.rows.length === 0
            anchors.centerIn: grid
            text: store.tab === 3 ? "Everything is up to date" : "Nothing here"
            color: "#8b929a"
            font.family: bold.name
            font.pixelSize: 28
        }
    }

    RecompsView {
        id: recomps
        anchors { fill: parent; bottomMargin: 95 }
        visible: store.tab === 1
        enabled: visible
        theme: store.theme
        onVisibleChanged: if (visible && store.rc) store.rc.load()
    }
}
