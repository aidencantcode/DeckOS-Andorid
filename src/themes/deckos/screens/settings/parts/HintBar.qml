// DECKOS: the button hints at the bottom of DeckOS's own pages, like the big pages' bars.
// hints: [{ key ("A", "B", "X", "Y"), label, run() }]
import QtQuick 2.15

Rectangle {
    id: bar
    property var hints: []
    height: 76
    color: "#0b0d11"

    // the controller font's letter for a button, in the layout and icon style picked in Settings › Controller
    function glyph(k) {
        var n = theme && theme.nintendoLayout
        var b = n ? ({ A: "B", B: "A", X: "Y", Y: "X" })[k] : k
        if (!theme || !theme.universalIcons) return b
        return ({ A: "А", B: "В", X: "Х", Y: "У" })[b]
    }

    Row {
        anchors { right: parent.right; rightMargin: 35; verticalCenter: parent.verticalCenter }
        spacing: 34
        Repeater {
            model: bar.hints.length
            delegate: Item {
                readonly property var h: bar.hints[index] || ({})
                visible: !!h.label
                width: visible ? row.width : 0
                height: 60
                Row {
                    id: row
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 12
                    Text { text: bar.glyph(h.key); font.family: icons.name; font.pixelSize: 44; color: "white"; anchors.verticalCenter: parent.verticalCenter }
                    Text { text: String(h.label || "").toUpperCase(); font.family: bold.name; font.pixelSize: 21; color: "white"; anchors.verticalCenter: parent.verticalCenter }
                }
                MouseArea { anchors.fill: parent; onClicked: if (h.run) h.run() }
            }
        }
    }
}
