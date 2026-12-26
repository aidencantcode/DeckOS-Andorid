// DECKOS: Settings › Storage, laid out like Steam's: a pill per drive, one bar with what fills it, and
// everything on it as a list - ROMs, PC games and installed apps - by size, by how much or how little it
// is played, or by name. A on a row: its page, delete or uninstall. X: only games, only apps, both.
// deckos.storage (StorageUsage.h) measures; settings.qml drives it like every settings page.
import QtQuick 2.15
import "parts"

Item {
    id: page
    anchors.fill: parent

    readonly property var st: (typeof deckos !== "undefined" && deckos) ? deckos.storage : null
    readonly property var drives: st ? st.drives : []
    property int drive: 0
    readonly property var d: drives[Math.min(drive, drives.length - 1)] || null

    readonly property var sorts: ["Size on disk", "Most used", "Least used", "Last played", "Name"]
    readonly property var kinds: ["Games and apps", "Games only", "Apps only"]
    property int sort: api.memory.has("storageSort") ? api.memory.get("storageSort") : 0
    property int kind: 0
    onSortChanged: { api.memory.set("storageSort", sort); Qt.callLater(arrange) }

    // deckos.storage filters and sorts, and hands over one row at a time: only the ones on screen are made here
    property int count: 0
    property int revision: 0
    function arrange() {
        count = st ? st.arrange(d ? d.path : "", kind, sort) : 0
        revision++
    }
    onDChanged: Qt.callLater(arrange) // another drive, or measured again
    onKindChanged: Qt.callLater(arrange)
    Connections { target: page.st; function onChanged() { Qt.callLater(page.arrange) } }

    // what was measured last time shows at once; measuring again starts when the page has slid in, so
    // going past this page doesn't start it at all
    Component.onCompleted: arrange()
    Timer { id: opening; interval: 400; running: true; onTriggered: if (page.st) page.st.refreshIfNeeded() }
    readonly property bool measuring: !!st && (st.busy || opening.running)

    // 0: the drives, 1: the sort order, then the items
    property int activeItemIndex: 0
    readonly property int maxItemIndex: 1 + count
    readonly property bool sliderActive: activeZone === 1 && (activeItemIndex === 1 || activeItemIndex === 0 && drives.length > 1)
    onMaxItemIndexChanged: if (activeItemIndex > maxItemIndex) activeItemIndex = maxItemIndex

    readonly property string secondaryLabel: activeZone === 1 ? "Show: " + kinds[kind] : ""
    function handleSecondary() { kind = (kind + 1) % 3; sound(sNav); return true }

    function sound(s) { try { s.stop(); s.play() } catch (e) {} }
    function handleLeft() {
        if (activeItemIndex === 0) { if (drive > 0) { drive--; sound(sNav) } else { activeZone = 0; sound(sNav) } }
        else { sort = (sort + sorts.length - 1) % sorts.length; sound(sNav) }
    }
    function handleRight() {
        if (activeItemIndex === 0) { if (drive < drives.length - 1) { drive++; sound(sNav) } }
        else { sort = (sort + 1) % sorts.length; sound(sNav) }
    }
    function handleCancel() { activeZone = 0; sound(sBack) }
    function handleAccept() {
        if (activeItemIndex === 0) { if (st && !st.busy) { st.refresh(); sound(sAccept) } }
        else if (activeItemIndex === 1) handleRight()
        else if (st) openItem(st.row(activeItemIndex - 2))
    }

    function openItem(it) {
        if (!it || !st || it.title === undefined) return
        sound(sAccept)
        var rows = []
        var line = fmt(it.size) + (it.files > 1 ? " in " + it.files + " files" : "") + "  ·  " + it.system
        if (it.kind === "app") {
            rows.push({ label: "Open", run: function () { st.openApp(it.package) } })
            rows.push({ label: "Uninstall", danger: true, run: function () { st.uninstall(it.package) } })
            rows.push({ label: "Android's app page", run: function () { st.openAppInfo(it.package) } })
        } else {
            var game = st.game(it.key)
            if (!game) return
            rows.push({ label: "Go to the game's page", run: function () { theme.currentGame = game; theme.openPage(8) } })
            var folders = st.foldersOf(game)
            for (var i = 0; i < folders.length; i++) (function (f) {
                rows.push({ label: f.kind === "install" ? "Open the install folder" : f.kind === "shortcut" ? "Open the shortcut's folder" : "Open the ROM's folder", desc: f.path, run: function () {
                    var err = st.openFolder(f.path)
                    if (err !== "") menu.show({ title: "Not opened", text: err, rows: [] })
                } })
            })(folders[i])
            rows.push({ label: "Delete from this device…", danger: true, run: function () { askDelete(it) } })
        }
        menu.show({ title: it.title, text: line, rows: rows })
    }
    function askDelete(it) {
        var game = st.game(it.key)
        if (!game) return
        var info = deckos.gameDeleteInfo(game)
        var what = (info.folders || []).concat(info.files || [])
        if (info.kind !== "files" || what.length === 0) {
            menu.show({ title: it.title, text: "DeckOS can't tell which files belong to this game alone, so it leaves them.", rows: [] })
            return
        }
        menu.show({ title: "Delete " + it.title + "?",
                    text: "Gone for good:\n" + what.slice(0, 6).join("\n") + (what.length > 6 ? "\n… and " + (what.length - 6) + " more" : ""),
                    rows: [{ label: "Delete " + fmt(it.size), danger: true, run: function () {
                        // the library reloads and builds the theme anew: come back to this page (theme.qml)
                        api.memory.set("returnToSettings", { page: "settings/storage.qml", at: Date.now() })
                        var err = deckos.deleteGame(game)
                        if (err !== "") {
                            api.memory.unset("returnToSettings")
                            menu.show({ title: "Not deleted", text: err, rows: [] }); return }
                        st.forget(it.key)
                    } }] })
    }

    function fmt(b) {
        if (b >= 1e9) return (b / 1073741824).toFixed(b >= 1e10 ? 1 : 2) + " GB"
        if (b >= 1e6) return Math.round(b / 1048576) + " MB"
        return b > 0 ? Math.max(1, Math.round(b / 1024)) + " KB" : "0"
    }
    function played(it) {
        var s = it.playSeconds
        var t = s >= 3600 ? (s / 3600).toFixed(1) + " hours" : s >= 60 ? Math.round(s / 60) + " min" : ""
        var when = it.lastPlayed > 0 ? Qt.formatDate(new Date(it.lastPlayed), "MMM d, yyyy").toUpperCase() : "NEVER PLAYED"
        return when + (t !== "" ? "   ·   " + t : "")
    }

    Text {
        id: title
        x: 54; y: 70
        text: "Storage"
        color: "white"
        font.pixelSize: 36
        font.family: extrabold.name
    }
    Text {
        anchors { right: parent.right; rightMargin: 54; verticalCenter: title.verticalCenter }
        visible: !!page.st && page.st.busy
        text: "Measuring…  " + (page.st ? Math.round(page.st.progress * 100) : 0) + "%"
        color: "#a0a5ab"
        font.pixelSize: 20
        font.family: bold.name
    }

    Row { // the drives
        id: pills
        x: 54
        anchors.top: title.bottom
        anchors.topMargin: 24
        spacing: 16
        Repeater {
            model: page.drives.length
            delegate: Rectangle {
                readonly property var v: page.drives[index] || ({})
                readonly property bool chosen: page.drive === index
                readonly property bool sel: chosen && activeZone === 1 && page.activeItemIndex === 0
                width: Math.max(330, pillText.width + 70); height: 84; radius: 42
                color: sel ? "white" : chosen ? "#3d4450" : "#23262e"
                Column {
                    id: pillText
                    anchors.centerIn: parent
                    spacing: 4
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: (v.name || "") + (index === 0 ? "  ★" : "")
                        color: sel ? "#16181d" : "white"
                        font.pixelSize: 24
                        font.family: bold.name
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: page.fmt(v.free) + " FREE OF " + page.fmt(v.total)
                        color: sel ? "#4b5058" : "#a0a5ab"
                        font.pixelSize: 16
                        font.family: bold.name
                    }
                }
                MouseArea { anchors.fill: parent; onClicked: { page.drive = index; page.activeItemIndex = 0; activeZone = 1; page.sound(sNav) } }
            }
        }
    }
    Text {
        id: pathLine
        x: 54
        anchors.top: pills.bottom
        anchors.topMargin: 26
        text: page.d ? page.d.path.toUpperCase() : page.measuring ? "" : "NO STORAGE FOUND"
        color: "#a0a5ab"
        font.pixelSize: 17
        font.family: bold.name
    }

    Rectangle { // what fills it
        id: bar
        anchors { left: parent.left; right: parent.right; top: pathLine.bottom; leftMargin: 54; rightMargin: 54; topMargin: 12 }
        height: 12; radius: 6
        color: "#3d4450"
        clip: true
        Row {
            anchors.fill: parent
            Repeater {
                model: legend.parts.length
                delegate: Rectangle {
                    readonly property real part: page.d && page.d.total > 0 ? page.d[legend.parts[index].key] / page.d.total : 0
                    visible: legend.parts[index].key !== "free"
                    width: part > 0 ? Math.max(3, bar.width * part) : 0
                    height: bar.height
                    color: legend.parts[index].color
                }
            }
        }
    }
    Row {
        id: legend
        x: 54
        anchors.top: bar.bottom
        anchors.topMargin: 16
        spacing: 40
        readonly property var parts: [
            { key: "games", label: "GAMES", color: theme ? theme.accent : "#1a9fff" },
            { key: "apps", label: "APPS", color: "#c78bff" },
            { key: "other", label: "OTHER", color: "#ffb13d" },
            { key: "free", label: "FREE", color: "#3d4450" }
        ]
        Repeater {
            model: legend.parts.length
            delegate: Row {
                readonly property var p: legend.parts[index]
                spacing: 10
                Rectangle { width: 14; height: 14; radius: 7; color: p.color; border.width: p.key === "free" ? 1 : 0; border.color: "#8b929a"; anchors.verticalCenter: parent.verticalCenter }
                Text { text: p.label; color: "#a0a5ab"; font.pixelSize: 17; font.family: bold.name; anchors.verticalCenter: parent.verticalCenter }
                Text { text: page.d ? page.fmt(page.d[p.key]) : ""; color: "white"; font.pixelSize: 17; font.family: bold.name; anchors.verticalCenter: parent.verticalCenter }
            }
        }
    }

    Item { // "Items 214 ———— ▼ Size on disk"
        id: sortRow
        anchors { left: parent.left; right: parent.right; top: legend.bottom; leftMargin: 54; rightMargin: 54; topMargin: 26 }
        height: 52
        readonly property bool sel: activeZone === 1 && page.activeItemIndex === 1
        Text {
            id: countText
            anchors.verticalCenter: parent.verticalCenter
            text: page.kinds[page.kind] + "  <font color='#a0a5ab'>" + page.count + "</font>"
            textFormat: Text.StyledText
            color: "white"
            font.pixelSize: 22
            font.family: bold.name
        }
        Rectangle { anchors { left: countText.right; right: sortBox.left; leftMargin: 20; rightMargin: 20; verticalCenter: parent.verticalCenter } height: 1; color: "#3d4450" }
        Rectangle {
            id: sortBox
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            width: sortText.implicitWidth + 60; height: 48; radius: 3
            color: sortRow.sel ? "white" : "#23262e"
            Text {
                id: sortText
                anchors.centerIn: parent
                text: (sortRow.sel ? "◀  " : "▼  ") + page.sorts[page.sort] + (sortRow.sel ? "  ▶" : "")
                color: sortRow.sel ? "#16181d" : "#dcdedf"
                font.pixelSize: 20
                font.family: bold.name
            }
            MouseArea { anchors.fill: parent; onClicked: { activeZone = 1; page.activeItemIndex = 1; page.handleRight() } }
        }
    }

    ListView {
        id: list
        anchors { left: parent.left; right: parent.right; top: sortRow.bottom; bottom: parent.bottom; leftMargin: 54; rightMargin: 54; topMargin: 12; bottomMargin: 56 }
        clip: true
        model: page.count
        currentIndex: page.activeItemIndex - 2
        boundsBehavior: Flickable.StopAtBounds
        highlightFollowsCurrentItem: true
        highlightMoveDuration: 140
        highlightMoveVelocity: -1
        highlightRangeMode: ListView.ApplyRange
        preferredHighlightBegin: 90
        preferredHighlightEnd: height - 90
        cacheBuffer: 400
        delegate: Rectangle {
            readonly property var it: { page.revision; return page.st ? page.st.row(index) : ({}) }
            readonly property bool sel: activeZone === 1 && list.currentIndex === index
            width: list.width; height: 90
            color: sel ? "#3d4450" : "#23262e"
            Rectangle { visible: !sel; anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 14; rightMargin: 14 } height: 1; color: "#12ffffff" }
            Rectangle { // Steam's wide picture; an app's icon sits in it
                id: pic
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                width: 139; height: 65; radius: 2
                color: "#16181d"
                clip: true
                Text { // no artwork: its first letter
                    visible: !it.image && !it.icon
                    anchors.centerIn: parent
                    text: String(it.title || "").charAt(0).toUpperCase()
                    color: "#5d6472"; font.family: extrabold.name; font.pixelSize: 34
                }
                Image {
                    anchors.fill: parent
                    source: it.image && page.visible ? theme.thumb(it.image) : ""
                    sourceSize: Qt.size(278, 130)
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                }
                Image {
                    anchors.centerIn: parent
                    width: 52; height: 52
                    source: it.icon || ""
                    sourceSize: Qt.size(104, 104)
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                }
            }
            Column {
                anchors { left: pic.right; right: sizeText.left; leftMargin: 20; rightMargin: 20; verticalCenter: parent.verticalCenter }
                spacing: 7
                Text { width: parent.width; text: it.title || ""; color: "white"; font.pixelSize: 24; font.family: bold.name; elide: Text.ElideRight }
                Text { width: parent.width; text: it.title === undefined ? "" : page.played(it) + "   ·   " + it.system; color: sel ? "#c7ccd3" : "#a0a5ab"; font.pixelSize: 16; font.family: bold.name; elide: Text.ElideRight }
            }
            Text {
                id: sizeText
                anchors { right: parent.right; rightMargin: 22; verticalCenter: parent.verticalCenter }
                text: page.fmt(it.size || 0)
                color: "white"
                font.pixelSize: 22
                font.family: bold.name
            }
            MouseArea {
                anchors.fill: parent
                onClicked: {
                    activeZone = 1
                    page.activeItemIndex = index + 2
                    page.openItem(it)
                }
            }
        }
        Text {
            anchors.centerIn: parent
            visible: page.count === 0
            text: page.measuring ? "Measuring your games and apps…" : "Nothing here"
            color: "#8b929a"
            font.pixelSize: 24
            font.family: bold.name
        }
    }

    Rectangle { // Android gives the apps' data only with usage access
        visible: !!page.st && !page.st.busy && !page.st.exactApps && page.kind !== 1 && page.count > 0
        anchors { right: parent.right; rightMargin: 54; verticalCenter: legend.verticalCenter }
        width: hint.implicitWidth + 32; height: 40; radius: 3
        color: "#23262e"
        Text { id: hint; anchors.centerIn: parent; text: "App sizes without their data  ·  tap to allow"; color: "#a0a5ab"; font.pixelSize: 16; font.family: bold.name }
        MouseArea { anchors.fill: parent; onClicked: page.st.allowUsageAccess() }
    }

    ChoiceMenu { id: menu; onClosed: goToZone(1) }
}
