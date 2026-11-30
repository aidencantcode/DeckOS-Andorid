// DECKOS: Settings > Emulators - which emulator runs each system DeckOS found in your ROM folders, and
// its launch command (visible and editable, with a way back to the default).
//
// Opening the page looks for installed emulators by itself. Systems list: each system with its emulator
// (and a warning when that one isn't installed), then the emulators on this device. One system:
// Automatic, the installed emulators, the ones DeckOS can get for you (A installs: download + Android's
// installer, or its website), every other known one behind "Show every known emulator", then the
// launch command. Tags: Recommended, RetroAchievements, Deprecated, Update. X on an emulator gets it
// or updates it (deckos.updates, the Store's catalog).
import QtQuick 2.15
import "parts"

DeckSettingsPage {
    id: emuPage

    readonly property var lib: (typeof deckos !== "undefined" && deckos) ? deckos.library : null
    readonly property var upd: (typeof deckos !== "undefined" && deckos) ? deckos.updates : null
    readonly property bool android: Qt.platform.os === "android"
    // "" = the list of systems, otherwise the system being edited
    property string systemId: ""
    property bool showAll: false // every known emulator of the system, not just installed / gettable
    readonly property var current: {
        if (!lib || systemId === "") return null
        var list = lib.systems
        for (var i = 0; i < list.length; i++)
            if (list[i].id === systemId) return list[i]
        return null
    }

    // the Store's entries by package: the main build first (another build under the same app id after it)
    readonly property var sources: {
        var map = {}
        var list = upd ? upd.emulators : []
        for (var i = 0; i < list.length; i++) {
            var e = list[i]
            if (!map[e.package] || (e.mainBuild && !map[e.package].mainBuild)) map[e.package] = e
        }
        return map
    }
    function sourceFor(pkg) { return sources[pkg] || null }

    title: current ? current.name : "Emulators"
    backHandler: function () {
        if (systemId === "") return false
        var back = systemId
        systemId = ""
        showAll = false
        // put the cursor back on the system we came from
        Qt.callLater(function () {
            for (var i = 0; i < emuPage.rows.length; i++)
                if (emuPage.rows[i].systemId === back) { emuPage.activeItemIndex = i; break }
        })
        return true
    }

    function shortText(text, n) {
        var t = String(text || "")
        return t.length > n ? t.substring(0, n) + "…" : t
    }

    // installed emulators: looked up when the page opens (and with "Look again")
    property var installed: null // null = not looked up yet
    function scanInstalled() { installed = lib ? lib.installedEmulators() : [] }
    Component.onCompleted: {
        Qt.callLater(scanInstalled)
        // versions and downloads, as the Store does (installed emulators: every 10 min at most)
        if (upd && Date.now() - upd.lastCheck > 60 * 60 * 1000) upd.check(false)
    }

    // --- tags and lines ------------------------------------------------------------------------------
    readonly property string blue: "#1A73C8"
    readonly property string gold: "#8A6A12"
    readonly property string green: "#3C7A2E"
    readonly property string grey: "#4A505A"
    readonly property string orange: "#9A5A12"

    function emuTags(emu, src) {
        var t = []
        if (src && src.update) t.push({ text: "Update", color: green })
        if (emu.recommended) t.push({ text: "Recommended", color: blue })
        if (emu.achievements) t.push({ text: "RetroAchievements", color: gold })
        if (emu.deprecated) t.push({ text: "Deprecated", color: grey })
        return t
    }
    function typesText(emu) {
        var x = emu.extensions || []
        if (x.length === 0) return ""
        var out = []
        for (var i = 0; i < x.length && i < 5; i++) out.push("." + x[i])
        return out.join(" ") + (x.length > 5 ? " …" : "")
    }
    function emuDesc(emu, src) {
        var parts = []
        if (emu.installed) {
            parts.push(src && src.installedVersion ? "Installed " + src.installedVersion : "Installed")
            if (src && src.update) parts.push(src.latest + " is out")
        } else if (src) {
            parts.push(src.canInstall || (src.hasDownload && !src.fromStore)
                       ? "Not installed  ·  DeckOS can install it" + (/\d/.test(src.latest || "") ? " (" + src.latest + ")" : "")
                       : "Not installed  ·  from its website")
        } else {
            parts.push("Not installed")
        }
        var types = typesText(emu)
        if (types !== "") parts.push(types)
        if (emu.note) parts.push(emu.note)
        return parts.join("  ·  ")
    }
    function getLabel(emu, src) {
        if (!src) return ""
        if (src.state === "downloading") return "Cancel"
        if (src.state === "ready") return "Install"
        if (emu.installed) return src.update ? (src.fromStore ? "Play Store" : "Update") : "Website"
        return src.canInstall ? "Install" : "Website"
    }
    function getEmulator(emu, src) {
        if (!upd || !src) return
        var id = src.id || src.package
        if (src.state === "downloading") { upd.cancel(id); return }
        if (emu.installed && !src.update && src.state !== "ready") { upd.openPage(id); return }
        upd.updateEmulator(id)
    }

    // --- the list of systems -------------------------------------------------------------------------
    function installedRows(r) {
        r.push({ type: "section", label: "On this device" })
        if (installed === null) {
            r.push({ type: "info", label: "Looking for emulators…" })
            return
        }
        if (installed.length === 0)
            r.push({ type: "info", label: "No emulators found",
                     desc: android ? "None of the emulators DeckOS knows is installed: open a system above, or the Store, to get one"
                                   : "Emulator apps are only found on Android" })
        for (var i = 0; i < installed.length; i++) {
            (function (app) {
                // A / X: its update, or its page (the Store's entry); an app the Store doesn't know: just shown
                var mine = { installed: true }
                r.push({ type: emuPage.sourceFor(app.package) ? "button" : "info", label: app.name,
                         icon: emuPage.android ? "image://androidicons/" + app.package : "",
                         tags: function () { var s = emuPage.sourceFor(app.package); return s && s.update ? [{ text: "Update", color: emuPage.green }] : [] },
                         desc: function () {
                             var s = emuPage.sourceFor(app.package)
                             return (s && s.installedVersion ? s.installedVersion + "  ·  " : "") + "Plays " + app.systems.join(", ")
                         },
                         secondary: function () { emuPage.getEmulator(mine, emuPage.sourceFor(app.package)) },
                         secondaryLabel: function () { return emuPage.getLabel(mine, emuPage.sourceFor(app.package)) },
                         activate: function () { emuPage.getEmulator(mine, emuPage.sourceFor(app.package)) } })
            })(installed[i])
        }
        r.push({ type: "button", label: "Look again",
                 desc: "After installing or removing an emulator",
                 value: function () { return emuPage.installed === null ? "" : emuPage.installed.length + " found" },
                 activate: function () { emuPage.scanInstalled() } })
        r.push({ type: "button", label: "Open the Store",
                 desc: "Every emulator DeckOS can install and keep up to date",
                 activate: function () { if (theme) theme.openPage(2) } })
    }

    function systemRows() {
        var r = []
        var list = lib ? lib.systems : []
        if (list.length === 0) {
            r.push({ type: "info", label: "No systems found yet",
                     desc: "Add your ROM folder in Settings > Library, then come back here" })
            r.push({ type: "button", label: "Open Library settings",
                     activate: function () { if (theme) theme.openSettingsPage("settings/library.qml") } })
            if (lib) installedRows(r)
            return r
        }
        r.push({ type: "section", label: "Your systems" })
        for (var i = 0; i < list.length; i++) {
            (function (sys) {
                var custom = sys.customCommand !== ""
                var missing = !custom && !sys.installed
                r.push({ type: "button", label: sys.name, systemId: sys.id,
                         letter: String(sys.shortName || sys.name || "?").substring(0, 3),
                         tags: missing ? [{ text: "Not installed", color: emuPage.orange }]
                                       : custom ? [{ text: "Custom command", color: emuPage.grey }] : [],
                         desc: sys.games + (sys.games === 1 ? " game" : " games") + "  ·  "
                               + (custom ? "your own launch command" : (sys.emulatorName || "no emulator") + (sys.automatic ? "  (automatic)" : "")),
                         activate: function () { emuPage.systemId = sys.id; emuPage.showAll = false; emuPage.activeItemIndex = 0 } })
            })(list[i])
        }
        installedRows(r)
        return r
    }

    // --- one system ----------------------------------------------------------------------------------
    function emulatorRow(sys, emu, selectable) {
        var src = sourceFor(emu.package) // the Store's catalog is fixed: known when the rows are made
        return {
            type: "button", label: emu.name,
            icon: emu.installed && android ? "image://androidicons/" + emu.package : "",
            tags: function () { return emuPage.emuTags(emu, emuPage.sourceFor(emu.package)) },
            desc: function () { return emuPage.emuDesc(emu, emuPage.sourceFor(emu.package)) },
            value: function () { return current && !current.automatic && current.customCommand === "" && current.emulatorId === emu.id ? "✓" : "" },
            secondary: function () { emuPage.getEmulator(emu, emuPage.sourceFor(emu.package)) },
            secondaryLabel: function () { return emuPage.getLabel(emu, emuPage.sourceFor(emu.package)) },
            // installed (or picked from the full list): use it; not installed: get it
            activate: function () {
                if (selectable || !src) lib.setEmulator(sys.id, emu.id)
                else emuPage.getEmulator(emu, emuPage.sourceFor(emu.package))
            }
        }
    }

    function emulatorRows() {
        var r = []
        var sys = current
        if (!sys || !lib) return r
        var emus = lib.emulatorsFor(sys.id)
        var mine = [], gettable = [], others = []
        for (var i = 0; i < emus.length; i++) {
            var e = emus[i]
            if (e.installed) mine.push(e)
            else if (e.variant) continue // a spoofed build / 32-bit RetroArch that isn't installed
            else if (sourceFor(e.package) && !e.deprecated) gettable.push(e)
            else others.push(e)
        }

        r.push({ type: "section", label: "Emulator" })
        r.push({ type: "button", label: "Automatic",
                 desc: function () {
                     return current && current.automatic && current.emulatorName
                            ? "Now " + current.emulatorName + (current.installed ? "" : " (not installed)")
                            : "An installed emulator: the recommended one, RetroArch's recommended core first"
                 },
                 value: function () { return current && current.automatic && current.customCommand === "" ? "✓" : "" },
                 activate: function () { lib.setEmulator(sys.id, "") } })
        if (sys.customCommand !== "")
            r.push({ type: "info", label: "Your own launch command is used", desc: "Reset it below to use an emulator from the list again" })

        if (mine.length > 0) {
            r.push({ type: "section", label: "Installed" })
            for (var m = 0; m < mine.length; m++) r.push(emulatorRow(sys, mine[m], true))
        } else {
            r.push({ type: "info", label: "No emulator for " + sys.name + " is installed",
                     desc: gettable.length > 0 ? "Get one below: A downloads and installs it" : "Install one, then come back" })
        }
        if (gettable.length > 0) {
            r.push({ type: "section", label: "Get an emulator" })
            for (var g = 0; g < gettable.length; g++) r.push(emulatorRow(sys, gettable[g], false))
        }
        if (others.length > 0) {
            r.push({ type: "button", label: showAll ? "Hide the other emulators" : "Show every known emulator",
                     desc: others.length + " more DeckOS can start: older builds, deprecated ones and those without a download",
                     activate: function () { emuPage.showAll = !emuPage.showAll } })
            if (showAll) {
                r.push({ type: "section", label: "Every known emulator" })
                for (var o = 0; o < others.length; o++) r.push(emulatorRow(sys, others[o], true))
            }
        }

        r.push({ type: "section", label: "Launch command" })
        r.push({ type: "button", label: "Edit launch command…",
                 desc: function () { return current ? emuPage.shortText(current.command, 110) : "" },
                 activate: function () { commandEntry.open(current ? current.command : "") } })
        r.push({ type: "button", label: "Use the emulator's own command",
                 enabled: function () { return !!current && current.customCommand !== "" },
                 activate: function () { lib.setCustomCommand(sys.id, "") } })
        return r
    }

    rows: (systemId, showAll, installed, lib ? lib.systems : null, systemId === "" ? systemRows() : emulatorRows())

    TextEntry {
        id: commandEntry
        title: "Launch command"
        hint: "{file.path} = the game's file, {file.uri} = a content:// link to it, {file.id} = the id in a .steam / .psvita file. Clear (X) and save to undo."
        multiline: true
        maxLength: 1200
        onAccepted: {
            if (emuPage.lib && emuPage.current && text.trim() !== emuPage.current.command.trim())
                emuPage.lib.setCustomCommand(emuPage.systemId, text)
            goToZone(1)
        }
    }
}
