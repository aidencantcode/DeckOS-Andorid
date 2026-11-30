// DECKOS: Settings › Systems - the systems DeckOS knows from your ROM folders, and ones you add yourself.
// "+ Add a system" offers a DeckOS preset (Steam, Switch, PS2... with their emulators and launch
// commands filled in) or a system of your own. One system: its name, an icon (shown here only), its
// games folder and how many sub-folder levels are looked through, its file types, its emulator and
// launch command, and which achievements it shows (RetroAchievements, off, Steam through GoldBerg, or
// the PS3 / PS Vita / PS4 trophies the emulator keeps) - deckos.library (RomLibrary.h).
import QtQuick 2.15
import "parts"

DeckSettingsPage {
    id: sysPage

    readonly property var lib: (typeof deckos !== "undefined" && deckos) ? deckos.library : null
    readonly property var gb: (typeof deckos !== "undefined" && deckos) ? deckos.goldberg : null
    readonly property var th: (typeof theme !== "undefined" && theme) ? theme : null
    // "list", "add" (preset or your own), "presets", "edit"
    property string view: "list"
    property string systemId: ""
    property string message: ""
    readonly property var info: (lib && view === "edit" && systemId !== "") ? (lib.systems, lib.systemInfo(systemId)) : null

    title: view === "add" ? "Add a system" : view === "presets" ? "DeckOS systems" : view === "edit" && info ? info.name : "Systems"

    function fileUrl(p) {
        if (!p) return ""
        if (p.indexOf("file:") === 0 || p.indexOf("qrc:") === 0) return p
        return p.charAt(0) === "/" ? "file://" + p : "file:///" + p
    }
    function shortText(text, n) { text = String(text || "").replace(/\s+/g, " "); return text.length > n ? text.substring(0, n - 1) + "…" : text }
    function cycle(list, current, dir) {
        var i = list.indexOf(current)
        return list[(i + dir + list.length) % list.length]
    }
    readonly property var typeNames: ({ ra: "RetroAchievements", off: "Off", goldberg: "Steam (GoldBerg)",
                                         ps3: "PS3 trophies", vita: "PS Vita trophies", ps4: "PS4 trophies" })
    function depthName(d) { return d === 0 ? "Only this folder" : d === 1 ? "1 level of sub-folders" : d + " levels of sub-folders" }

    function open(id) {
        systemId = id
        view = "edit"
        message = ""
        activeItemIndex = 0
    }
    backHandler: function () {
        if (view === "list") return false
        var back = view === "presets" ? "add" : "list"
        var from = systemId
        view = back
        message = ""
        Qt.callLater(function () {
            for (var i = 0; i < sysPage.rows.length; i++)
                if (sysPage.rows[i].systemId === from) { sysPage.activeItemIndex = i; return }
            sysPage.activeItemIndex = 0
        })
        return true
    }

    // --- the list --------------------------------------------------------------------------------------
    function listRows() {
        var r = []
        r.push({ type: "button", label: "Add a system", letter: "+", accent: true,
                 desc: "A DeckOS system (Steam, Switch, PlayStation 2...) or one of your own",
                 activate: function () { sysPage.view = "add"; sysPage.activeItemIndex = 0 } })
        if (message !== "") r.push({ type: "info", label: message })
        var all = lib ? lib.systems.slice() : []
        all.sort(function (a, b) { return a.name.localeCompare(b.name) })
        // DECKOS: child systems right under their parent
        var list = [], ids = {}
        for (var a = 0; a < all.length; a++) ids[all[a].id] = true
        for (var p = 0; p < all.length; p++) {
            if (all[p].parent && ids[all[p].parent]) continue
            list.push(all[p])
            for (var c = 0; c < all.length; c++)
                if (all[c].parent === all[p].id) list.push(all[c])
        }
        r.push({ type: "section", label: list.length > 0 ? "Your systems  ·  " + list.length : "Your systems" })
        if (list.length === 0) {
            r.push({ type: "info", label: "No systems yet",
                     desc: "Add one above, or add your ROM folder in Settings › Library: its system folders show up here" })
        }
        for (var i = 0; i < list.length; i++) {
            (function (s) {
                var tags = []
                if (s.parent) tags.push({ text: "Child system", color: "#2E5A7A" })
                else if (s.custom) tags.push({ text: "Custom", color: "#5A4A8A" })
                if (s.games === 0) tags.push({ text: "No games yet", color: "#3D4450" })
                else if (s.emulatorName && !s.installed && s.customCommand === "") tags.push({ text: "Not installed", color: "#8A5A1E" })
                r.push({ type: "button", systemId: s.id, label: (s.parent ? "↳  " : "") + s.name,
                         icon: sysPage.fileUrl(s.icon), letter: (s.shortName || s.name || "?").charAt(0).toUpperCase(),
                         tags: tags,
                         desc: (s.games === 1 ? "1 game" : s.games + " games")
                               + "  ·  " + (s.customCommand !== "" ? "Your own command" : (s.emulatorName || "No emulator"))
                               + "  ·  Achievements: " + (sysPage.typeNames[s.achievementType] || s.achievementType),
                         activate: function () { sysPage.open(s.id) } })
            })(list[i])
        }
        return r
    }

    // --- adding ----------------------------------------------------------------------------------------
    function addRows() {
        return [
            { type: "section", label: "What kind of system?" },
            { type: "button", label: "DeckOS system", letter: "D", accent: true,
              desc: "Steam, Switch, PlayStation 2... - the emulator, launch command and file types are filled in",
              activate: function () { sysPage.view = "presets"; sysPage.activeItemIndex = 0 } },
            { type: "button", label: "My own system", letter: "+",
              desc: "Any name, your own file types, emulator and launch command",
              activate: function () { newNameEntry.open("") } }
        ]
    }

    function presetRows() {
        var r = []
        var list = lib ? lib.presets() : []
        // the ones people add most, first
        var top = ["windows", "switch", "switch2", "ps2", "ps3", "vita", "psp", "ps1", "gc", "wii", "3ds", "n64", "snes", "gba"]
        var first = [], rest = []
        for (var i = 0; i < list.length; i++) {
            if (top.indexOf(list[i].id) >= 0) first.push(list[i]); else rest.push(list[i])
        }
        first.sort(function (a, b) { return top.indexOf(a.id) - top.indexOf(b.id) })
        r.push({ type: "section", label: "Popular" })
        for (var f = 0; f < first.length; f++) r.push(presetRow(first[f]))
        r.push({ type: "section", label: "Every system  ·  " + rest.length })
        for (var o = 0; o < rest.length; o++) r.push(presetRow(rest[o]))
        return r
    }
    function presetRow(p) {
        return { type: "button", systemId: p.id, label: p.name,
                 letter: (p.shortName || p.name || "?").charAt(0).toUpperCase(),
                 tags: p.added ? [{ text: "Added", color: "#2F6A3A" }] : [],
                 desc: p.extensions.length > 0 ? "Files: " + sysPage.shortText(p.extensions.join(", "), 90) : "",
                 activate: function () { if (sysPage.lib) sysPage.open(sysPage.lib.addSystem(p.id)) } }
    }

    // --- one system ------------------------------------------------------------------------------------
    function editRows() {
        var r = []
        var s = info
        if (!s || !s.id) return [{ type: "info", label: "This system isn't there any more" }]
        if (message !== "") r.push({ type: "info", label: message })

        r.push({ type: "section", label: "System" })
        r.push({ type: "button", label: "Name", value: s.name,
                 desc: s.custom ? "Your own system" : (s.name !== s.catalogName ? "DeckOS calls it " + s.catalogName : "Also the collection's name in your library"),
                 activate: function () { nameEntry.open(s.name) } })
        r.push({ type: "button", label: "Icon", icon: sysPage.fileUrl(s.icon), letter: (s.shortName || s.name || "?").charAt(0).toUpperCase(),
                 value: s.icon !== "" ? "Your image" : "Letter",
                 desc: "An image of your own for this list (PNG, JPG, WebP or SVG)",
                 activate: function () { iconPicker.open() } })
        if (s.icon !== "")
            r.push({ type: "button", label: "Remove the icon", activate: function () { sysPage.lib.setSystemIcon(s.id, "") } })

        r.push({ type: "section", label: "Games" })
        // DECKOS: any number of folders; none picked = the folders named like the system in the ROM folders
        var picked = s.links.filter(function (f) { return f !== "-" })
        var byName = s.links.length === 0
        var shown = byName ? s.folders : picked
        if (s.parent)
            r.push({ type: "info", label: "Child of " + s.parentName,
                     desc: "Its games show up in the " + s.parentName + " collection and start with this system's emulator" })
        if (shown.length === 0)
            r.push({ type: "info", label: "No folder yet",
                     desc: s.parent ? "Add the folder with this system's games"
                                    : "A folder named like the system in your ROM folders (Settings › Library) is found by itself, or add one" })
        for (var fi = 0; fi < shown.length; fi++) {
            (function (f) {
                r.push({ type: "button", label: f.split("/").pop() || f, value: byName ? "Found by name" : "Remove",
                         desc: f + "  ·  A: stop reading this folder",
                         activate: function () { sysPage.lib.removeFolder(s.id, f); sysPage.message = "Rescanning…" } })
            })(shown[fi])
        }
        r.push({ type: "button", label: "Add a folder", letter: "+", accent: true,
                 desc: "Another folder with this system's games (on the SD card, internal storage...)",
                 activate: function () { folderPicker.open() } })
        if (!byName && !s.parent)
            r.push({ type: "button", label: "Use the folders found by name", desc: "Forget the picked folders",
                     activate: function () { sysPage.lib.linkFolder(s.id, ""); sysPage.message = "Rescanning…" } })
        r.push({ type: "choice", label: "Sub-folders",
                 desc: "How deep DeckOS looks for games in the folder (Peanuts Native keeps each .nup in its title id's folder)",
                 value: function () { return sysPage.depthName(s.depth) },
                 next: function () { sysPage.lib.setScanDepth(s.id, Math.min(s.maxDepth, s.depth + 1)) },
                 prev: function () { sysPage.lib.setScanDepth(s.id, Math.max(0, s.depth - 1)) } })
        if (s.custom) {
            r.push({ type: "button", label: "File types", value: s.extensions.length > 0 ? sysPage.shortText(s.extensions.join(", "), 30) : "None yet",
                     desc: "The extensions of this system's games, like  iso, chd, bin",
                     activate: function () { extEntry.open(s.extensions.join(", ")) } })
        } else {
            r.push({ type: "info", label: "File types", desc: sysPage.shortText(s.extensions.join(", "), 120) })
        }
        r.push({ type: "button", label: "Look for games again", value: s.games === 1 ? "1 game" : s.games + " games",
                 activate: function () { sysPage.lib.scan([s.id]); sysPage.message = "Rescanning " + s.name + "…" } })

        r.push({ type: "section", label: "Emulator" })
        if (s.custom && !s.parent) {
            r.push({ type: "button", label: "Emulator name", value: s.emulatorName || "None yet",
                     activate: function () { emuNameEntry.open(s.emulatorName || "") } })
            r.push({ type: "button", label: "Launch arguments",
                     desc: s.emulatorArgs !== "" ? sysPage.shortText(s.emulatorArgs, 110)
                                                 : "am start arguments: -n <package>/<activity> -a android.intent.action.VIEW -d \"{file.uri}\"",
                     activate: function () { argsEntry.open(s.emulatorArgs !== "" ? s.emulatorArgs : "-n  -a android.intent.action.VIEW -d \"{file.uri}\"") } })
        } else {
            var emus = sysPage.lib ? sysPage.lib.emulatorsFor(s.id) : []
            var ids = [""]
            var names = { "": "Automatic" }
            for (var e = 0; e < emus.length; e++) {
                if (!emus[e].installed && emus[e].id !== s.emulatorId) continue // installed ones (and the one in use)
                ids.push(emus[e].id)
                names[emus[e].id] = emus[e].name + (emus[e].installed ? "" : " (not installed)")
            }
            r.push({ type: "choice", label: "Emulator",
                     desc: s.automatic ? "Automatic: " + (s.emulatorName || "none") + (s.installed ? "" : " - not installed")
                                       : "Every known emulator, and getting them: Settings › Emulators",
                     value: function () { return s.automatic ? "Automatic" : (names[s.emulatorId] || s.emulatorName) },
                     next: function () { sysPage.lib.setEmulator(s.id, sysPage.cycle(ids, s.automatic ? "" : s.emulatorId, 1)) },
                     prev: function () { sysPage.lib.setEmulator(s.id, sysPage.cycle(ids, s.automatic ? "" : s.emulatorId, -1)) } })
            if (s.parent)
                r.push({ type: "button", label: "Your own emulator",
                         desc: "An emulator DeckOS doesn't know: its am start arguments (-n <package>/<activity> ...)",
                         activate: function () { argsEntry.open(s.emulatorId === s.id + ".custom" && s.emulatorArgs !== "" ? s.emulatorArgs
                                                                 : "-n  -a android.intent.action.VIEW -d \"{file.uri}\"") } })
        }
        r.push({ type: "button", label: "Launch command", value: s.customCommand !== "" ? "Yours" : "",
                 desc: s.command !== "" ? sysPage.shortText(s.command, 110) : "No emulator yet",
                 activate: function () { commandEntry.open(s.command) } })
        if (s.customCommand !== "")
            r.push({ type: "button", label: "Use the emulator's own command", activate: function () { sysPage.lib.setCustomCommand(s.id, "") } })

        r.push({ type: "section", label: "Achievements" })
        var types = ["auto", "ra", "off", "goldberg", "ps3", "vita", "ps4"]
        r.push({ type: "choice", label: "Achievements",
                 desc: s.achievements === "auto" ? "Automatic: " + s.achievementTypeName : "Shown in each game's ACHIEVEMENTS tab",
                 value: function () { return s.achievementName },
                 next: function () { sysPage.lib.setAchievements(s.id, sysPage.cycle(types, s.achievements, 1)) },
                 prev: function () { sysPage.lib.setAchievements(s.id, sysPage.cycle(types, s.achievements, -1)) } })
        var t = s.achievementType
        if (t === "ps3" || t === "vita" || t === "ps4") {
            var emuName = t === "ps3" ? "ARMSX3 / PS3Native" : t === "vita" ? "Vita3K" : "Bachata-S4 / shadPS4"
            r.push({ type: "button", label: "Trophy folder", value: s.trophyFolder !== "" ? s.trophyFolder.split("/").pop() : "Automatic",
                     desc: s.trophyFolder !== "" ? s.trophyFolder
                           : emuName + "'s data folder: DeckOS looks in the usual places (with root it reads Android/data too)",
                     activate: function () { trophyPicker.open() } })
            if (s.trophyFolder !== "")
                r.push({ type: "button", label: "Look in the usual places", activate: function () { sysPage.lib.setTrophyFolder(s.id, "") } })
        } else if (t === "goldberg") {
            r.push({ type: "button", label: "GoldBerg settings",
                     desc: "Install GoldBerg in every game at once, the Steam Web API key, notifications",
                     activate: function () { if (sysPage.th) sysPage.th.openSettingsPage("settings/goldberg.qml") } })
        } else if (t === "ra") {
            r.push({ type: "info", label: "RetroAchievements",
                     desc: s.raConsoleId > 0 ? "Games are matched by their ROM's hash (log in in a game's ACHIEVEMENTS tab)"
                                             : "RetroAchievements doesn't support this system: matched by title only" })
        }

        // DECKOS: child systems - more folders for this collection, each with its own emulator
        if (!s.parent) {
            var kids = (sysPage.lib ? sysPage.lib.systems : []).filter(function (k) { return k.parent === s.id })
            r.push({ type: "section", label: kids.length > 0 ? "Child systems  ·  " + kids.length : "Child systems" })
            for (var k = 0; k < kids.length; k++) {
                (function (kid) {
                    r.push({ type: "button", systemId: kid.id, label: kid.name, letter: "↳",
                             desc: (kid.games === 1 ? "1 game" : kid.games + " games") + "  ·  " + (kid.emulatorName || "No emulator"),
                             activate: function () { sysPage.open(kid.id) } })
                })(kids[k])
            }
            r.push({ type: "button", label: "Add child system", letter: "+", accent: true,
                     desc: "Games from other folders, started with another emulator, in this same collection (like Peanuts Native .nup games beside Eden's)",
                     activate: function () { childEntry.open("") } })
        }

        r.push({ type: "section", label: "" })
        r.push({ type: "button", label: "Delete system", danger: true,
                 desc: s.custom ? "Its games leave your library; the files stay where they are"
                                : (s.games > 0 ? "It comes back while its folder has games (remove the ROM folder in Settings › Library)" : "Add it again any time"),
                 activate: function () {
                     var parent = s.parent
                     sysPage.lib.removeSystem(s.id)
                     if (parent) { sysPage.open(parent); sysPage.message = s.name + " deleted"; return }
                     sysPage.view = "list"
                     sysPage.message = s.custom ? s.name + " deleted" : ""
                     sysPage.activeItemIndex = 0
                 } })
        return r
    }

    rows: (view, systemId, message, lib ? lib.systems : null,
           view === "add" ? addRows() : view === "presets" ? presetRows() : view === "edit" ? editRows() : listRows())

    // --- text and folders --------------------------------------------------------------------------------
    TextEntry {
        id: newNameEntry
        title: "Your system's name"
        hint: "Like \"Neo Geo Pocket\" - a folder with this name in your ROM folders is found by itself. Done, B or Start creates it."
        maxLength: 60
        onAccepted: {
            var name = text.trim()
            if (name !== "" && sysPage.lib) sysPage.open(sysPage.lib.addCustomSystem(name))
            goToZone(1)
        }
    }
    TextEntry {
        id: childEntry
        title: "Child system's name"
        hint: "Like \"Switch (Peanuts)\" - its games join this system's collection. Next: add its folder and pick its emulator."
        maxLength: 60
        onAccepted: {
            if (sysPage.lib) {
                var id = sysPage.lib.addChildSystem(sysPage.systemId, text.trim())
                if (id !== "") sysPage.open(id)
            }
            goToZone(1)
        }
    }
    TextEntry {
        id: nameEntry
        title: "Name"
        hint: "Clear it to use DeckOS's name again"
        maxLength: 60
        onAccepted: { if (sysPage.lib) sysPage.lib.setSystemName(sysPage.systemId, text); goToZone(1) }
    }
    TextEntry {
        id: extEntry
        title: "File types"
        hint: "Extensions separated by commas or spaces: iso, chd, cue"
        maxLength: 300
        onAccepted: { if (sysPage.lib) sysPage.lib.setCustomExtensions(sysPage.systemId, text); goToZone(1) }
    }
    TextEntry {
        id: emuNameEntry
        title: "Emulator name"
        maxLength: 60
        onAccepted: {
            if (sysPage.lib && sysPage.info) sysPage.lib.setCustomEmulator(sysPage.systemId, text, sysPage.info.emulatorArgs)
            goToZone(1)
        }
    }
    TextEntry {
        id: argsEntry
        title: "Launch arguments"
        hint: "What goes after \"am start\". {file.path} = the game's file, {file.uri} = a content:// link to it, {file.id} = the id in a .steam / .psvita file."
        multiline: true
        maxLength: 1200
        onAccepted: {
            var i = sysPage.info
            if (sysPage.lib && i)
                sysPage.lib.setCustomEmulator(sysPage.systemId, i.parent && i.emulatorId !== i.id + ".custom" ? "" : (i.emulatorName || ""), text)
            goToZone(1)
        }
    }
    TextEntry {
        id: commandEntry
        title: "Launch command"
        hint: "{file.path} = the game's file, {file.uri} = a content:// link to it, {file.id} = the id in a .steam / .psvita file. Clear (X) and save to undo."
        multiline: true
        maxLength: 1200
        onAccepted: {
            if (sysPage.lib && sysPage.info && text.trim() !== sysPage.info.command.trim())
                sysPage.lib.setCustomCommand(sysPage.systemId, text)
            goToZone(1)
        }
    }
    FolderPicker {
        id: folderPicker
        title: "Games folder"
        hint: "Open folders with A, go back with B. Choose \"Use this folder\" in the folder that holds this system's games."
        onPicked: {
            if (sysPage.lib) sysPage.lib.addFolder(sysPage.systemId, path)
            sysPage.message = "Looking for games in " + path + "…"
            goToZone(1)
        }
        onClosed: goToZone(1)
    }
    FolderPicker {
        id: iconPicker
        title: "Icon"
        hint: "Pick an image for this system (only shown in Settings › Systems)"
        filesMode: true
        fileExtensions: ["png", "jpg", "jpeg", "webp", "svg"]
        onPicked: { if (sysPage.lib) sysPage.lib.setSystemIcon(sysPage.systemId, path); goToZone(1) }
        onClosed: goToZone(1)
    }
    FolderPicker {
        id: trophyPicker
        title: "Trophy folder"
        hint: "The emulator's data folder (the one with config/dev_hdd0, ux0 or user in it). Choose \"Use this folder\" there."
        onPicked: { if (sysPage.lib) sysPage.lib.setTrophyFolder(sysPage.systemId, path); goToZone(1) }
        onClosed: goToZone(1)
    }
}
