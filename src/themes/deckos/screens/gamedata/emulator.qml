// DECKOS: a game's Properties › Game Settings: opens the emulator the game starts in (its own menu, without
// the game), so its graphics, controls and folders can be changed without looking for it among the apps.
import QtQuick 2.15
import "../settings/parts"

DeckSettingsPage {
    id: emuPage
    title: "Game Settings"

    readonly property var game: (typeof theme !== "undefined" && theme) ? theme.currentGame : null
    readonly property var emu: (game && typeof deckos !== "undefined" && deckos) ? deckos.gameEmulatorApp(game) : ({})
    property string message: ""
    onGameChanged: message = ""

    function buildRows() {
        var r = []
        if (!emu.package) {
            r.push({ type: "info", label: "No emulator found", desc: "This game's launch command doesn't name an app (Properties › Details)" })
            return r
        }
        if (message !== "") r.push({ type: "info", label: "Not opened", desc: message })
        r.push({ type: "section", label: "Emulator" })
        r.push({ type: "button", label: "Open Game Settings", desc: "Opens " + emu.name + " without the game, to change its settings",
                 activate: function () { emuPage.message = deckos.openGameEmulator(game) } })
        r.push({ type: "info", label: emu.name, desc: emu.package })
        return r
    }

    rows: (game, message, buildRows())
}
