// DECKOS: full screen for what the COMMUNITY tab shows: pictures, trailers, news and guides. Left / Right
// goes through the shelf, X opens the original page, A hides the text, B closes.
import QtQuick 2.15
import QtMultimedia 5.15
import "settings/parts"

FocusScope {
    id: viewer
    anchors.fill: parent
    visible: false
    z: 6000

    property var items: []
    property int index: 0
    property bool bare: false
    property bool failed: false
    readonly property var it: items[index] || ({})
    readonly property bool trailer: it.type === "trailer"
    readonly property bool textual: it.type === "news" || it.type === "guide"
    signal closed()

    function open(list, i) { items = list; index = i; bare = false; failed = false; visible = true; forceActiveFocus(); play() }
    function close() { if (!visible) return; video.stop(); video.source = ""; visible = false; items = []; closed() }
    function play() {
        video.stop()
        failed = false
        video.source = trailer ? it.url : ""
        if (trailer) video.play()
    }
    function step(d) {
        var n = index + d
        if (n < 0 || n >= items.length) return
        index = n
        sound(sNav)
        play()
    }
    function sound(s) { try { s.stop(); s.play() } catch (e) {} }

    Keys.onPressed: {
        event.accepted = true
        if (event.key === Qt.Key_Left || api.keys.isPrevPage(event)) step(-1)
        else if (event.key === Qt.Key_Right || api.keys.isNextPage(event)) step(1)
        else if (event.key === Qt.Key_Down) textFlick.contentY = Math.min(Math.max(0, textFlick.contentHeight - textFlick.height), textFlick.contentY + 140)
        else if (event.key === Qt.Key_Up) textFlick.contentY = Math.max(0, textFlick.contentY - 140)
        else if (event.isAutoRepeat) return
        else if (api.keys.isAccept(event)) {
            if (!trailer) bare = !bare
            else if (video.playbackState === MediaPlayer.PlayingState) video.pause()
            else video.play()
        }
        else if (api.keys.isDetails(event)) { if (it.link) Qt.openUrlExternally(it.link) }
        else if (api.keys.isCancel(event)) { sound(sBack); close() }
    }

    Rectangle { anchors.fill: parent; color: "black"; MouseArea { anchors.fill: parent; onClicked: viewer.bare = !viewer.bare } }

    Image { // the small one at once, the full one over it when it is there
        anchors.fill: parent
        source: viewer.visible && !viewer.textual ? (it.thumb || "") : ""
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        visible: full.status !== Image.Ready && !video.hasVideo
    }
    Image {
        id: full
        anchors.fill: parent
        source: viewer.visible && !viewer.textual && !viewer.trailer ? (it.full || it.image || "") : ""
        sourceSize.width: 1920
        fillMode: Image.PreserveAspectFit
        asynchronous: true
    }
    Video {
        id: video
        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectFit
        visible: viewer.trailer
        onErrorChanged: if (error !== MediaPlayer.NoError && viewer.trailer) viewer.failed = true
    }
    SteamSpinner {
        anchors.centerIn: parent
        visible: viewer.visible && !viewer.failed && (full.status === Image.Loading || viewer.trailer && video.position === 0)
    }
    Text {
        anchors.centerIn: parent
        visible: viewer.failed || full.status === Image.Error && !viewer.trailer && !viewer.textual
        text: viewer.trailer ? "This device couldn't play the trailer" : "The picture couldn't be loaded"
        color: "#b8bcbf"; font.family: bold.name; font.pixelSize: 26
    }

    Rectangle { // news and guides: something to read
        visible: viewer.textual
        anchors { fill: parent; bottomMargin: 76 }
        color: "#0F1318"
        Flickable {
            id: textFlick
            anchors { fill: parent; topMargin: 90; bottomMargin: 20; leftMargin: parent.width * 0.16; rightMargin: parent.width * 0.16 }
            contentHeight: article.height
            clip: true
            Behavior on contentY { NumberAnimation { duration: 160 } }
            Column {
                id: article
                width: parent.width
                spacing: 24
                Image { width: parent.width; height: status === Image.Ready ? Math.min(420, width * implicitHeight / Math.max(1, implicitWidth)) : 0; source: viewer.visible && viewer.textual ? (it.image || "") : ""; fillMode: Image.PreserveAspectCrop; asynchronous: true }
                Text { width: parent.width; text: it.title || ""; color: "white"; wrapMode: Text.WordWrap; font.family: extrabold.name; font.pixelSize: 38 }
                Text { width: parent.width; text: it.text || ""; color: "#c7ccd3"; wrapMode: Text.WordWrap; lineHeight: 1.3; font.family: bold.name; font.pixelSize: 23 }
                Text { width: parent.width; visible: !!it.link; text: "X opens the whole article"; color: "#8b929a"; font.family: bold.name; font.pixelSize: 19 }
            }
        }
    }

    Text { // who made it
        visible: !viewer.bare && !viewer.textual && text !== ""
        anchors { left: parent.left; leftMargin: 40; bottom: bar.top; bottomMargin: 18 }
        width: parent.width * 0.7
        text: [it.title || "", it.author || ""].filter(function (s) { return s !== "" }).join("   ·   ")
        color: "white"; style: Text.Outline; styleColor: "#80000000"
        elide: Text.ElideRight; font.family: bold.name; font.pixelSize: 23
    }
    HintBar {
        id: bar
        visible: !viewer.bare || viewer.textual
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        color: "#cc0b0d11"
        hints: [ { key: "X", label: it.link ? "Open page" : "", run: function () { if (it.link) Qt.openUrlExternally(it.link) } },
                 { key: "A", label: viewer.trailer ? "Pause" : viewer.textual ? "" : "Hide text", run: function () { if (viewer.trailer) { if (video.playbackState === MediaPlayer.PlayingState) video.pause(); else video.play() } else viewer.bare = true } },
                 { key: "B", label: "Back", run: function () { viewer.close() } } ]
        Text { x: 40; anchors.verticalCenter: parent.verticalCenter; text: (viewer.index + 1) + " / " + viewer.items.length; color: "#b8bcbf"; font.family: bold.name; font.pixelSize: 21 }
    }
}
