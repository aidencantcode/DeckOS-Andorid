// DECKOS: a big picture of the game page (hero, logo, poster). An AnimatedImage always decodes on the
// interface's thread, at full size: opening a game stood still while a 3840 px hero was decoded twice and
// its logo twice. This one comes from the thumbnail cache (theme.thumb), read in the background at the size
// it is drawn, and fades in. Only with animated covers on do moving pictures (GIF, WebP) load as they are.
import QtQuick 2.15

Item {
    id: art

    property string raw: ""                 // theme.getAssetSource(...)
    property size drawn: Qt.size(0, 0)      // the size to read it at, 0 = follows the other side. Don't bind
                                            // it to an animated size: every change would load it again
    property int fillMode: Image.PreserveAspectFit
    readonly property bool moving: theme.animatedCovers && /\.(gif|webp)(\?|$)/i.test(raw)
    readonly property bool ready: moving ? (!!movie.item && movie.item.status === AnimatedImage.Ready)
                                         : still.status === Image.Ready

    Image {
        id: still
        anchors.fill: parent
        source: art.moving ? "" : theme.thumb(art.raw)
        sourceSize: art.drawn
        fillMode: art.fillMode
        asynchronous: true
        mipmap: true
        opacity: status === Image.Ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 180; easing.type: Easing.OutQuad } }
    }
    Loader {
        id: movie
        anchors.fill: parent
        active: art.moving
        sourceComponent: AnimatedImage {
            source: art.raw
            fillMode: art.fillMode
            mipmap: true
            playing: art.visible && status === AnimatedImage.Ready
        }
    }
}
