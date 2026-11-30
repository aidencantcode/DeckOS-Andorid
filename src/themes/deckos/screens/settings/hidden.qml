// DECKOS: Settings › Library › Hidden apps - the games and apps hidden from Properties › Delete / Hide and
// the collections hidden in Settings › Collections. A shows one again (deckos.collections, UserCollections.h).
import QtQuick 2.15
import "parts"

DeckSettingsPage {
    id: hiddenPage
    title: "Hidden apps"

    readonly property var colls: (typeof deckos !== "undefined" && deckos) ? deckos.collections : null
    property int revision: 0
    property string message: ""

    Connections {
        target: hiddenPage.colls
        function onListChanged() { hiddenPage.revision++ }
        function onHiddenGamesChanged() { hiddenPage.revision++ }
    }

    function buildRows() {
        var r = []
        if (!colls) return [{ type: "info", label: "Not available" }]
        if (message !== "") r.push({ type: "info", label: message })

        var games = colls.hiddenGames()
        r.push({ type: "section", label: games.length > 0 ? "Games and apps  ·  " + games.length : "Games and apps" })
        if (games.length === 0)
            r.push({ type: "info", label: "None hidden", desc: "Hide one in its Properties › Delete / Hide" })
        for (var i = 0; i < games.length; i++) {
            (function (g) {
                r.push({ type: "button", label: g.title || g.key, value: "Show",
                         desc: (g.collection ? g.collection + "  ·  " : "") + "A: show it in DeckOS again",
                         activate: function () { hiddenPage.colls.unhideGame(g.key); hiddenPage.message = g.title + " is back - the library reloads" } })
            })(games[i])
        }

        var all = colls.allCollections().filter(function (c) { return c.hidden })
        r.push({ type: "section", label: all.length > 0 ? "Collections  ·  " + all.length : "Collections" })
        if (all.length === 0)
            r.push({ type: "info", label: "None hidden", desc: "Hide one in Settings › Collections" })
        for (var c = 0; c < all.length; c++) {
            (function (coll) {
                r.push({ type: "button", label: coll.name, value: "Show",
                         desc: (coll.count === 1 ? "1 game" : coll.count + " games") + "  ·  A: show it in the Library again",
                         activate: function () { hiddenPage.colls.setHidden(coll.name, false); hiddenPage.message = coll.name + " is back" } })
            })(all[c])
        }
        return r
    }

    rows: (revision, message, buildRows())
}
