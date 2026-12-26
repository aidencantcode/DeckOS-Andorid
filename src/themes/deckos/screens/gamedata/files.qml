// DECKOS: a game's Properties › Local Files: the folder it is in, opened in the device's file manager
// (deckos.storage.openFolder), and its files. An Android app has its page in Android's settings instead.
import QtQuick 2.15
import "../settings/parts"

DeckSettingsPage {
    id: filesPage
    title: "Local Files"

    readonly property var game: (typeof theme !== "undefined" && theme) ? theme.currentGame : null
    readonly property var st: (typeof deckos !== "undefined" && deckos) ? deckos.storage : null
    property string message: ""
    onGameChanged: message = ""

    function buildRows() {
        var r = []
        if (!st || !game) return r
        if (message !== "") r.push({ type: "info", label: "Not opened", desc: message })

        var info = deckos.gameDeleteInfo(game)
        if (info.kind === "app") {
            r.push({ type: "info", label: "This is an Android app", desc: info.package })
            r.push({ type: "button", label: "Android's app page", desc: "Its storage, permissions and force stop",
                     activate: function () { st.openAppInfo(info.package) } })
            return r
        }
        var folders = st.foldersOf(game)
        if (folders.length > 0) r.push({ type: "section", label: folders.length === 1 ? "Folder" : "Folders" })
        for (var i = 0; i < folders.length; i++) (function (f) {
            r.push({ type: "button", label: f.kind === "install" ? "Open the install folder" : f.kind === "shortcut" ? "Open the shortcut's folder" : "Open the ROM's folder", desc: f.path,
                     activate: function () { filesPage.message = st.openFolder(f.path) } })
        })(folders[i])

        var n = game.files.count
        r.push({ type: "section", label: n === 1 ? "File" : "Files" })
        for (var k = 0; k < n; k++) {
            var file = game.files.get(k)
            r.push({ type: "info", label: file.path.substring(file.path.lastIndexOf("/") + 1) || file.name, desc: file.path })
        }
        if (n === 0) r.push({ type: "info", label: "None", desc: "This is a launcher entry" })
        return r
    }

    rows: (game, message, buildRows())
}
