// DECKOS: Settings > General, rebuilt on DeckSettingsPage. StMini's page only had a placeholder
// language box and the clock format; Pegasus's general settings live here now.
import QtQuick 2.15
import QtQml 2.15
import "parts"

DeckSettingsPage {
    id: generalPage
    title: "General"

    readonly property var th: (typeof theme !== "undefined" && theme) ? theme : null
    readonly property bool isAndroid: Qt.platform.os === "android"

    Instantiator { id: localeList; model: Internal.settings.locales; delegate: QtObject { readonly property string name: model.name } }

    readonly property var hideDelays: [
        { label: "Immediately", value: 0 },
        { label: "After 2 seconds", value: 2 },
        { label: "After 5 seconds", value: 5 },
        { label: "After 10 seconds", value: 10 },
        { label: "Never", value: -1 }
    ]
    function hideDelayIndex() {
        for (var i = 0; i < hideDelays.length; i++)
            if (hideDelays[i].value === Internal.settings.hideDelayAfterLaunch) return i
        return 0
    }
    readonly property var trailerModes: ["Off", "Muted", "With sound"]
    readonly property var trailerDelays: [2, 3, 5, 8]
    function cycleTrailerDelay(step) {
        if (!th) return
        var i = trailerDelays.indexOf(th.trailerDelay)
        var n = trailerDelays.length
        th.trailerDelay = trailerDelays[((i < 0 ? 1 : i) + step + n) % n]
    }
    function cycleLocale(step) {
        var n = localeList.count
        if (n < 2) return
        Internal.settings.locales.currentIndex = (Internal.settings.locales.currentIndex + step + n) % n
    }
    function cycleHideDelay(step) {
        var n = hideDelays.length
        Internal.settings.hideDelayAfterLaunch = hideDelays[(hideDelayIndex() + step + n) % n].value
    }

    // DECKOS 0.2.4: Size. One slider for everything and one per area; A puts the standard size back
    readonly property var areas: [
        ["home", "Home", ""], ["library", "Library", ""], ["game", "Game page", "The page of one game, its tabs and achievements"],
        ["store", "Store, Friends and Downloads", ""], ["media", "Media", ""], ["search", "Search", ""],
        ["settings", "Settings", "This page changes while you slide"], ["menu", "Side menu", ""], ["toasts", "Notifications", ""]
    ]
    function scaleRow(label, desc, get, set, reset) {
        return { type: "slider", label: label, desc: desc,
                 value: function () { return get() - 0.5 }, text: function () { return Math.round(get() * 100) + "%" },
                 next: function () { set(Math.min(1.5, get() + 0.05)) }, prev: function () { set(Math.max(0.5, get() - 0.05)) },
                 set: function (p) { set(0.5 + Math.round(p * 20) / 20) }, reset: reset }
    }
    function countRow(label, desc, name) {
        return { type: "slider", label: label, desc: desc,
                 value: function () { return th ? (th[name] - 3) / 5 : 0 }, text: function () { return th ? String(th[name]) : "" },
                 next: function () { if (th) th[name] = Math.min(8, th[name] + 1) }, prev: function () { if (th) th[name] = Math.max(3, th[name] - 1) },
                 set: function (p) { if (th) th[name] = 3 + Math.round(p * 5) }, reset: function () { if (th) th[name] = 3 } }
    }

    function buildRows() {
        var r = []
        r.push({ type: "section", label: "System" })
        r.push({ type: "choice", label: "Language",
                 value: function () { return Internal.settings.locales.currentName },
                 next: function () { generalPage.cycleLocale(1) }, prev: function () { generalPage.cycleLocale(-1) } })
        r.push({ type: "toggle", label: "24-Hour Format", desc: "Display time in 24-hour format.",
                 value: function () { return th ? th.use24HourFormat : true },
                 toggle: function () { if (th) th.use24HourFormat = !th.use24HourFormat } })
        if (!isAndroid)
            r.push({ type: "toggle", label: "Fullscreen",
                     value: function () { return Internal.settings.fullscreen },
                     toggle: function () { Internal.settings.fullscreen = !Internal.settings.fullscreen } })
        // DECKOS: was the only option of the Power tab
        r.push({ type: "toggle", label: "Show battery percent", desc: "Show the battery percentage on the top bar",
                 value: function () { return th ? th.showBatteryPercent : true },
                 toggle: function () { if (th) th.showBatteryPercent = !th.showBatteryPercent } }) // the theme saves it
        r.push({ type: "toggle", label: "Mouse and touch",
                 desc: "Show the pointer and react to clicks and taps",
                 value: function () { return Internal.settings.mouseSupport },
                 toggle: function () { Internal.settings.mouseSupport = !Internal.settings.mouseSupport } })
        // DECKOS: Android keeps DeckOS loaded while playing instead (Settings > Overlay); PC only
        if (!isAndroid)
            r.push({ type: "choice", label: "Hide DeckOS after launching a game",
                     desc: "When the game takes over the screen",
                     value: function () { return generalPage.hideDelays[generalPage.hideDelayIndex()].label },
                     next: function () { generalPage.cycleHideDelay(1) }, prev: function () { generalPage.cycleHideDelay(-1) } })

        // DECKOS 0.2.4: nothing but Home leaves DeckOS (Android's own lock-task / full-screen modes)
        r.push({ type: "toggle", label: "Immersive mode",
                 desc: "No recent apps, notification shade or pop-ups while you're in DeckOS. The Home button takes you out",
                 value: function () { return typeof deckos !== "undefined" && !!deckos && deckos.ingame.immersive },
                 toggle: function () { deckos.ingame.immersive = !deckos.ingame.immersive } })

        r.push({ type: "section", label: "Size" })
        r.push(scaleRow("Whole interface", "Everything together. Press A on any slider for its standard size",
                        function () { return th ? th.uiScale : 1 }, function (s) { if (th) th.setUiScale(s) }, function () { if (th) th.setUiScale(1) }))
        for (var i = 0; i < areas.length; i++)
            r.push((function (a) {
                return scaleRow(a[1], a[2], function () { return th ? (th.areaScales, th.areaScale(a[0])) : 1 },
                                function (s) { if (th) th.setAreaScale(a[0], s) }, function () { if (th) th.setAreaScale(a[0], 0) })
            })(areas[i]))
        r.push(countRow("Library: games per row", "Fewer makes the covers bigger", "libraryRows"))
        r.push(countRow("Search: games per row", "", "searchRows"))
        r.push({ type: "slider", label: "Home: size of the games", desc: "",
                 value: function () { return th ? (th.gameListSize - 1) / 4 : 0 }, text: function () { return th ? th.gameListSize + " / 5" : "" },
                 next: function () { if (th) th.gameListSize = Math.min(5, th.gameListSize + 1) },
                 prev: function () { if (th) th.gameListSize = Math.max(1, th.gameListSize - 1) },
                 set: function (p) { if (th) th.gameListSize = 1 + Math.round(p * 4) }, reset: function () { if (th) th.gameListSize = 2 } })

        r.push({ type: "section", label: "Smoothness" })
        r.push({ type: "toggle", label: "Frosted glass bars", desc: "Blurs what is behind the button hints and the side menu. Off is smoother",
                 value: function () { return th ? th.glassBars : false },
                 toggle: function () { if (th) th.glassBars = !th.glassBars } })

        // DECKOS: the game page's trailer (the game's video behind its logo)
        r.push({ type: "section", label: "Game page" })
        r.push({ type: "choice", label: "Trailers",
                 desc: "The game's own video, or Steam's trailer when it has one, fades in behind its logo",
                 value: function () { return th ? generalPage.trailerModes[th.trailerMode] : "Muted" },
                 next: function () { if (th) th.trailerMode = (th.trailerMode + 1) % 3 },
                 prev: function () { if (th) th.trailerMode = (th.trailerMode + 2) % 3 } })
        r.push({ type: "choice", label: "Trailer delay",
                 enabled: function () { return !!th && th.trailerMode > 0 },
                 value: function () { return th ? th.trailerDelay + " seconds" : "3 seconds" },
                 next: function () { generalPage.cycleTrailerDelay(1) }, prev: function () { generalPage.cycleTrailerDelay(-1) } })
        return r
    }
    rows: buildRows()
}
