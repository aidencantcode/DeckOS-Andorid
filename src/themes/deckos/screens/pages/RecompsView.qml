// DECKOS: the Store's Recomps tab. deckos.recomps holds the ports (Recomps.h), deckos.updates installs them.
// On top the selected port's own artwork, name and what it is; under it shelves of covers: installed,
// popular, new, then by console. A opens a port's page (install, open, its project), Y searches.
import QtQuick 2.15
import "../settings/parts"

FocusScope {
    id: view
    property var theme

    readonly property var u: (typeof deckos !== "undefined" && deckos) ? deckos.updates : null
    readonly property var rc: (typeof deckos !== "undefined" && deckos) ? deckos.recomps : null
    readonly property bool pageOpen: visible && detail.visible
    property string query: ""
    property int revision: 0 // something was installed or removed

    readonly property var shelves: {
        revision
        var all = rc ? rc.items : [], out = [], i
        if (all.length === 0) return out
        if (query !== "") {
            var q = query.toLowerCase()
            var hits = all.filter(function (it) { return (it.name + " " + it.game + " " + it.system).toLowerCase().indexOf(q) !== -1 })
            // rows of the width of the screen, so nothing hides far to the right
            for (i = 0; i < hits.length && i < 64; i += 8)
                out.push({ title: i === 0 ? "Results for \"" + query + "\"  (" + hits.length + ")" : "", items: hits.slice(i, i + 8) })
            if (!hits.length) out.push({ title: "Nothing called \"" + query + "\"  ·  Y searches again", items: [] })
            return out
        }
        var have = u ? u.installedRecomps() : []
        var mine = all.filter(function (it) { return have.indexOf(it.id) !== -1 })
        if (mine.length) out.push({ title: "Installed", items: mine })
        out.push({ title: "Popular right now", items: all.slice(0, 20) })
        var fresh = all.slice().sort(function (a, b) { return a.released < b.released ? 1 : a.released > b.released ? -1 : 0 })
        out.push({ title: "Just updated", items: fresh.slice(0, 20) })
        var by = {}, order = []
        for (i = 0; i < all.length; i++) {
            var s = all[i].system || "Other"
            if (!by[s]) { by[s] = []; order.push(s) }
            by[s].push(all[i])
        }
        order.sort(function (a, b) { return by[b].length - by[a].length })
        for (i = 0; i < order.length; i++)
            out.push({ title: order[i] + "  (" + by[order[i]].length + ")", items: by[order[i]] })
        return out
    }
    property int shelf: 0
    property int column: 0
    readonly property var picked: shelves[shelf] && shelves[shelf].items[column] ? shelves[shelf].items[column] : null
    onShelvesChanged: {
        shelf = Math.max(0, Math.min(shelf, shelves.length - 1))
        column = Math.max(0, Math.min(column, (shelves[shelf] ? shelves[shelf].items.length : 1) - 1))
    }
    // the artwork on top follows a moment after the selection: no download for every cover passed
    property var shown: null
    onPickedChanged: if (!shown) shown = picked; else showTimer.restart()
    Timer { id: showTimer; interval: 220; onTriggered: view.shown = view.picked }

    Connections {
        target: view.u
        function onInstalledChanged() { view.revision++ }
    }

    function sound(s) { try { s.stop(); s.play() } catch (e) {} }
    function open(it) { if (it) { sound(sAccept); detail.open(it) } }
    // from a game's Community tab: that port's page at once
    function openPending() {
        if (!theme || theme.pendingPort === "" || !rc) return
        var it = rc.item(theme.pendingPort)
        if (it.id) { theme.pendingPort = ""; detail.open(it) }
    }
    onActiveFocusChanged: if (activeFocus && detail.visible && !detail.activeFocus) detail.forceActiveFocus()

    Keys.onPressed: {
        var n = shelves[shelf] ? shelves[shelf].items.length : 0
        if (event.key === Qt.Key_Left) { if (column > 0) { column--; sound(sNav) } event.accepted = true }
        else if (event.key === Qt.Key_Right) { if (column < n - 1) { column++; sound(sNav) } event.accepted = true }
        else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
            var to = shelf + (event.key === Qt.Key_Up ? -1 : 1)
            if (to >= 0 && to < shelves.length) {
                // straight up or down: the cover above this one, not the shelf's first
                var x = column - Math.round((list.itemAtIndex(shelf) ? list.itemAtIndex(shelf).scrolled : 0))
                shelf = to
                var it = list.itemAtIndex(to)
                column = Math.max(0, Math.min(shelves[to].items.length - 1, x + (it ? Math.round(it.scrolled) : 0)))
                sound(sNav)
            }
            event.accepted = true
        }
        else if (event.isAutoRepeat) return
        else if (api.keys.isAccept(event)) { open(picked); event.accepted = true }
        else if (api.keys.isFilters(event)) { search.open(query); event.accepted = true }
        else if (api.keys.isDetails(event)) { if (picked && u) u.openPage(picked.id); event.accepted = true }
        else if (api.keys.isCancel(event) && query !== "") { query = ""; shelf = 0; column = 0; sound(sBack); event.accepted = true }
    }

    // ---- the selected one ----
    Item {
        id: top
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 500
        Image {
            id: hero
            anchors.fill: parent
            source: view.shown ? (view.shown.hero || view.shown.grid || "") : ""
            sourceSize: Qt.size(1920, 620)
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            opacity: status === Image.Ready ? 0.75 : 0
            Behavior on opacity { NumberAnimation { duration: 180 } }
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: "#8c0F1318" }
                GradientStop { position: 0.35; color: "#260F1318" }
                GradientStop { position: 1; color: "#0F1318" }
            }
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "#d90F1318" }
                GradientStop { position: 0.6; color: "#000F1318" }
            }
        }
        Column {
            visible: !!view.shown
            anchors { left: parent.left; leftMargin: 60; bottom: parent.bottom; bottomMargin: 36 }
            width: Math.min(900, parent.width * 0.5)
            spacing: 10
            Text { width: parent.width; text: view.shown ? view.shown.name : ""; color: "white"; elide: Text.ElideRight; font.family: extrabold.name; font.pixelSize: 44 }
            Text {
                width: parent.width
                text: view.shown ? [view.shown.game, view.shown.system, view.shown.size].filter(function (s) { return !!s }).join("   ·   ") : ""
                color: "#b8bcbf"; elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 20
            }
            Text {
                width: parent.width
                text: view.shown ? (view.shown.blurb || view.shown.about) : ""
                color: "#dcdedf"; wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 19
            }
        }
        Rectangle {
            anchors { right: parent.right; rightMargin: 60; bottom: parent.bottom; bottomMargin: 40 }
            width: searchText.implicitWidth + 40; height: 42; radius: 3
            color: "#cc23262e"
            Text { id: searchText; anchors.centerIn: parent; text: view.query === "" ? "Y   Search" : "Y   " + view.query; color: "#dcdedf"; font.family: bold.name; font.pixelSize: 18 }
            MouseArea { anchors.fill: parent; onClicked: search.open(view.query) }
        }
    }

    // ---- the shelves ----
    ListView {
        id: list
        anchors { left: parent.left; right: parent.right; top: top.bottom; bottom: parent.bottom }
        clip: true
        model: view.shelves.length
        currentIndex: view.shelf
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 180
        highlightMoveVelocity: -1
        highlightRangeMode: ListView.StrictlyEnforceRange
        preferredHighlightBegin: 0
        preferredHighlightEnd: 10
        cacheBuffer: 400
        delegate: Item {
            id: shelfItem
            readonly property var s: view.shelves[index] || ({ title: "", items: [] })
            readonly property bool onIt: view.shelf === index
            readonly property int shelfIndex: index
            readonly property real scrolled: covers.contentX / 212
            width: list.width
            height: 390
            Text {
                x: 60
                text: s.title
                color: onIt ? "white" : "#a0a5ab"
                font.family: bold.name
                font.pixelSize: 22
            }
            ListView {
                id: covers
                anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: 38; leftMargin: 54; rightMargin: 54 }
                height: 330
                orientation: ListView.Horizontal
                model: s.items.length
                currentIndex: onIt ? view.column : -1
                boundsBehavior: Flickable.StopAtBounds
                highlightMoveDuration: 140
                highlightMoveVelocity: -1
                highlightRangeMode: ListView.ApplyRange
                preferredHighlightBegin: 0
                preferredHighlightEnd: width - 60
                cacheBuffer: 424
                delegate: Item {
                    readonly property var it: shelfItem.s.items[index] || ({})
                    readonly property bool sel: shelfItem.onIt && view.column === index && view.activeFocus
                    width: 212; height: 330
                    Rectangle {
                        anchors { fill: parent; margins: 6 }
                        color: "#23262e"
                        scale: sel ? 1.03 : 1
                        Behavior on scale { NumberAnimation { duration: 100 } }
                        Text { // until the cover is there, or when there is none
                            visible: cover.status !== Image.Ready
                            anchors { fill: parent; margins: 12 }
                            text: it.name || ""
                            color: "#8b929a"; wrapMode: Text.WordWrap
                            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                            font.family: bold.name; font.pixelSize: 20
                        }
                        Image {
                            id: cover
                            anchors.fill: parent
                            source: it.cover || ""
                            sourceSize: Qt.size(300, 450)
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                        }
                        Rectangle { anchors { fill: parent; margins: -4 } visible: sel; color: "transparent"; border.width: 4; border.color: "white" }
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            view.forceActiveFocus()
                            if (view.shelf === shelfItem.shelfIndex && view.column === index) { view.open(it); return }
                            view.shelf = shelfItem.shelfIndex; view.column = index
                            view.sound(sNav)
                        }
                    }
                }
            }
        }
        footer: Item {
            width: list.width; height: 150
            Column {
                x: 60; spacing: 8
                Text { text: "List: " + (view.rc ? view.rc.source : "") + ". Every download comes from the project's own GitHub release, and its signature is checked."; color: "#67707b"; font.family: bold.name; font.pixelSize: 17 }
                Text {
                    text: "More ports for handhelds: handheldports.com"
                    color: "#67707b"; font.family: bold.name; font.pixelSize: 17
                    MouseArea { anchors.fill: parent; onClicked: Qt.openUrlExternally("https://handheldports.com/") }
                }
            }
        }
    }

    Column { // loading, offline
        anchors.centerIn: parent
        visible: view.shelves.length === 0
        spacing: 18
        SteamSpinner { anchors.horizontalCenter: parent.horizontalCenter; visible: !view.rc || view.rc.state !== "error"; width: 70; height: 70 }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: view.rc && view.rc.state === "error" ? "The list of ports couldn't be loaded. Check the connection, then tap here" : "Getting the list of ports…"
            color: "#8b929a"; font.family: bold.name; font.pixelSize: 24
            MouseArea { anchors.fill: parent; onClicked: if (view.rc) view.rc.load(true) }
        }
    }

    RecompPage {
        id: detail
        anchors { fill: parent; bottomMargin: -95 }
        theme: view.theme
        onClosed: view.forceActiveFocus()
    }
    Connections { target: view.rc; function onChanged() { view.openPending() } }
    TextEntry {
        id: search
        anchors.bottomMargin: -95
        z: 50
        title: "Search the ports"
        hint: "A game, a project or a console"
        onAccepted: { view.query = text.trim(); view.shelf = 0; view.column = 0; view.forceActiveFocus() }
    }
}
