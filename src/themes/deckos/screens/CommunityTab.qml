// DECKOS: the game page's COMMUNITY tab (was YOUR STUFF): what players share about this game. Shelves with
// videos and trailers, players' screenshots from the game's Steam hub, the native ports the Store has of it,
// the official pictures, artwork, guides, news, and the owner's own screenshots. deckos.community finds and
// keeps all of it (Community.h). A opens things full screen (CommunityViewer.qml), Y brings other screenshots.
import QtQuick 2.15

FocusScope {
    id: tab
    property var game: null
    property bool active: false          // the tab is open
    signal leave()                       // up from the first shelf
    signal reveal(real y, real h)        // the page scrolls this part into view
    signal view(var items, int index)
    signal openMedia()

    readonly property var dk: (typeof deckos !== "undefined" && deckos) ? deckos : null
    readonly property var c: dk ? dk.community : null
    readonly property var page: c && c.page && c.page.game === game ? c.page : ({})
    readonly property bool loading: page.state === undefined || page.state === "loading"
    height: column.height

    function start() { if (active && game && c) { c.load(game); if (dk.recomps) dk.recomps.load() } }
    onActiveChanged: { start(); readOwn() }
    onGameChanged: { shelf = 0; column_ = 0; own = []; ownOf = null; start(); readOwn() }
    property var own: []
    property var ownOf: null
    function readOwn() { // lists folders: once per game, when the tab is open
        if (!active || !game || !dk || ownOf === game) return
        ownOf = game
        var out = [], list = dk.gameScreenshots(game, 12)
        for (var i = 0; i < list.length; i++) out.push({ type: "screenshot", author: "You", thumb: theme.thumb(list[i].url), image: list[i].url, full: list[i].url })
        var scraped = game.assets && game.assets.screenshots ? game.assets.screenshots : []
        for (i = 0; i < scraped.length && out.length < 16; i++) out.push({ type: "screenshot", author: "", thumb: theme.thumb(scraped[i]), image: scraped[i], full: scraped[i] })
        own = out
    }

    function norm(s) { return String(s || "").replace(/[\(\[][^\)\]]*[\)\]]/g, "").toLowerCase().replace(/,? the\b|\bthe /g, "").replace(/[^a-z0-9]/g, "") }
    readonly property var ports: {
        var all = active && dk && dk.recomps ? dk.recomps.items : [], out = [], name = game ? norm(game.title) : ""
        if (name.length < 3) return out
        for (var i = 0; i < all.length && out.length < 12; i++)
            if (norm(all[i].game) === name) out.push({ type: "port", id: all[i].id, title: all[i].name, author: "Runs natively  ·  " + all[i].size, thumb: all[i].grid || all[i].hero, image: all[i].grid || all[i].hero })
        return out
    }

    readonly property var shelves: {
        var p = page, out = []
        function put(title, kind, items) { if (items && items.length) out.push({ title: title, kind: kind, items: items }) }
        put("Videos and trailers", "wide", (p.trailers || []).slice(0, 4).concat(p.videos || []))
        var shots = p.shots || [], half = shots.length > 10 ? Math.ceil(shots.length / 2) : shots.length
        put("Screenshots from players", "big", shots.slice(0, half))
        put("", "wide", shots.slice(half))
        put("Native ports of this game", "wide", ports)
        put("Your screenshots", "wide", own)
        put("Artwork", "hero", p.art)
        put("Official screenshots", "wide", p.official)
        put("Guides and walkthroughs", "text", p.guides)
        put("News", "text", p.news)
        var name = game ? game.title.replace(/[\(\[][^\)\]]*[\)\]]/g, "").trim() : ""
        var links = []
        function yt(what) { return "https://www.youtube.com/results?search_query=" + encodeURIComponent(name + " " + what) }
        links.push({ type: "link", title: "Gameplay on YouTube", url: yt("gameplay") })
        links.push({ type: "link", title: "Walkthroughs on YouTube", url: yt("walkthrough") })
        links.push({ type: "link", title: "Fan ports and remakes", url: yt("fan port remake pc android") })
        if (p.link) links.push({ type: "link", title: "Steam community", url: p.link })
        links.push({ type: "media", title: "All your media" })
        put("More", "link", links)
        return out
    }
    property int shelf: 0
    property int column_: 0
    onShelvesChanged: {
        shelf = Math.min(shelf, shelves.length - 1)
        if (shelves[shelf]) column_ = Math.min(column_, shelves[shelf].items.length - 1)
    }
    readonly property var sizes: ({ big: [640, 360], wide: [426, 240], hero: [620, 200], text: [520, 210], link: [340, 84] })

    function sound(s) { try { s.stop(); s.play() } catch (e) {} }
    function show() {
        var it = repeater.itemAt(shelf)
        if (it) reveal(it.y, it.height)
    }
    function enter() { forceActiveFocus(); show() }
    function more() { if (c && page.appid && !loading) { c.load(game, true); sound(sAccept) } }
    function open(s, i) {
        var it = shelves[s] ? shelves[s].items[i] : null
        if (!it) return
        sound(sAccept)
        if (it.type === "link") Qt.openUrlExternally(it.url)
        else if (it.type === "media") openMedia()
        else if (it.type === "video" && it.videoId) dk.web.playVideo(it.videoId, it.title || "", it.link || "")
        else if (it.type === "port") { theme.pendingPort = it.id; theme.openPage(2) }
        else view(shelves[s].items, i)
    }

    Keys.onPressed: {
        var n = shelves[shelf] ? shelves[shelf].items.length : 0
        if (event.key === Qt.Key_Left) { if (column_ > 0) { column_--; sound(sNav) } event.accepted = true }
        else if (event.key === Qt.Key_Right) { if (column_ < n - 1) { column_++; sound(sNav) } event.accepted = true }
        else if (event.key === Qt.Key_Up) {
            if (shelf > 0) { shelf--; column_ = Math.min(column_, shelves[shelf].items.length - 1); show() } else leave()
            sound(sNav)
            event.accepted = true
        }
        else if (event.key === Qt.Key_Down) {
            if (shelf < shelves.length - 1) { shelf++; column_ = Math.min(column_, shelves[shelf].items.length - 1); show(); sound(sNav) }
            event.accepted = true
        }
        else if (event.isAutoRepeat) return
        else if (api.keys.isAccept(event)) { open(shelf, column_); event.accepted = true }
        else if (api.keys.isFilters(event)) { more(); event.accepted = true }
        else if (api.keys.isCancel(event)) { leave(); sound(sBack); event.accepted = true }
    }

    Column {
        id: column
        width: parent.width
        spacing: 22

        Item {
            width: parent.width; height: 34
            Text { id: heading; text: "Community"; color: "white"; font.family: extrabold.name; font.pixelSize: 26 }
            Text {
                anchors { left: heading.right; leftMargin: 18; right: hint.left; rightMargin: 16; baseline: heading.baseline }
                text: tab.loading ? "Looking around…" : page.appid ? "From the Steam community of " + page.name : "This game has no Steam community of its own"
                color: "#8b929a"; elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 17
            }
            Text {
                id: hint
                visible: !!page.appid
                anchors { right: parent.right; baseline: heading.baseline }
                text: "Y  other screenshots"
                color: "#8b929a"; font.family: bold.name; font.pixelSize: 17
                MouseArea { anchors { fill: parent; margins: -16 } onClicked: tab.more() }
            }
        }

        Repeater {
            id: repeater
            model: tab.shelves.length
            delegate: Column {
                id: shelfItem
                readonly property var s: tab.shelves[index] || ({ title: "", kind: "wide", items: [] })
                readonly property int shelfIndex: index
                readonly property bool on: tab.activeFocus && tab.shelf === index
                readonly property var size: tab.sizes[s.kind]
                width: column.width
                spacing: 12
                Text { visible: text !== ""; text: s.title; color: on ? "white" : "#b8bcbf"; font.family: bold.name; font.pixelSize: 21 }
                ListView {
                    id: list
                    x: -6
                    width: parent.width + 12
                    height: size[1] + 12
                    orientation: ListView.Horizontal
                    model: s.items.length
                    currentIndex: tab.shelf === shelfItem.shelfIndex ? tab.column_ : 0
                    boundsBehavior: Flickable.StopAtBounds
                    highlightMoveDuration: 140
                    highlightMoveVelocity: -1
                    highlightRangeMode: ListView.ApplyRange
                    preferredHighlightBegin: 0
                    preferredHighlightEnd: width
                    cacheBuffer: 500
                    clip: true
                    delegate: Item {
                        id: cardItem
                        readonly property var it: shelfItem.s.items[index] || ({})
                        readonly property bool sel: shelfItem.on && tab.column_ === index
                        readonly property bool textual: shelfItem.s.kind === "text"
                        readonly property bool link: shelfItem.s.kind === "link"
                        width: shelfItem.size[0] + 14
                        height: shelfItem.size[1] + 12
                        Rectangle {
                            id: card
                            x: 6; y: 6
                            width: shelfItem.size[0]; height: shelfItem.size[1]
                            color: cardItem.link ? (sel ? "white" : "#23262e") : sel ? "#3d4450" : "#23262e"
                            clip: true

                            Image {
                                id: pic
                                visible: !cardItem.link
                                width: cardItem.textual ? 170 : parent.width
                                height: parent.height
                                source: cardItem.link || !tab.active ? "" : shelfItem.s.kind === "big" ? (it.image || it.thumb || "") : (it.thumb || it.image || "")
                                sourceSize: Qt.size(card.width, 0)
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                                opacity: status === Image.Ready ? 1 : 0
                                Behavior on opacity { NumberAnimation { duration: 150 } }
                            }
                            // pictures: who, on a soft shade at the bottom
                            Rectangle {
                                visible: !cardItem.link && !cardItem.textual && caption.text !== ""
                                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                                height: 84
                                gradient: Gradient { GradientStop { position: 0; color: "#00000000" } GradientStop { position: 1; color: "#d9000000" } }
                            }
                            Text {
                                id: caption
                                visible: !cardItem.link && !cardItem.textual
                                anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 14 }
                                text: [it.title || "", it.author || ""].filter(function (s) { return s !== "" }).join("  ·  ")
                                color: "white"; elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 17
                            }
                            Rectangle { // play
                                visible: it.type === "video" || it.type === "trailer"
                                anchors.centerIn: parent
                                width: 74; height: 74; radius: 37
                                color: sel ? theme.accent : "#99000000"
                                Text { anchors { centerIn: parent; horizontalCenterOffset: 4 } text: "▶"; color: "white"; font.pixelSize: 32 }
                            }
                            Column {
                                visible: cardItem.textual
                                anchors { left: pic.right; right: parent.right; margins: 18; verticalCenter: parent.verticalCenter }
                                spacing: 8
                                Text { width: parent.width; text: it.title || ""; color: "white"; wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 20 }
                                Text { width: parent.width; text: it.text || ""; color: "#a0a5ab"; wrapMode: Text.WordWrap; maximumLineCount: 4; elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 16 }
                                Text { width: parent.width; text: [it.author || "", it.date ? Qt.formatDate(new Date(it.date), "MMM d, yyyy") : ""].filter(function (s) { return s !== "" }).join("  ·  "); color: "#67707b"; elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 15 }
                            }
                            Text {
                                visible: cardItem.link
                                anchors.centerIn: parent
                                text: it.title || ""
                                color: sel ? "#0e141b" : "#dcdedf"; font.family: bold.name; font.pixelSize: 20
                            }
                        }
                        Rectangle { anchors { fill: card; margins: -4 } visible: sel && !cardItem.link; color: "transparent"; border.width: 4; border.color: "white" }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                var again = cardItem.sel
                                tab.forceActiveFocus()
                                tab.shelf = shelfItem.shelfIndex; tab.column_ = index
                                if (again || cardItem.link) tab.open(tab.shelf, index); else tab.sound(sNav)
                            }
                        }
                    }
                }
            }
        }
    }
}
