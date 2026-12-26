// DECKOS: a small menu over a page (Storage, Library › Other, the Store): a title, a line under it and a
// few choices. show({ title, text, rows: [{ label, desc, danger, run() }] }); A runs one, B closes.
// A "danger" first row isn't selected by itself: a second press of A must not delete anything.
// It takes the keys while open and hands them back with closed().
import QtQuick 2.15

FocusScope {
    id: menu
    anchors.fill: parent
    visible: false
    z: 9000

    property string title: ""
    property string text: ""
    property var rows: []
    property int current: 0
    signal closed()

    function show(o) {
        title = o.title || ""
        text = o.text || ""
        rows = (o.rows || []).concat([{ label: "Cancel" }])
        current = rows[0].danger ? rows.length - 1 : 0
        visible = true
        forceActiveFocus()
    }
    function close() {
        if (!visible) return
        visible = false
        closed()
    }
    function sound(s) { try { s.stop(); s.play() } catch (e) {} }
    function pick(i) {
        var r = rows[i]
        sound(sAccept)
        close() // first: the row may open another menu
        if (r && r.run) r.run()
    }

    Keys.onPressed: {
        event.accepted = true
        if (event.key === Qt.Key_Up) { if (current > 0) { current--; sound(sNav) } }
        else if (event.key === Qt.Key_Down) { if (current < rows.length - 1) { current++; sound(sNav) } }
        else if (event.isAutoRepeat) return
        else if (api.keys.isAccept(event)) pick(current)
        else if (api.keys.isCancel(event)) { sound(sBack); close() }
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: -1000 // past the page's own edges: Settings' list and top are dimmed too
        color: "#c0000000"
        MouseArea { anchors.fill: parent; onClicked: menu.close() }
    }
    Rectangle {
        width: Math.min(760, parent.width * 0.8)
        height: column.height + 56
        anchors.centerIn: parent
        radius: 4
        color: "#23262e"
        MouseArea { anchors.fill: parent }

        Column {
            id: column
            anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: 30 }
            Text {
                x: 34; width: parent.width - 68
                text: menu.title
                color: "white"
                font.family: extrabold.name
                font.pixelSize: 30
                elide: Text.ElideRight
            }
            Text {
                x: 34; width: parent.width - 68
                visible: text !== ""
                topPadding: 8
                text: menu.text
                color: "#a0a5ab"
                font.family: bold.name
                font.pixelSize: 20
                wrapMode: Text.WordWrap
            }
            Item { width: 1; height: 20 }
            Repeater {
                model: menu.rows.length
                delegate: Rectangle {
                    readonly property var row: menu.rows[index] || ({})
                    readonly property bool sel: menu.current === index
                    width: column.width
                    height: row.desc ? 88 : 70
                    color: sel ? (row.danger ? "#b3322a" : "#3d4450") : "transparent"
                    Column {
                        x: 34; width: parent.width - 68
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        Text {
                            width: parent.width
                            text: row.label || ""
                            color: row.danger && !sel ? "#ff5a52" : "white"
                            font.family: bold.name
                            font.pixelSize: 24
                            elide: Text.ElideRight
                        }
                        Text {
                            width: parent.width
                            visible: !!row.desc
                            text: row.desc || ""
                            color: sel ? "#c7ccd3" : "#a0a5ab"
                            font.family: bold.name
                            font.pixelSize: 17
                            elide: Text.ElideMiddle
                        }
                    }
                    MouseArea { anchors.fill: parent; onClicked: menu.pick(index) }
                }
            }
        }
    }
}
