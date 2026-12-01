// DECKOS: Settings › Library › Hidden apps - the games and apps hidden from Properties › Delete / Hide, the
// ones whose collections are all hidden, and the hidden collections. Showing a game again asks which visible
// collection it goes in (deckos.collections, UserCollections.h).
import QtQuick 2.15
import "parts"

DeckSettingsPage {
    id: hiddenPage
    title: picking ? "Show " + (picking.title || "it") + " in…" : "Hidden apps"

    readonly property var colls: (typeof deckos !== "undefined" && deckos) ? deckos.collections : null
    property int revision: 0
    property string message: ""
    property var picking: null   // the hidden game being shown again: { key, title, collection, byCollection }

    Connections {
        target: hiddenPage.colls
        function onListChanged() { hiddenPage.revision++ }
        function onHiddenGamesChanged() { hiddenPage.revision++ }
    }

    backHandler: function () {
        if (!picking) return false
        picking = null
        activeItemIndex = 0
        return true
    }

    function showIn(name) {
        var g = picking
        var err = colls.showInCollection(g.key, name)
        if (err !== "") { message = err; return }
        picking = null
        activeItemIndex = 0
        message = (g.title || "It") + " is back in " + name + " - the library reloads"
    }

    function pickerRows() {
        var r = []
        if (message !== "") r.push({ type: "info", label: message })
        r.push({ type: "info", label: "Pick a collection", desc: "It shows in All games, Home and this collection again" })
        r.push({ type: "button", label: "New collection…", value: "+",
                 activate: function () { newCollEntry.open("") } })
        var shown = colls.allCollections().filter(function (c) { return !c.hidden })
        r.push({ type: "section", label: "Your collections" })
        for (var i = 0; i < shown.length; i++) {
            (function (c) {
                r.push({ type: "button", label: c.name, value: c.count === 1 ? "1 game" : c.count + " games",
                         activate: function () { hiddenPage.showIn(c.name) } })
            })(shown[i])
        }
        return r
    }

    function buildRows() {
        var r = []
        if (!colls) return [{ type: "info", label: "Not available" }]
        if (picking) return pickerRows()
        if (message !== "") r.push({ type: "info", label: message })

        var games = colls.hiddenGames()
        r.push({ type: "section", label: games.length > 0 ? "Games and apps  ·  " + games.length : "Games and apps" })
        if (games.length === 0)
            r.push({ type: "info", label: "None hidden", desc: "Hide one in its Properties › Delete / Hide, or hide all its collections" })
        for (var i = 0; i < games.length; i++) {
            (function (g) {
                r.push({ type: "button", label: g.title || g.key, value: "Show",
                         desc: (g.byCollection ? "Only in hidden collections: " + g.collection : (g.collection ? g.collection + "  ·  hidden by you" : "Hidden by you"))
                               + "  ·  A: pick a collection to show it in",
                         activate: function () { hiddenPage.message = ""; hiddenPage.picking = g; hiddenPage.activeItemIndex = 0 } })
            })(games[i])
        }

        var all = colls.allCollections().filter(function (c) { return c.hidden })
        r.push({ type: "section", label: all.length > 0 ? "Collections  ·  " + all.length : "Collections" })
        if (all.length === 0)
            r.push({ type: "info", label: "None hidden", desc: "Hide one in Settings › Collections" })
        for (var c = 0; c < all.length; c++) {
            (function (coll) {
                r.push({ type: "button", label: coll.name, value: "Show",
                         desc: (coll.count === 1 ? "1 game" : coll.count + " games") + "  ·  A: show it and its games again",
                         activate: function () { hiddenPage.colls.setHidden(coll.name, false); hiddenPage.message = coll.name + " is back - the library reloads" } })
            })(all[c])
        }
        return r
    }

    rows: (revision, message, picking, buildRows())

    TextEntry {
        id: newCollEntry
        title: "New collection's name"
        hint: "The game goes in it and shows again"
        maxLength: 60
        onAccepted: {
            var name = text.trim()
            if (name !== "" && hiddenPage.picking) hiddenPage.showIn(name)
            goToZone(1)
        }
    }
}
