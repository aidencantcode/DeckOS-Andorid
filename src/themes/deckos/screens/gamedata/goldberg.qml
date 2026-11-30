// DECKOS: a Steam / Windows game's Properties › GoldBerg - offline Steam achievements for this game.
// Its .steam / .desktop file is only a shortcut, so the game's own folder is picked here; DeckOS looks
// for its steam_api dlls and its Steam app id, then installs GoldBerg (the fork, recommended, or the
// original), keeps the game's own GoldBerg (repacks), or removes it again. deckos.goldberg (Goldberg.h).
import QtQuick 2.15
import "../settings/parts"

DeckSettingsPage {
    id: gbGame
    title: "GoldBerg"

    readonly property var game: (typeof theme !== "undefined" && theme) ? theme.currentGame : null
    readonly property var gb: (typeof deckos !== "undefined" && deckos) ? deckos.goldberg : null
    property var info: ({})
    property string message: ""
    property var suggestions: []
    property bool searching: false

    function refresh() { info = (gb && game) ? gb.gameInfo(game) : ({}) }
    Component.onCompleted: refresh()
    onGameChanged: refresh() // the theme hands the game over after this page is created

    Connections {
        target: gbGame.gb
        function onGameChanged(g) { if (g === gbGame.game) gbGame.refresh() }
        function onFinished(g, ok, text) { if (g === gbGame.game) { gbGame.message = text; gbGame.refresh() } }
        function onAppIdsFound(g, results) {
            if (g !== gbGame.game) return
            gbGame.searching = false
            gbGame.suggestions = results
            if (results.length === 0) gbGame.message = "Steam's store has no game called that - type its app id instead"
        }
    }

    readonly property var kindNames: ({ steam: "Steam's own", fork: "GoldBerg (fork)", legacy: "GoldBerg (original)", other: "another Steam emulator" })
    readonly property var sourceNames: ({ "steam_appid.txt": "From the game's steam_appid.txt", "the .steam file": "From its .steam file",
                                          you: "Set by you" })

    function buildRows() {
        var r = []
        var i = info || {}
        r.push({ type: "info", label: "Offline Steam achievements",
                 desc: "GoldBerg takes the place of the game's steam_api.dll and records its achievements - on this device only" })
        if (message !== "") r.push({ type: "info", label: message })
        if (gb && gb.busy) r.push({ type: "info", label: gb.status, value: gb.progress >= 0 ? Math.round(gb.progress * 100) + " %" : "" })

        r.push({ type: "section", label: "The game's folder" })
        r.push({ type: "button", label: "Game folder", accent: !i.folderFound,
                 value: i.folder ? i.folder.split("/").pop() : "Not set",
                 desc: i.folder ? (i.folderFound ? i.folder : "Not there any more: " + i.folder)
                                : "The folder with the game's .exe - its .steam / .desktop file is only a shortcut",
                 activate: function () { folderPicker.open() } })
        if (i.folderFound) {
            var dlls = i.dlls || []
            var kinds = []
            for (var d = 0; d < dlls.length; d++) {
                var k = gbGame.kindNames[dlls[d].kind] || dlls[d].kind
                if (kinds.indexOf(k) < 0) kinds.push(k)
            }
            r.push({ type: "info", label: dlls.length === 0 ? "No steam_api.dll in this folder" : (dlls.length === 1 ? "1 steam_api dll" : dlls.length + " steam_api dlls"),
                     desc: dlls.length === 0 ? "GoldBerg goes where the game's steam_api.dll / steam_api64.dll is: pick the game's own folder"
                                             : (i.installed ? "Now: " : "The game has: ") + kinds.join(", ") })
        }

        r.push({ type: "section", label: "Steam app id" })
        r.push({ type: "button", label: "App id", value: i.appid || "Unknown",
                 desc: i.appid ? (gbGame.sourceNames[i.appidSource] || "") + "  ·  store.steampowered.com/app/" + i.appid
                               : "Needed: the number in the game's Steam store link",
                 activate: function () { appIdEntry.open(i.appid || "") } })
        r.push({ type: "button", label: searching ? "Looking it up…" : "Find it on Steam",
                 desc: "Searches Steam's store for \"" + (game ? game.title : "") + "\"",
                 enabled: function () { return !gbGame.searching },
                 activate: function () { gbGame.searching = true; gbGame.message = ""; gbGame.suggestions = []; gbGame.gb.findAppId(gbGame.game) } })
        for (var s = 0; s < suggestions.length; s++) {
            (function (sg) {
                r.push({ type: "button", label: "Use " + sg.id, desc: sg.name,
                         activate: function () { gbGame.gb.setGameAppId(gbGame.game, sg.id); gbGame.suggestions = [] } })
            })(suggestions[s])
        }

        var ready = i.folderFound && (i.dlls || []).length > 0 && !!i.appid
        var busy = gb && gb.busy
        if (!i.installed) {
            r.push({ type: "section", label: "Install" })
            r.push({ type: "button", label: "Install GoldBerg (fork)", accent: true, tags: [{ text: "Recommended", color: "#2F6A3A" }],
                     desc: ready ? "The maintained build. The game's own files are kept and come back with Remove"
                                 : "Pick the game's folder and its app id first",
                     enabled: function () { return ready && !busy },
                     activate: function () { gbGame.message = ""; gbGame.gb.install(gbGame.game, "fork") } })
            r.push({ type: "button", label: "Install the original GoldBerg (legacy)",
                     desc: "For a game the fork doesn't run",
                     enabled: function () { return ready && !busy },
                     activate: function () { gbGame.message = ""; gbGame.gb.install(gbGame.game, "legacy") } })
            if (i.gameKind === "fork" || i.gameKind === "legacy")
                r.push({ type: "button", label: "Keep the game's own GoldBerg",
                         desc: "It already has one (a repack): DeckOS only adds its save folder and achievement list",
                         enabled: function () { return ready && !busy },
                         activate: function () { gbGame.message = ""; gbGame.gb.install(gbGame.game, "existing") } })
        } else {
            r.push({ type: "section", label: "GoldBerg" })
            r.push({ type: "info", label: i.variant === "legacy" ? "The original GoldBerg" : i.variant === "existing" ? "The game's own GoldBerg" : "GoldBerg (fork)",
                     tags: [{ text: "Installed", color: "#2F6A3A" }], value: i.version || "" })
            r.push({ type: "info", label: "Achievements",
                     value: i.total > 0 ? i.earned + " / " + i.total : "",
                     desc: i.total > 0 ? "In the game's ACHIEVEMENTS tab; a popup shows as you earn one"
                           : (i.keySet ? "No list yet: get it from Steam below"
                                       : "No list yet: add a Steam Web API key in Settings › GoldBerg, then get it below") })
            r.push({ type: "button", label: "Get the achievement list from Steam",
                     desc: i.definitionsInGame && i.total > 0 ? "Replaces DeckOS's copy (the game's own list stays)" : "Names, descriptions and icons, with your Steam Web API key",
                     enabled: function () { return !busy && !!i.keySet },
                     activate: function () { gbGame.message = ""; gbGame.gb.refreshDefinitions(gbGame.game) } })
            if (i.variant !== "legacy")
                r.push({ type: "button", label: "Switch to the original GoldBerg (legacy)", desc: "If the game doesn't start with this one",
                         enabled: function () { return !busy }, activate: function () { gbGame.gb.install(gbGame.game, "legacy") } })
            if (i.variant !== "fork")
                r.push({ type: "button", label: "Switch to the fork", desc: "The maintained build",
                         enabled: function () { return !busy }, activate: function () { gbGame.gb.install(gbGame.game, "fork") } })
            r.push({ type: "button", label: "Remove GoldBerg",
                     desc: "Puts the game's own steam_api dlls and settings back. Its saves and achievements stay in steam_saves",
                     enabled: function () { return !busy },
                     activate: function () { gbGame.gb.remove(gbGame.game) } })
        }
        return r
    }

    rows: (info, message, suggestions, searching, gb ? [gb.busy, gb.status, gb.progress] : null, buildRows())

    TextEntry {
        id: appIdEntry
        title: "Steam app id"
        hint: "The number in the game's store link: store.steampowered.com/app/620 → 620"
        maxLength: 12
        onAccepted: {
            var id = text.replace(/[^0-9]/g, "")
            if (gbGame.gb && gbGame.game) gbGame.gb.setGameAppId(gbGame.game, id)
            goToZone(1)
        }
    }
    FolderPicker {
        id: folderPicker
        title: "The game's folder"
        hint: "Open folders with A, go back with B. Choose \"Use this folder\" in the folder with the game's .exe."
        startFolder: gbGame.gb && gbGame.gb.gamesFolder !== "" ? gbGame.gb.gamesFolder : ""
        onPicked: { if (gbGame.gb && gbGame.game) gbGame.gb.setGameFolder(gbGame.game, path); goToZone(1) }
        onClosed: goToZone(1)
    }
}
