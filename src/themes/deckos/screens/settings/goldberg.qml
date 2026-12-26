// DECKOS: Settings › GoldBerg - offline Steam achievements for Windows games (the Steam system).
// Which GoldBerg build DeckOS installs (the maintained fork, recommended, or the original), the folder
// your Steam games are in and installing GoldBerg into every one of them at once, the Steam Web API key
// for games without their own achievement list, the unlock popups, and the games that have it.
// One game: its Properties › GoldBerg. deckos.goldberg (Goldberg.h).
import QtQuick 2.15
import "parts"

DeckSettingsPage {
    id: gbPage
    title: "GoldBerg"

    readonly property var gb: (typeof deckos !== "undefined" && deckos) ? deckos.goldberg : null
    property string message: ""

    function buildLine(v) {
        var b = gb ? gb.builds[v] : null
        if (!b || !b.ready) return "Not downloaded yet - Install downloads it"
        return "Downloaded" + (b.version ? ": " + b.version : "")
    }

    function buildRows() {
        var r = []
        r.push({ type: "info", label: "Offline Steam achievements",
                 desc: "GoldBerg stands in for Steam in a game's folder and records its achievements - on this device only, nothing goes to Steam" })
        if (message !== "") r.push({ type: "info", label: message })
        if (gb && (gb.busy || gb.status !== ""))
            r.push({ type: "info", label: gb.status || "Working…",
                     value: function () { return gbPage.gb && gbPage.gb.busy && gbPage.gb.progress >= 0 ? Math.round(gbPage.gb.progress * 100) + " %" : "" } })

        r.push({ type: "section", label: "GoldBerg build" })
        r.push({ type: "choice", label: "Install",
                 desc: function () { return gbPage.gb && gbPage.gb.defaultVariant === "legacy"
                                     ? "The original (Mr_Goldberg, 2023): for games the fork doesn't run"
                                     : "The fork (gbe_fork): kept up to date, recommended" },
                 value: function () { return gbPage.gb && gbPage.gb.defaultVariant === "legacy" ? "Original (legacy)" : "Fork (recommended)" },
                 next: function () { gbPage.gb.defaultVariant = gbPage.gb.defaultVariant === "fork" ? "legacy" : "fork" },
                 prev: function () { gbPage.gb.defaultVariant = gbPage.gb.defaultVariant === "fork" ? "legacy" : "fork" } })
        r.push({ type: "button", label: "Fork (gbe_fork)", desc: function () { return gbPage.buildLine("fork") },
                 value: "Download",
                 enabled: function () { return !!gbPage.gb && !gbPage.gb.busy },
                 activate: function () { gbPage.gb.downloadBuild("fork") } })
        r.push({ type: "button", label: "Original (legacy)", desc: function () { return gbPage.buildLine("legacy") },
                 value: "Download",
                 enabled: function () { return !!gbPage.gb && !gbPage.gb.busy },
                 activate: function () { gbPage.gb.downloadBuild("legacy") } })

        r.push({ type: "section", label: "Your Steam games" })
        r.push({ type: "button", label: "Steam games folder",
                 value: function () { return gbPage.gb && gbPage.gb.gamesFolder !== "" ? gbPage.gb.gamesFolder.split("/").pop() : "Not set" },
                 desc: function () { return gbPage.gb && gbPage.gb.gamesFolder !== "" ? gbPage.gb.gamesFolder
                                                                                     : "The folder your games are in, one folder per game (the .exe and its files)" },
                 activate: function () { folderPicker.open() } })
        r.push({ type: "button", label: "Install GoldBerg in every game", accent: true,
                 desc: "Each game folder with a steam_api.dll and a steam_appid.txt. Games that already have GoldBerg, yours or DeckOS's, are left as they are",
                 enabled: function () { return !!gbPage.gb && !gbPage.gb.busy && gbPage.gb.gamesFolder !== "" },
                 activate: function () { gbPage.message = ""; gbPage.gb.installAll(gbPage.gb.gamesFolder, "") } })

        r.push({ type: "section", label: "Achievement lists" })
        r.push({ type: "button", label: "Steam Web API key",
                 value: function () { return gbPage.gb && gbPage.gb.steamKeySet ? "Set" : "Not set" },
                 desc: "Optional: DeckOS takes lists from Steam's public pages without one. A key (free at steamcommunity.com/dev/apikey) also covers games with no public page",
                 activate: function () { keyEntry.open("") } })
        r.push({ type: "button", label: "Import the key from keys.txt",
                 desc: "A STEAM_WEB_API_KEY=... line in the DeckOS folder's keys.txt",
                 activate: function () {
                     var res = gbPage.gb.importSteamKey()
                     gbPage.message = res.found ? "Steam Web API key imported" : (res.error || "No key found")
                 } })

        r.push({ type: "section", label: "Notifications" })
        r.push({ type: "toggle", label: "Achievement popups",
                 desc: "\"Achievement unlocked\" over the game as you earn one (needs Display over other apps, or notifications)",
                 value: function () { return gbPage.gb ? gbPage.gb.notify : false },
                 toggle: function () { gbPage.gb.notify = !gbPage.gb.notify } })

        var installs = gb ? gb.installs : []
        r.push({ type: "section", label: installs.length > 0 ? "Games with GoldBerg  ·  " + installs.length : "Games with GoldBerg" })
        if (installs.length === 0)
            r.push({ type: "info", label: "None yet", desc: "Install it above, or in a Steam game's Properties › GoldBerg" })
        for (var i = 0; i < installs.length; i++) {
            (function (g) {
                r.push({ type: "info", label: g.name, letter: (g.name || "?").charAt(0).toUpperCase(),
                         value: g.total > 0 ? g.earned + " / " + g.total : "",
                         desc: (g.variant === "legacy" ? "Original" : g.variant === "existing" ? "The game's own GoldBerg" : "Fork")
                               + "  ·  app " + g.appid + "  ·  " + g.folder })
            })(installs[i])
        }
        return r
    }

    rows: (message, gb ? [gb.busy, gb.status, gb.builds, gb.installs, gb.defaultVariant, gb.gamesFolder, gb.steamKeySet, gb.notify] : null,
           buildRows())

    TextEntry {
        id: keyEntry
        title: "Steam Web API key"
        hint: "From steamcommunity.com/dev/apikey (any domain name works). It's kept on this device only."
        secret: true
        maxLength: 64
        onAccepted: {
            if (gbPage.gb && text.trim() !== "") { gbPage.gb.setSteamKey(text); gbPage.message = "Steam Web API key saved" }
            goToZone(1)
        }
    }
    FolderPicker {
        id: folderPicker
        title: "Steam games folder"
        hint: "Open folders with A, go back with B. Choose \"Use this folder\" in the folder that holds one folder per game."
        onPicked: { if (gbPage.gb) gbPage.gb.gamesFolder = path; goToZone(1) }
        onClosed: goToZone(1)
    }
}
