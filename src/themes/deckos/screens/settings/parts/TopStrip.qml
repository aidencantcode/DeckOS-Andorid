// DECKOS: network, battery and clock at the top right of DeckOS's own pages
import QtQuick 2.15

Row {
    id: strip
    spacing: 26
    height: 60
    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: theme && theme.isOnline ? "°" : "o"
        font.family: icons.name; font.pixelSize: 30; color: "white"
    }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        visible: !isNaN(api.device.batteryPercent)
        text: Math.round(api.device.batteryPercent * 100) + "%" + (api.device.batteryCharging ? " +" : "")
        font.family: bold.name; font.pixelSize: 26; color: "white"
    }
    Text {
        id: clock
        anchors.verticalCenter: parent.verticalCenter
        function now() { return Qt.formatTime(new Date(), theme && theme.use24HourFormat ? "HH:mm" : "h:mm AP") }
        text: now()
        font.family: bold.name; font.pixelSize: 28; color: "white"
        Timer { interval: 5000; repeat: true; running: strip.visible; onTriggered: clock.text = clock.now() }
    }
}
