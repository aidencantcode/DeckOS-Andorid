// DECKOS: a game's achievements drawn like Steam Big Picture's own page: "You've unlocked 3/47 (6%)" with
// its bar, then a panel of icons for the unlocked and one for the locked ones; the icon you are on opens
// as a card with its name, what it asks for and how many players have it. RetroAchievements, GoldBerg
// (Steam) and PlayStation trophies all come through here (RAGameInfoSection.qml loads them).
import QtQuick 2.15

FocusScope {
    id: view

    property var earned: []
    property var locked: []
    property int total: 0
    property int points: 0
    property int players: 0       // RetroAchievements: to turn "awarded to" into a percentage
    property string origin: ""    // "Steam achievements · offline (GoldBerg)", a console's name...
    property string note: ""      // how the ROM was matched
    property bool noteGood: false

    signal leave()

    readonly property bool hasFocus: earnedPanel.listFocus || lockedPanel.listFocus
    readonly property color accent: (typeof theme !== "undefined" && theme) ? theme.accent : "#1a9fff"

    function enter() {
        if (earned.length > 0) earnedPanel.take(); else lockedPanel.take()
    }
    function sound(s) { try { s.stop(); s.play() } catch (e) {} }
    function dateText(s) {
        var m = /^(\d{4})-(\d{2})-(\d{2})/.exec(s || "")
        return m ? "Unlocked " + Qt.formatDate(new Date(parseInt(m[1]), parseInt(m[2]) - 1, parseInt(m[3])), "MMM d, yyyy") : "Unlocked"
    }
    function percentText(a) {
        var p = a.rate !== undefined && a.rate !== null ? Number(a.rate) : players > 0 && a.numAwarded > 0 ? a.numAwarded / players * 100 : -1
        return p >= 0 ? Math.min(100, p).toFixed(1) + "% of players have this achievement" : ""
    }

    component Panel: Rectangle {
        id: panel
        property string label: ""
        property var items: []
        property bool open: false       // keeps its card open when the focus is elsewhere
        readonly property bool listFocus: list.activeFocus
        signal up()
        signal down()
        function take() { list.forceActiveFocus() }

        width: parent.width
        height: 208
        radius: 3
        color: "#14ffffff"
        visible: items.length > 0

        Text {
            x: 22; y: 18
            text: panel.label + "   " + panel.items.length
            color: "#8b929a"
            font.family: bold.name
            font.pixelSize: 17
        }
        ListView {
            id: list
            anchors { left: parent.left; right: parent.right; leftMargin: 20; rightMargin: 20; top: parent.top; topMargin: 54 }
            height: 132
            orientation: ListView.Horizontal
            spacing: 10
            clip: true
            model: panel.items.length
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 140
            highlightMoveVelocity: -1
            highlightRangeMode: ListView.ApplyRange
            preferredHighlightBegin: 0
            preferredHighlightEnd: width
            cacheBuffer: 600
            keyNavigationEnabled: false

            Keys.onPressed: {
                if (event.key === Qt.Key_Left) { if (currentIndex > 0) { currentIndex--; view.sound(sNav) } event.accepted = true }
                else if (event.key === Qt.Key_Right) { if (currentIndex < count - 1) { currentIndex++; view.sound(sNav) } event.accepted = true }
                else if (event.key === Qt.Key_Up) { panel.up(); event.accepted = true }
                else if (event.key === Qt.Key_Down) { panel.down(); event.accepted = true }
                else if (event.isAutoRepeat) return
                else if (api.keys.isNextPage(event)) { currentIndex = Math.min(count - 1, currentIndex + 8); view.sound(sNav); event.accepted = true }
                else if (api.keys.isPrevPage(event)) { currentIndex = Math.max(0, currentIndex - 8); view.sound(sNav); event.accepted = true }
                else if (api.keys.isCancel(event)) { view.leave(); event.accepted = true }
            }

            delegate: Item {
                id: tile
                readonly property var a: panel.items[index] || ({})
                readonly property bool card: ListView.isCurrentItem && (list.activeFocus || panel.open)
                readonly property bool secret: !a.earned && !!a.hidden
                width: card ? Math.min(916, list.width) : 106
                height: 128
                Behavior on width { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

                Rectangle {
                    anchors.fill: parent
                    visible: tile.card
                    radius: 3
                    color: "#3d4450"
                    border.width: list.activeFocus ? 2 : 0
                    border.color: "#b8bcbf"
                }
                Rectangle {
                    id: iconBox
                    x: tile.card ? 11 : 0
                    y: 11
                    width: 106; height: 106
                    color: "#23262e"
                    Image {
                        anchors.fill: parent
                        source: a.earned ? (a.badgeUrl || "") : (a.badgeLocked || a.badgeUrl || "")
                        sourceSize: Qt.size(160, 160)
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        opacity: !a.earned && !a.badgeLocked ? 0.35 : 1 // no grey picture of its own
                    }
                    Rectangle { // a rare one, as Steam marks them
                        anchors.fill: parent
                        visible: !!a.earned && a.rate !== undefined && a.rate !== null && Number(a.rate) < 10
                        color: "transparent"
                        border.width: 3
                        border.color: "#e5b143"
                    }
                }
                Column {
                    visible: tile.width > 400
                    anchors { left: iconBox.right; leftMargin: 20; right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter }
                    spacing: 6
                    Text { width: parent.width; text: a.title || ""; color: "white"; elide: Text.ElideRight; font.family: bold.name; font.bold: true; font.pixelSize: 22 }
                    Text {
                        width: parent.width
                        text: tile.secret ? "Hidden: its details show once it's unlocked" : (a.description || "")
                        color: "#b8bcbf"; elide: Text.ElideRight; maximumLineCount: 1; font.family: bold.name; font.pixelSize: 19
                    }
                    Text {
                        width: parent.width
                        text: [a.earned ? view.dateText(a.dateEarned) : "", a.points > 0 ? a.points + " points" : "", view.percentText(a)].filter(function (s) { return s !== "" }).join("   ·   ")
                        color: "#8b929a"; elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 17
                    }
                }
                MouseArea { anchors.fill: parent; onClicked: { list.currentIndex = index; list.forceActiveFocus(); view.sound(sNav) } }
            }
        }
    }

    Column {
        id: column
        width: parent.width
        spacing: 14

        Item {
            width: parent.width; height: 34
            Text { id: heading; text: "Achievements"; color: "white"; font.family: extrabold.name; font.pixelSize: 26 }
            Text {
                anchors { left: heading.right; leftMargin: 18; right: hint.left; rightMargin: 16; baseline: heading.baseline }
                text: [view.origin, view.points > 0 ? view.points + " points" : ""].filter(function (s) { return s !== "" }).join("   ·   ")
                      + (view.note !== "" ? "   ·   <font color='" + (view.noteGood ? "#59bf40" : "#e0a040") + "'>" + view.note + "</font>" : "")
                textFormat: Text.StyledText
                color: "#8b929a"; elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 17
            }
            Text { id: hint; anchors { right: parent.right; baseline: heading.baseline } text: "Y  as a list"; color: "#8b929a"; font.family: bold.name; font.pixelSize: 17 }
        }
        Rectangle { // You've unlocked 0/47 (0%) ======
            width: parent.width; height: 60; radius: 3
            color: "#23262e"
            Text {
                id: summary
                x: 22
                anchors.verticalCenter: parent.verticalCenter
                text: "You've unlocked " + view.earned.length + "/" + view.total + " <font color='#8b929a'><b>(" + (view.total > 0 ? Math.floor(view.earned.length / view.total * 100) : 0) + "%)</b></font>"
                textFormat: Text.StyledText
                color: "white"; font.family: bold.name; font.pixelSize: 24
            }
            Rectangle {
                anchors { left: summary.right; leftMargin: 28; right: parent.right; rightMargin: 22; verticalCenter: parent.verticalCenter }
                height: 14; radius: 7
                color: "#0b0d11"
                Rectangle {
                    height: 14; radius: 7
                    color: view.total > 0 && view.earned.length === view.total ? "#e5b143" : view.accent
                    width: view.total > 0 && view.earned.length > 0 ? Math.max(14, parent.width * view.earned.length / view.total) : 0
                }
            }
        }
        Panel {
            id: earnedPanel
            label: "UNLOCKED ACHIEVEMENTS"
            items: view.earned
            open: !lockedPanel.listFocus
            onUp: view.leave()
            onDown: if (view.locked.length > 0) { lockedPanel.take(); view.sound(sNav) }
        }
        Panel {
            id: lockedPanel
            label: "LOCKED ACHIEVEMENTS"
            items: view.locked
            open: view.earned.length === 0
            onUp: if (view.earned.length > 0) { earnedPanel.take(); view.sound(sNav) } else view.leave()
        }
    }
}
