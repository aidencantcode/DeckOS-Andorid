// DECKOS: the Library's OTHER tab: every app on the device as a list (deckos.storage.apps). Yours first, then
// at the bottom Android's own apps and the hidden ones that have no icon in a launcher. A opens an app,
// X has the rest: Add to collection, Android's page, uninstall.
import QtQuick 2.15
import "settings/parts"

FocusScope {
    id: page
    property alias gridView: list            // the Library steers the list on screen under this name
    readonly property var st: (typeof deckos !== "undefined" && deckos) ? deckos.storage : null
    readonly property var apps: st ? st.apps : []
    property bool showSystem: api.memory.has("otherShowSystem") ? api.memory.get("otherShowSystem") : true
    onShowSystemChanged: api.memory.set("otherShowSystem", showSystem)
    readonly property bool menuOpen: menu.visible
    signal up()
    signal collect(var app) // Add to collection…: the Library opens its picker

    readonly property var rows: {
        var mine = [], system = [], hidden = [], out = []
        for (var i = 0; i < apps.length; i++) {
            var a = apps[i]
            if (!a.launchable) hidden.push(a); else if (a.system) system.push(a); else mine.push(a)
        }
        out.push({ head: "Your apps", count: mine.length })
        out = out.concat(mine)
        out.push({ head: "Android system", count: system.length + hidden.length, toggle: true })
        if (showSystem) {
            out = out.concat(system)
            if (hidden.length) { out.push({ head: "Hidden system apps and services", count: hidden.length }); out = out.concat(hidden) }
        }
        return out
    }
    function selectable(i) { var r = rows[i]; return !!r && (!r.head || !!r.toggle) }
    function step(d) {
        for (var i = list.currentIndex + d; i >= 0 && i < rows.length; i += d)
            if (selectable(i)) { list.currentIndex = i; sNav.stop(); sNav.play(); return true }
        return false
    }
    function act(r) {
        if (!r) return
        sAccept.stop(); sAccept.play()
        if (r.toggle) { showSystem = !showSystem; return }
        if (r.launchable) st.openApp(r.package); else st.openAppInfo(r.package)
    }
    function options(r) {
        if (!r || r.head) return
        sAccept.stop(); sAccept.play()
        var o = []
        if (r.launchable) {
            o.push({ label: "Open", run: function () { st.openApp(r.package) } })
            o.push({ label: "Add to collection…", run: function () { page.collect(r) } })
        }
        o.push({ label: "Android's app page", run: function () { st.openAppInfo(r.package) } })
        if (!r.system) o.push({ label: "Uninstall", danger: true, run: function () { st.uninstall(r.package) } })
        menu.show({ title: r.title, text: r.package + (r.size > 0 ? "  ·  " + sizeText(r.size) : ""), rows: o })
    }
    function sizeText(b) { return b >= 1e9 ? (b / 1073741824).toFixed(2) + " GB" : b > 0 ? Math.max(1, Math.round(b / 1048576)) + " MB" : "" }

    onVisibleChanged: if (visible && st) st.loadApps()
    Component.onCompleted: if (visible && st) st.loadApps()
    onRowsChanged: Qt.callLater(function () { if (!page.selectable(list.currentIndex)) { list.currentIndex = 0; page.step(1) } })

    ListView {
        id: list
        anchors { fill: parent; leftMargin: 60; rightMargin: 60; topMargin: 10 }
        clip: true
        model: page.rows.length
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 140
        highlightMoveVelocity: -1
        highlightRangeMode: ListView.ApplyRange
        preferredHighlightBegin: 100
        preferredHighlightEnd: height - 100
        cacheBuffer: 500
        keyNavigationEnabled: false

        Keys.onPressed: {
            if (event.key === Qt.Key_Down) { page.step(1); event.accepted = true }
            else if (event.key === Qt.Key_Up) { if (!page.step(-1)) page.up(); event.accepted = true }
            else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) event.accepted = true
            else if (event.isAutoRepeat) return
            else if (api.keys.isAccept(event)) { page.act(page.rows[currentIndex]); event.accepted = true }
            else if (api.keys.isDetails(event)) { page.options(page.rows[currentIndex]); event.accepted = true }
            else if (api.keys.isFilters(event)) event.accepted = true // nothing to sort here
        }

        delegate: Item {
            readonly property var r: page.rows[index] || ({})
            readonly property bool head: !!r.head
            readonly property bool sel: list.activeFocus && list.currentIndex === index
            width: list.width
            height: head ? 74 : 78

            Rectangle {
                anchors.fill: parent
                visible: !parent.head
                color: sel ? "#3d4450" : "#23262e"
                Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 90 } height: 1; color: "#12ffffff" }
            }
            Rectangle { visible: parent.head && !!r.toggle && sel; anchors { fill: parent; topMargin: 18; bottomMargin: 4 } radius: 3; color: "#3d4450" }
            Text {
                visible: parent.head
                anchors { left: parent.left; leftMargin: r.toggle ? 14 : 0; bottom: parent.bottom; bottomMargin: 16 }
                text: (r.toggle ? (page.showSystem ? "▼  " : "▶  ") : "") + (r.head || "") + "  <font color='#8b929a'>" + (r.count || 0) + "</font>"
                textFormat: Text.StyledText
                color: "white"; font.family: bold.name; font.pixelSize: 24
            }
            Item {
                anchors.fill: parent
                visible: !parent.head
                Rectangle {
                    x: 16; anchors.verticalCenter: parent.verticalCenter
                    width: 54; height: 54; radius: 12
                    color: icon.status === Image.Ready ? "transparent" : "#3a4a5f"
                    Text { anchors.centerIn: parent; visible: icon.status !== Image.Ready; text: String(r.title || "?").charAt(0).toUpperCase(); color: "white"; font.family: extrabold.name; font.pixelSize: 26 }
                    Image { id: icon; anchors.fill: parent; source: r.package ? "image://androidicons/" + r.package : ""; sourceSize: Qt.size(108, 108); fillMode: Image.PreserveAspectFit; asynchronous: true }
                }
                Column {
                    anchors { left: parent.left; leftMargin: 90; right: size.left; rightMargin: 20; verticalCenter: parent.verticalCenter }
                    spacing: 4
                    Text { width: parent.width; text: r.title || ""; color: "white"; elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 23 }
                    Text { width: parent.width; text: r.package || ""; color: "#8b929a"; elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 15 }
                }
                Text { id: size; anchors { right: parent.right; rightMargin: 24; verticalCenter: parent.verticalCenter } text: page.sizeText(r.size || 0); color: "#b8bcbf"; font.family: bold.name; font.pixelSize: 19 }
            }
            MouseArea {
                anchors.fill: parent
                enabled: page.selectable(index)
                onClicked: { list.currentIndex = index; list.forceActiveFocus(); page.act(r) }
                onPressAndHold: { list.currentIndex = index; list.forceActiveFocus(); page.options(r) }
            }
        }
        Text {
            visible: page.apps.length === 0
            anchors.centerIn: parent
            text: Qt.platform.os === "android" ? "Reading the installed apps…" : "The apps on the handheld are listed here"
            color: "#8b929a"; font.family: bold.name; font.pixelSize: 26
        }
    }
    ChoiceMenu { id: menu; parent: page; onClosed: list.forceActiveFocus() }
}
