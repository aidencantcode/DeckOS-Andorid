// DECKOS: Settings > Sound, on DeckSettingsPage. The theme keeps and saves both values.
import QtQuick 2.15
import "parts"

DeckSettingsPage {
    title: "Sound"
    readonly property var th: (typeof theme !== "undefined" && theme) ? theme : null

    function volume(v) {
        if (!th) return
        th.interfaceVolume = Math.round(Math.max(0, Math.min(1, v)) * 100) / 100
        th.interfaceSoundEnabled = th.interfaceVolume > 0
    }
    rows: [
        { type: "section", label: "Interface" },
        { type: "toggle", label: "Interface sounds", desc: "Navigation and menu sounds",
          value: function () { return th ? th.interfaceSoundEnabled : true },
          toggle: function () { if (th) th.interfaceSoundEnabled = !th.interfaceSoundEnabled } },
        { type: "slider", label: "Volume",
          enabled: function () { return !!th && th.interfaceSoundEnabled },
          value: function () { return th ? th.interfaceVolume : 1 },
          set: function (v) { volume(v) },
          next: function () { volume(th.interfaceVolume + 0.05) }, prev: function () { volume(th.interfaceVolume - 0.05) } }
    ]
}
