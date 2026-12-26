// DECKOS: the page behind the picture at the top right, laid out like Steam Big Picture's: who you are,
// your status, Do Not Disturb, shortcuts, your play time and the RetroAchievements account.
// B goes back to where it was opened from.
import QtQuick 2.15
import "settings/parts"

FocusScope {
    id: page
    anchors.fill: parent
    focus: true
    property var theme

    readonly property var dk: (typeof deckos !== "undefined" && deckos) ? deckos : null
    readonly property bool signedIn: !!theme && theme.savedUsername !== ""
    readonly property string running: dk && dk.ingame.running ? dk.ingame.runningTitle : ""

    // rows of the page; the tiles are one row with columns
    readonly property var stops: ["profile", "status", "dnd", "immersive", "tiles", "account"]
    property int current: 0
    property int column: 0
    function sel(name) { return stops[current] === name }
    readonly property int columns: sel("tiles") ? tiles.length : sel("account") ? 2 : 1
    onCurrentChanged: column = 0

    readonly property var statuses: ["Online", "Away", "Invisible"]
    property int status: api.memory.has("profileStatus") ? api.memory.get("profileStatus") : 0
    onStatusChanged: api.memory.set("profileStatus", status)
    readonly property color statusColor: status === 0 ? "#57cbde" : "#8b929a"
    readonly property string statusText: running !== "" && status === 0 ? "Playing " + running : statuses[status]

    readonly property var tiles: [
        { label: "Your profile", icon: "F", go: "settings/profile.qml" },
        { label: "Accounts and keys", icon: "../assets/menu-icons/shield.svg", go: "settings/scraping.qml" },
        { label: "Storage", icon: "../assets/menu-icons/drive.svg", go: "settings/storage.qml" }
    ]

    readonly property int gameCount: api.allGames.count
    readonly property var totals: {
        var secs = 0, played = 0
        for (var i = 0; i < api.allGames.count; i++) {
            var g = api.allGames.get(i)
            if (g && g.playTime > 0) { secs += g.playTime; played++ }
        }
        return { secs: secs, played: played }
    }
    function hours(s) { return s >= 36000 ? Math.round(s / 3600) + " h" : s >= 3600 ? (s / 3600).toFixed(1) + " h" : Math.round(s / 60) + " min" }

    function sound(s) { try { s.stop(); s.play() } catch (e) {} }
    function back() { sound(sBack); theme.openPage(theme.accountReturnPage) }
    function signIn() { theme.loginReturnPage = 15; theme.openPage(13) }
    function signOut() {
        menu.show({ title: "Sign out of RetroAchievements?", text: "Achievements stop showing in DeckOS. Your progress stays on RetroAchievements.",
                    rows: [{ label: "Sign out", danger: true, run: function () { theme.savedUsername = ""; theme.savedApiKey = "" } }] })
    }
    function accept() {
        var s = stops[current]
        if (s === "status") { status = (status + 1) % statuses.length; sound(sNav); return }
        sound(sAccept)
        if (s === "profile") {
            if (signedIn) Qt.openUrlExternally("https://retroachievements.org/user/" + encodeURIComponent(theme.savedUsername))
            else theme.openSettingsPage("settings/profile.qml")
        }
        else if (s === "dnd") theme.doNotDisturb = !theme.doNotDisturb
        else if (s === "immersive") { if (dk) dk.ingame.immersive = !dk.ingame.immersive }
        else if (s === "tiles") theme.openSettingsPage(tiles[column].go)
        else if (s === "account") { if (signedIn && column === 0) signOut(); else signIn() }
    }
    function resumeFocus() { if (menu.visible) menu.forceActiveFocus(); else page.forceActiveFocus() }

    Keys.onPressed: {
        if (menu.visible) return
        event.accepted = true
        if (event.key === Qt.Key_Up) { if (current > 0) { current--; sound(sNav) } }
        else if (event.key === Qt.Key_Down) { if (current < stops.length - 1) { current++; sound(sNav) } }
        else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
            var d = event.key === Qt.Key_Right ? 1 : -1
            if (sel("status")) { status = (status + d + statuses.length) % statuses.length; sound(sNav) }
            else if (column + d >= 0 && column + d < columns) { column += d; sound(sNav) }
        }
        else if (event.isAutoRepeat) return
        else if (api.keys.isAccept(event)) accept()
        else if (api.keys.isCancel(event) || api.keys.isMenu(event)) back()
        else event.accepted = false
    }
    onCurrentItemYChanged: {
        var top = currentItemY - 30, bottom = currentItemY + currentItemH + 30
        if (top < flick.contentY) flick.contentY = Math.max(0, current === 0 ? 0 : top)
        else if (bottom > flick.contentY + flick.height) flick.contentY = Math.min(Math.max(0, flick.contentHeight - flick.height), bottom - flick.height)
    }
    readonly property var cards: [profileCard, statusCard, dndCard, immersiveCard, tileRow, accountCard]
    readonly property real currentItemY: cards[current] ? cards[current].y : 0
    readonly property real currentItemH: cards[current] ? cards[current].height : 0

    Rectangle {
        anchors.fill: parent
        visible: !page.theme || !page.theme.hasCustomBackground
        gradient: Gradient {
            GradientStop { position: 0; color: "#182234" }
            GradientStop { position: 0.55; color: "#10141c" }
            GradientStop { position: 1; color: "#0b0d11" }
        }
    }
    MouseArea { anchors.fill: parent } // taps stay on this page

    component Card: Rectangle {
        property bool sel: false
        width: column1.width
        radius: 3
        color: sel ? "#3d4450" : "#23262e"
        Behavior on color { ColorAnimation { duration: 100 } }
    }
    component Switch: Rectangle {
        property bool on: false
        width: 58; height: 33; radius: 17
        color: on ? page.theme.accent : "#5d6472"
        Rectangle { width: 33; height: 33; radius: 17; x: on ? 25 : 0; Behavior on x { NumberAnimation { duration: 120 } } }
    }
    component Pill: Rectangle {
        property string label: ""
        property bool sel: false
        signal clicked()
        width: Math.max(170, pillLabel.implicitWidth + 48); height: 54; radius: 3
        color: sel ? "white" : "#3d4450"
        Text { id: pillLabel; anchors.centerIn: parent; text: parent.label; color: parent.sel ? "#16181d" : "white"; font.family: bold.name; font.pixelSize: 21 }
        MouseArea { anchors.fill: parent; onClicked: parent.clicked() }
    }

    TopStrip { anchors { right: parent.right; rightMargin: 40; top: parent.top; topMargin: 14 } }

    Flickable {
        id: flick
        anchors { fill: parent; topMargin: 90; bottomMargin: 76 }
        contentHeight: column1.height + 40
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        Behavior on contentY { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

        Column {
            id: column1
            width: Math.min(1560, page.width - 120)
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 14

            Card {
                id: profileCard
                sel: page.sel("profile")
                height: 154
                Rectangle {
                    id: avatar
                    x: 18; y: 18; width: 118; height: 118
                    color: "#16181d"
                    Image {
                        anchors.fill: parent
                        source: page.theme && page.theme.profilePictureSource !== "" ? page.theme.profilePictureSource : "../assets/logo/logo.jpg"
                        sourceSize: Qt.size(236, 236)
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                    }
                    Rectangle { anchors.right: parent.right; width: 6; height: parent.height; color: page.statusColor }
                }
                Column {
                    anchors { left: avatar.right; leftMargin: 24; right: viewPill.left; rightMargin: 20; verticalCenter: parent.verticalCenter }
                    spacing: 8
                    Text { width: parent.width; text: page.theme ? page.theme.profileDisplayName : ""; color: page.statusColor; font.family: extrabold.name; font.pixelSize: 34; elide: Text.ElideRight }
                    Text { width: parent.width; text: page.statusText; color: page.statusColor; font.family: bold.name; font.pixelSize: 21; elide: Text.ElideRight }
                }
                Pill {
                    id: viewPill
                    anchors { right: parent.right; rightMargin: 24; verticalCenter: parent.verticalCenter }
                    label: page.signedIn ? "View Profile" : "Edit Profile"
                    sel: page.sel("profile")
                    onClicked: { page.current = 0; page.accept() }
                }
            }
            Item { width: 1; height: 10 }
            Card {
                id: statusCard
                sel: page.sel("status")
                height: 92
                Column {
                    x: 24; anchors.verticalCenter: parent.verticalCenter; spacing: 5
                    Text { text: "Your status"; color: "white"; font.family: bold.name; font.pixelSize: 24 }
                    Text { text: "How your profile looks here in DeckOS"; color: "#a0a5ab"; font.family: bold.name; font.pixelSize: 18 }
                }
                Rectangle {
                    anchors { right: parent.right; rightMargin: 24; verticalCenter: parent.verticalCenter }
                    width: 300; height: 50; radius: 3
                    color: statusCard.sel ? "#67707b" : "#3d4450"
                    Rectangle { x: 18; width: 12; height: 12; radius: 6; color: page.statusColor; anchors.verticalCenter: parent.verticalCenter }
                    Text { x: 44; text: page.statuses[page.status]; color: "white"; font.family: bold.name; font.pixelSize: 21; anchors.verticalCenter: parent.verticalCenter }
                    Text { anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter } text: "▼"; color: "white"; font.pixelSize: 15 }
                }
                MouseArea { anchors.fill: parent; onClicked: { page.current = 1; page.accept() } }
            }
            Card {
                id: dndCard
                sel: page.sel("dnd")
                height: 92
                Column {
                    x: 24; anchors.verticalCenter: parent.verticalCenter; spacing: 5
                    Text { text: "Do Not Disturb"; color: "white"; font.family: bold.name; font.pixelSize: 24 }
                    Text { text: "No DeckOS notifications in the corner"; color: "#a0a5ab"; font.family: bold.name; font.pixelSize: 18 }
                }
                Switch { anchors { right: parent.right; rightMargin: 24; verticalCenter: parent.verticalCenter } on: !!page.theme && page.theme.doNotDisturb }
                MouseArea { anchors.fill: parent; onClicked: { page.current = 2; page.accept() } }
            }
            Card {
                id: immersiveCard
                sel: page.sel("immersive")
                height: 92
                Column {
                    x: 24; anchors.verticalCenter: parent.verticalCenter; spacing: 5
                    Text { text: "Immersive mode"; color: "white"; font.family: bold.name; font.pixelSize: 24 }
                    Text { text: "No recent apps and no notification shade: only the Home button leaves DeckOS"; color: "#a0a5ab"; font.family: bold.name; font.pixelSize: 18 }
                }
                Switch { anchors { right: parent.right; rightMargin: 24; verticalCenter: parent.verticalCenter } on: !!page.dk && page.dk.ingame.immersive }
                MouseArea { anchors.fill: parent; onClicked: { page.current = 3; page.accept() } }
            }
            Row {
                id: tileRow
                spacing: 14
                height: 170
                Repeater {
                    model: page.tiles.length
                    delegate: Rectangle {
                        readonly property bool on: page.sel("tiles") && page.column === index
                        width: (column1.width - 28) / 3; height: 170; radius: 3
                        color: on ? "white" : "#23262e"
                        Text {
                            visible: page.tiles[index].icon.length < 3
                            anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 34 }
                            text: visible ? page.tiles[index].icon : ""
                            font.family: icons.name; font.pixelSize: 54; color: on ? "#16181d" : "white"
                        }
                        Rectangle { // the icons are white: on the selected (white) tile they sit on a dark plate
                            visible: page.tiles[index].icon.length > 2
                            anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 26 }
                            width: 70; height: 70; radius: 10
                            color: on ? "#23262e" : "transparent"
                            Image { anchors.centerIn: parent; width: 46; height: 46; sourceSize: Qt.size(92, 92); source: parent.visible ? page.tiles[index].icon : "" }
                        }
                        Text {
                            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 24 }
                            text: page.tiles[index].label
                            color: on ? "#16181d" : "white"
                            font.family: bold.name; font.pixelSize: 22
                        }
                        MouseArea { anchors.fill: parent; onClicked: { page.current = 4; page.column = index; page.accept() } }
                    }
                }
            }
            Card { // numbers, nothing to press
                height: 104
                Row {
                    anchors.fill: parent
                    Repeater {
                        model: [ { v: page.gameCount, l: "GAMES" }, { v: page.totals.played, l: "PLAYED" }, { v: page.hours(page.totals.secs), l: "PLAY TIME" },
                                 { v: page.hours(page.dk ? page.dk.stats.weekSeconds() : 0), l: "THIS WEEK" } ]
                        delegate: Item {
                            width: column1.width / 4; height: 104
                            Column {
                                anchors.centerIn: parent; spacing: 6
                                Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.v; color: "white"; font.family: extrabold.name; font.pixelSize: 32 }
                                Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.l; color: "#a0a5ab"; font.family: bold.name; font.pixelSize: 16 }
                            }
                        }
                    }
                }
            }
            Card {
                id: accountCard
                sel: page.sel("account")
                height: 92
                Column {
                    x: 24; anchors.verticalCenter: parent.verticalCenter; spacing: 5
                    Text { text: page.signedIn ? "RetroAchievements: " + page.theme.savedUsername : "RetroAchievements"; color: "white"; font.family: bold.name; font.pixelSize: 24 }
                    Text { text: page.signedIn ? page.theme.globalUserLevel + " points" : "Sign in to see your achievements on every game page"; color: "#a0a5ab"; font.family: bold.name; font.pixelSize: 18 }
                }
                Row {
                    anchors { right: parent.right; rightMargin: 24; verticalCenter: parent.verticalCenter }
                    spacing: 12
                    Pill { visible: page.signedIn; label: "Sign Out"; sel: accountCard.sel && page.column === 0; onClicked: { page.current = 5; page.signOut() } }
                    Pill { label: page.signedIn ? "Change Account" : "Sign In"; sel: accountCard.sel && (page.column === 1 || !page.signedIn); onClicked: { page.current = 5; page.signIn() } }
                }
            }
        }
    }

    HintBar {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        hints: [{ key: "A", label: "Select", run: function () { page.accept() } }, { key: "B", label: "Back", run: function () { page.back() } }]
    }

    ChoiceMenu { id: menu; onClosed: page.forceActiveFocus() }
}
