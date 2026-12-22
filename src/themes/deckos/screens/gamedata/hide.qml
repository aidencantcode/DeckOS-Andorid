// DECKOS: a game's Properties › Delete / Hide (in red). Hide takes it out of DeckOS only (Settings › Library ›
// Hidden apps brings it back); Delete uninstalls an Android app (Android's own dialog) or deletes the
// game's ROM files / game folder, after a second press. deckos.collections.hideGame, deckos.deleteGame.
import QtQuick 2.15
import "../settings/parts"

DeckSettingsPage {
    id: hidePage
    title: "Delete / Hide"

    readonly property var game: (typeof theme !== "undefined" && theme) ? theme.currentGame : null
    readonly property var api_: (typeof deckos !== "undefined" && deckos) ? deckos : null
    property var info: ({ kind: "none" })
    property bool confirming: false
    property string message: ""

    function refresh() { info = (api_ && game) ? api_.gameDeleteInfo(game) : ({ kind: "none" }); confirming = false }
    Component.onCompleted: refresh()
    onGameChanged: refresh()

    function leave() {
        // the game is gone from the library: back to where Properties was opened from (not its page)
        var back = theme.propertiesReturnPage === 8 ? 1 : theme.propertiesReturnPage
        theme.openPage(back)
    }

    function buildRows() {
        var r = []
        var i = info || {}
        var isApp = i.kind === "app"
        if (message !== "") r.push({ type: "info", label: message })

        r.push({ type: "section", label: "Hide" })
        r.push({ type: "button", label: "Hide from DeckOS",
                 desc: "It leaves your library and collections; nothing is deleted. Bring it back in Settings › Library › Hidden apps",
                 activate: function () {
                     if (hidePage.api_ && hidePage.api_.collections.hideGame(hidePage.game)) hidePage.leave()
                     else hidePage.message = "This one can't be hidden (it has no file or app to recognise it by)"
                 } })

        r.push({ type: "section", label: "Delete" })
        if (i.kind === "none") {
            r.push({ type: "info", label: "Nothing to delete", desc: "This entry has no files or app DeckOS can remove - hide it instead" })
            return r
        }
        var paths = i.paths || []
        var folders = i.folders || []
        var files = i.files || []
        var what = isApp ? "Uninstall " + (game ? game.title : "the app")
                 : folders.length > 0 ? (files.length > 0 ? "Delete the game's folder and files" : "Delete the game's folder")
                 : (files.length === 1 ? "Delete the game's file" : "Delete the game's " + files.length + " files")
        r.push({ type: "button", danger: true,
                 label: confirming ? "Press A again to " + (isApp ? "uninstall" : "delete") + " - it can't be undone" : what,
                 desc: isApp ? "Android asks you to confirm: the app and its data go away (" + i.package + ")"
                             : "Gone from your storage for good: " + (folders.length > 0 ? "the whole folder and everything listed below"
                                                                                           : "everything listed below"),
                 activate: function () {
                     if (!hidePage.confirming) { hidePage.confirming = true; return }
                     hidePage.confirming = false
                     var err = hidePage.api_.deleteGame(hidePage.game)
                     if (err !== "") { hidePage.message = err; return }
                     if (!isApp) hidePage.leave()
                     else hidePage.message = "Uninstalling… your library reloads when you're back"
                 } })
        if (confirming)
            r.push({ type: "button", label: "Cancel", activate: function () { hidePage.confirming = false } })
        if (!isApp) {
            r.push({ type: "section", label: "What goes" })
            for (var k = 0; k < folders.length; k++)
                r.push({ type: "info", label: folders[k], desc: "Folder, with everything in it" })
            for (var m = 0; m < files.length; m++)
                r.push({ type: "info", label: files[m] })
            if (i.keptFolder) {
                r.push({ type: "section", label: "What stays" })
                r.push({ type: "info", label: i.keptFolder,
                         desc: "Not named like this game, or shared with another one: delete it in a file manager if you want it gone" })
            }
        }
        return r
    }

    rows: (info, confirming, message, buildRows())
}
