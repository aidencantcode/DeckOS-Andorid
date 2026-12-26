// DECKOS: one port of the Store's Recomps tab, laid out like a Steam game page: artwork with the logo, a big
// green or blue button, facts, what it is, what you need. deckos.updates does the work and knows its state.
import QtQuick 2.15

FocusScope {
    id: detail
    visible: false
    property var theme
    property var item: ({})
    property var st: ({})
    property int current: 0
    signal closed()

    readonly property var u: (typeof deckos !== "undefined" && deckos) ? deckos.updates : null

    function open(it) {
        item = it
        read()
        current = 0
        flick.contentY = 0
        visible = true
        forceActiveFocus()
    }
    function close() { if (visible) { visible = false; closed() } }
    function read() { st = u && item.id ? u.state(item.id) : ({}) }
    Connections {
        target: detail.visible ? detail.u : null
        function onStateChanged(id) { if (id === detail.item.id) detail.read() }
        function onInstalledChanged() { detail.read() }
    }

    readonly property var buttons: {
        var b = [], s = st.state
        if (s === "downloading") b.push({ label: Math.round((st.progress || 0) * 100) + "%   Cancel", color: "#3d4450", run: function () { u.cancel(item.id) } })
        else if (s === "installing") b.push({ label: "Installing…", color: "#3d4450", run: function () {} })
        else if (st.installed && !st.update && s !== "ready") b.push({ label: "Play", color: "#59bf40", run: function () { u.start(item.id) } })
        else if (st.tooNew) b.push({ label: "Needs a newer Android", color: "#3d4450", run: function () {} })
        else b.push({ label: s === "ready" ? "Install now" : st.installed ? "Update" : "Install", color: theme ? theme.accent : "#1a9fff", run: function () { u.updateEmulator(item.id) } })
        if (st.installed && st.update) b.push({ label: "Play", color: "#59bf40", run: function () { u.start(item.id) } })
        b.push({ label: "Project page", color: "#3d4450", run: function () { u.openPage(item.id) } })
        if (st.installed) b.push({ label: "Uninstall", color: "#3d4450", run: function () { deckos.storage.uninstall(item.package) } })
        return b
    }
    onButtonsChanged: if (current >= buttons.length) current = buttons.length - 1

    function sound(s) { try { s.stop(); s.play() } catch (e) {} }
    Keys.onPressed: {
        if (event.key === Qt.Key_Left) { if (current > 0) { current--; sound(sNav) } }
        else if (event.key === Qt.Key_Right) { if (current < buttons.length - 1) { current++; sound(sNav) } }
        else if (event.key === Qt.Key_Down) flick.contentY = Math.min(Math.max(0, flick.contentHeight - flick.height), flick.contentY + 260)
        else if (event.key === Qt.Key_Up) flick.contentY = Math.max(0, flick.contentY - 260)
        else if (event.isAutoRepeat) { event.accepted = true; return }
        else if (api.keys.isAccept(event)) { sound(sAccept); if (buttons[current]) buttons[current].run() }
        else if (api.keys.isCancel(event)) { sound(sBack); close() }
        event.accepted = true
    }

    Rectangle { anchors.fill: parent; color: "#0F1318"; MouseArea { anchors.fill: parent } }
    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: body.y + body.height + 140
        boundsBehavior: Flickable.StopAtBounds
        Behavior on contentY { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }

        Image {
            id: art
            width: parent.width; height: 560
            source: detail.visible ? (item.hero || item.grid || "") : ""
            sourceSize: Qt.size(1920, 620)
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    GradientStop { position: 0; color: "#660F1318" }
                    GradientStop { position: 0.5; color: "#000F1318" }
                    GradientStop { position: 1; color: "#0F1318" }
                }
            }
        }
        Image {
            id: logo
            x: 60; y: 200
            width: 620; height: 230
            source: detail.visible ? (item.logo || "") : ""
            sourceSize: Qt.size(1160, 800)
            fillMode: Image.PreserveAspectFit
            horizontalAlignment: Image.AlignLeft
            verticalAlignment: Image.AlignBottom
            asynchronous: true
        }
        Text {
            visible: logo.status !== Image.Ready
            x: 60; y: 360
            text: item.name || ""
            color: "white"; font.family: extrabold.name; font.pixelSize: 60
        }

        Column {
            id: body
            x: 60; y: 470
            width: parent.width - 120
            spacing: 28

            Row {
                spacing: 14
                Repeater {
                    model: detail.buttons.length
                    delegate: Rectangle {
                        readonly property var b: detail.buttons[index] || ({})
                        readonly property bool sel: detail.current === index && detail.activeFocus
                        width: Math.max(index === 0 ? 270 : 170, label.implicitWidth + 50); height: 68; radius: 3
                        color: b.color || "#3d4450"
                        border.width: sel ? 4 : 0
                        border.color: "white"
                        Text { id: label; anchors.centerIn: parent; text: b.label || ""; color: "white"; font.family: bold.name; font.pixelSize: 24 }
                        Rectangle { visible: index === 0 && st.state === "downloading"; anchors { left: parent.left; bottom: parent.bottom } height: 5; width: parent.width * (st.progress || 0); color: theme ? theme.accent : "#1a9fff" }
                        MouseArea { anchors.fill: parent; onClicked: { detail.current = index; detail.sound(sAccept); b.run() } }
                    }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    leftPadding: 22
                    spacing: 4
                    Text { text: st.state === "error" ? st.error : st.installed ? "Installed: " + st.installedVersion : "Version " + (item.version || "?") + "   ·   " + (item.size || ""); color: st.state === "error" ? "#ffb13d" : "white"; font.family: bold.name; font.pixelSize: 20 }
                    Text { text: st.installed && st.update ? "Version " + item.version + " is out" : item.released ? "Released " + Qt.formatDate(new Date(item.released), "MMMM d, yyyy") : ""; color: "#8b929a"; font.family: bold.name; font.pixelSize: 17 }
                }
            }

            Rectangle { // what it wants from you
                visible: !!item.needs
                width: parent.width; height: needsText.height + 40; radius: 3
                color: "#23262e"
                Rectangle { width: 5; height: parent.height; color: "#ffb13d" }
                Text {
                    id: needsText
                    x: 28; y: 20; width: parent.width - 56
                    text: "You bring: " + String(item.needs || "").replace(/^Your own/, "your own") + ". The port asks for it when it starts; no game data comes with it."
                    color: "#dcdedf"; wrapMode: Text.WordWrap; font.family: bold.name; font.pixelSize: 20
                }
            }

            Row {
                width: parent.width
                spacing: 40
                Column {
                    width: parent.width * 0.62
                    spacing: 14
                    Text { text: "About this port"; color: "white"; font.family: extrabold.name; font.pixelSize: 26 }
                    Text { width: parent.width; visible: text !== ""; text: item.blurb || ""; color: "#dcdedf"; wrapMode: Text.WordWrap; font.family: bold.name; font.pixelSize: 21; lineHeight: 1.2 }
                    Text { width: parent.width; visible: text !== ""; text: item.about || ""; color: "#a0a5ab"; wrapMode: Text.WordWrap; font.family: bold.name; font.pixelSize: 19; lineHeight: 1.2 }
                }
                Rectangle {
                    width: parent.width * 0.38 - 40; height: facts.height + 44; radius: 3
                    color: "#23262e"
                    Column {
                        id: facts
                        x: 24; y: 22; width: parent.width - 48
                        spacing: 12
                        Repeater {
                            model: [["Game", item.game], ["From", item.system], ["Genre", item.genre === "other" ? "" : item.genre], ["Made by", item.author],
                                    ["Stars on GitHub", item.stars > 0 ? String(item.stars) : ""], ["App", item.package]]
                            delegate: Row {
                                visible: !!modelData[1]
                                width: facts.width
                                Text { width: 170; text: modelData[0]; color: "#8b929a"; font.family: bold.name; font.pixelSize: 17 }
                                Text { width: parent.width - 170; text: modelData[1] || ""; color: "white"; elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 17 }
                            }
                        }
                    }
                }
            }
            ListView {
                visible: (item.shots || []).length > 0
                width: parent.width; height: visible ? 230 : 0
                orientation: ListView.Horizontal
                spacing: 14
                model: item.shots || []
                delegate: Image { width: 408; height: 230; source: modelData; sourceSize: Qt.size(816, 460); fillMode: Image.PreserveAspectCrop; asynchronous: true }
            }
        }
    }
}
