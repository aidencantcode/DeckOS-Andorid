// DECKOS: Settings > Controller, on DeckSettingsPage; Pegasus's button test / remapper and shortcut editor
// open over it.
import QtQuick 2.15
import "parts"

DeckSettingsPage {
    id: controllerPage
    title: "Controller"
    readonly property var th: (typeof theme !== "undefined" && theme) ? theme : null

    rows: [
        { type: "section", label: "Connected" },
        { type: "info", label: "Controller", value: function () {
              return Internal.gamepad.devices.count > 0 ? Internal.gamepad.devices.get(0).name
                   : Qt.platform.os === "android" ? "Built-in controls" : "None" } },
        { type: "section", label: "Buttons" },
        { type: "toggle", label: "Nintendo layout", desc: "Swaps the A / B and X / Y labels",
          value: function () { return th ? th.nintendoLayout : false }, toggle: function () { if (th) th.nintendoLayout = !th.nintendoLayout } },
        { type: "toggle", label: "Universal button icons", desc: "Dots that show a button's place instead of its letter",
          value: function () { return th ? th.universalIcons : false }, toggle: function () { if (th) th.universalIcons = !th.universalIcons } },
        { type: "button", label: "Test and remap buttons", activate: function () { editor.setSource("qrc:/frontend/menu/settings/GamepadEditor.qml") } },
        { type: "button", label: "Button shortcuts", desc: "Which button does what in DeckOS", activate: function () { editor.setSource("qrc:/frontend/menu/settings/KeyEditor.qml") } }
    ]

    Loader {
        id: editor
        anchors.fill: parent
        z: 100
        onLoaded: item.forceActiveFocus()
    }
    Connections {
        target: editor.item
        function onClose() { editor.source = ""; goToZone(1) }
    }
}
