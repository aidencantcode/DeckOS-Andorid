// DECKOS: Settings › Permissions and Access - every Android permission DeckOS asks for, in one place:
// what each one is for, whether it's allowed, and A to ask for it (Android's own page or dialog; with
// PServer / root some are granted without one). deckos.permissions (Permissions.h); the controller
// shortcut's accessibility service through deckos.ingame. Read again whenever DeckOS comes back.
import QtQuick 2.15
import "parts"

DeckSettingsPage {
    id: permPage
    title: "Permissions and Access"

    readonly property var perm: (typeof deckos !== "undefined" && deckos) ? deckos.permissions : null
    readonly property var ig: (typeof deckos !== "undefined" && deckos) ? deckos.ingame : null
    readonly property var s: perm ? perm.state : ({})
    readonly property bool android: !!s.android

    Component.onCompleted: if (perm) perm.refresh()

    function tagsFor(ok) {
        if (!android) return []
        return ok ? [{ text: "Allowed", color: "#2F6A3A" }] : [{ text: "Not allowed", color: "#8A5A1E" }]
    }
    // a permission row: A asks for it while it's missing
    function row(name, label, desc, ok) {
        return { type: "button", label: label, desc: desc, tags: tagsFor(ok),
                 value: android && ok ? "✓" : "",
                 enabled: function () { return permPage.android },
                 activate: function () { if (permPage.perm) permPage.perm.request(name) } }
    }

    function buildRows() {
        var r = []
        if (!android)
            r.push({ type: "info", label: "Android permissions", desc: "Nothing to allow on this PC - this page is for the handheld" })

        r.push({ type: "section", label: "Storage" })
        r.push(row("storage", "All files", "Read your ROM folders, and write GoldBerg into Steam games' folders", !!s.storage))
        r.push({ type: "button", label: "SD cards and USB drives",
                 desc: "Android's folder access, for game folders it doesn't show otherwise",
                 enabled: function () { return permPage.android },
                 value: function () { var n = Internal.settings.androidGrantedDirs.length; return n === 1 ? "1 folder" : n + " folders" },
                 activate: function () { Internal.settings.requestAndroidDir() } })

        r.push({ type: "section", label: "While you play" })
        r.push(row("battery", "Run in the background",
                   "Android's battery optimization off for DeckOS: play time, achievement popups and the overlay keep going behind games", !!s.battery))
        r.push(row("overlay", "Display over other apps",
                   "The performance overlay, Keep game running, the launch screen and achievement popups", !!s.overlay))
        r.push(row("usage", "Usage access", "Which app is in front: play time only while the game is", !!s.usage))
        r.push(row("notifications", "Notifications", "The in-game notification (play time, Quick Access) and achievement popups", !!s.notifications))
        r.push({ type: "button", label: "Controller shortcut",
                 desc: function () {
                     if (!permPage.ig || !permPage.android) return "Android's accessibility service for the button that opens Quick Access"
                     if (permPage.ig.shortcutRunning) return "Running: the shortcut opens Quick Access over any game (in DeckOS it works without this)"
                     if (permPage.ig.privileged) return "DeckOS turns it on itself (AYN / Retroid, or root)"
                     if (permPage.ig.shortcutEnabled) return "Blocked: App info › ⋮ › Allow restricted settings, then again"
                     return "Android › Accessibility › DeckOS controller shortcut"
                 },
                 tags: function () { return permPage.ig ? permPage.tagsFor(permPage.ig.shortcutRunning) : [] },
                 value: function () { return permPage.ig && permPage.ig.shortcutRunning ? "✓" : "" },
                 enabled: function () { return permPage.android && !!permPage.ig },
                 activate: function () { if (permPage.ig) permPage.ig.enableShortcut() } })

        r.push({ type: "section", label: "Installing and settings" })
        r.push(row("install", "Install apps", "The Store and Settings › Updates: emulators and DeckOS updates", !!s.install))
        r.push(row("writeSettings", "Change system settings", "Brightness from Quick Access", !!s.writeSettings))

        r.push({ type: "section", label: "Root and the device's service" })
        r.push({ type: "info", label: "AYN / Retroid system service",
                 desc: s.pserver ? "Found: performance modes, underclocking, the frame rate and silent permissions use it"
                                 : "Not on this device (AYN and Retroid handhelds have it)",
                 tags: android ? (s.pserver ? [{ text: "Found", color: "#2F6A3A" }] : [{ text: "Not found", color: "#3D4450" }]) : [] })
        r.push({ type: "button", label: "Root access",
                 desc: !android ? "Rooted devices (Magisk, KernelSU)"
                       : s.rootGranted ? "Granted: DeckOS can read emulators' hidden folders (trophies) and work without PServer"
                       : s.su ? "A asks your root manager (Magisk, KernelSU) - allow DeckOS there"
                       : "This device isn't rooted",
                 tags: android ? (s.rootGranted ? [{ text: "Granted", color: "#2F6A3A" }]
                                 : s.su ? [{ text: "Not granted", color: "#8A5A1E" }] : [{ text: "No root", color: "#3D4450" }]) : [],
                 value: s.rootGranted ? "✓" : "",
                 enabled: function () { return permPage.android && !!permPage.s.su },
                 activate: function () { if (permPage.perm) permPage.perm.request("root") } })

        r.push({ type: "section", label: "Android" })
        r.push({ type: "button", label: "DeckOS in Android's settings", desc: "Everything else Android lets you set for DeckOS",
                 enabled: function () { return permPage.android },
                 activate: function () { if (permPage.perm) permPage.perm.request("app") } })
        return r
    }

    rows: (s, ig ? [ig.shortcutRunning, ig.shortcutEnabled, ig.privileged] : null, buildRows())
}
