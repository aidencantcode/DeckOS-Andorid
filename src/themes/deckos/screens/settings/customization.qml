// DECKOS: Settings > Customization, rebuilt on DeckSettingsPage, with StMini's Accessibility page merged
// in (owner request). StMini's own SteamGridDB key field is gone: Settings > Scraping holds the one key
// the scraper and Change artwork… share. Every value lives in the theme (theme.qml), which saves it.
import QtQuick 2.15
import QtQml 2.15
import "parts"

DeckSettingsPage {
    id: customizationPage
    title: "Customization"

    readonly property var th: (typeof theme !== "undefined" && theme) ? theme : null

    // only read when DeckOS starts, so it isn't one of the theme's properties
    property bool showBootAnimation: api.memory.has("showBootAnimation") ? api.memory.get("showBootAnimation") : true
    onShowBootAnimationChanged: api.memory.set("showBootAnimation", showBootAnimation)

    readonly property var sizeNames: ["Smallest", "Small", "Medium", "Large", "Largest"]

    function step(name, delta, min, max) {
        if (!th) return
        th[name] = Math.max(min, Math.min(max, th[name] + delta))
    }
    function cycle(name, min, max) {
        if (!th) return
        th[name] = th[name] >= max ? min : th[name] + 1
    }
    function scaleStep(delta) {
        if (!th) return
        th.interfaceScale = Math.round(Math.max(0, Math.min(1, th.interfaceScale + delta)) * 100) / 100
    }

    // DECKOS 0.2.0: background, accent, Home layout
    readonly property var accentNames: ["Steam blue", "From the background", "Your colour"]
    readonly property var palette: ["#1a9fff", "#3fd16b", "#ffb020", "#ff5a52", "#c86bff", "#ff6fb5", "#2ee6d6", "#f2f2f2"]
    readonly property var paletteNames: ["Blue", "Green", "Amber", "Red", "Purple", "Pink", "Teal", "White"]
    function fileUrl(path) {
        if (path.indexOf("file:") === 0) return path
        return path.charAt(0) === "/" ? "file://" + path : "file:///" + path
    }
    function shortName(file) {
        var s = decodeURIComponent(String(file))
        return s.substring(s.lastIndexOf("/") + 1)
    }
    function paletteStep(delta) {
        if (!th) return
        var i = palette.indexOf(String(th.accentManual).toLowerCase())
        i = i < 0 ? 0 : (i + delta + palette.length) % palette.length
        th.accentManual = palette[i]
    }
    function colourName() {
        if (!th) return ""
        var i = palette.indexOf(String(th.accentManual).toLowerCase())
        return i < 0 ? String(th.accentManual) : paletteNames[i]
    }

    rows: [
        { type: "section", label: "Background" },
        { type: "button", label: "Background", desc: "A picture, GIF or video behind the whole interface",
          value: function () { return th && th.backgroundFile !== "" ? customizationPage.shortName(th.backgroundFile) : "Steam's default" },
          activate: function () { bgPicker.open() } },
        { type: "button", label: "Use Steam's default background", value: "",
          enabled: function () { return !!th && th.backgroundFile !== "" },
          activate: function () { if (th) th.backgroundFile = "" } },
        { type: "choice", label: "Dim the background", desc: "Darker keeps text easy to read",
          enabled: function () { return !!th && th.backgroundFile !== "" },
          value: function () { return th ? Math.round(th.backgroundDim * 100) + "%" : "50%" },
          next: function () { if (th) th.backgroundDim = Math.min(0.9, Math.round(th.backgroundDim * 10 + 1) / 10) },
          prev: function () { if (th) th.backgroundDim = Math.max(0, Math.round(th.backgroundDim * 10 - 1) / 10) } },
        { type: "choice", label: "Interface colour", desc: "Buttons, highlights and progress bars",
          value: function () { return th ? customizationPage.accentNames[th.accentMode] : "Steam blue" },
          next: function () { customizationPage.cycle("accentMode", 0, 2) },
          prev: function () { if (th) th.accentMode = th.accentMode <= 0 ? 2 : th.accentMode - 1 } },
        { type: "choice", label: "Your colour", desc: "Left / right to pick one, A to type a hex code like #ff8800",
          enabled: function () { return !!th && th.accentMode === 2 },
          value: function () { return customizationPage.colourName() },
          next: function () { customizationPage.paletteStep(1) },
          prev: function () { customizationPage.paletteStep(-1) } },
        { type: "button", label: "Type a colour code", value: function () { return th ? String(th.accentManual) : "" },
          enabled: function () { return !!th && th.accentMode === 2 },
          activate: function () { hexEntry.open(th ? String(th.accentManual) : "") } },

        { type: "section", label: "Look" },
        { type: "choice", label: "Home layout", desc: "Steam's row, or a carousel of wide tiles with the selection in the middle",
          value: function () { return th && th.homeLayout === 1 ? "Carousel" : "Steam row" },
          next: function () { if (th) th.homeLayout = th.homeLayout === 1 ? 0 : 1 },
          prev: function () { if (th) th.homeLayout = th.homeLayout === 1 ? 0 : 1 } },
        { type: "toggle", label: "Show boot animation", desc: "Play the Steam Deck boot animation when DeckOS starts",
          value: function () { return customizationPage.showBootAnimation },
          toggle: function () { customizationPage.showBootAnimation = !customizationPage.showBootAnimation } },
        { type: "toggle", label: "Alternative Home screen", desc: "Fullscreen background, game list moved to the bottom",
          value: function () { return th ? th.alternativeHomeScreen : false },
          toggle: function () { if (th) th.alternativeHomeScreen = !th.alternativeHomeScreen } },
        { type: "choice", label: "Game size on Home", desc: "How big the games in Home's row are",
          value: function () { return th ? customizationPage.sizeNames[Math.max(1, Math.min(5, th.gameListSize)) - 1] : "Small" },
          next: function () { customizationPage.step("gameListSize", 1, 1, 5) },
          prev: function () { customizationPage.step("gameListSize", -1, 1, 5) } },
        { type: "toggle", label: "Rounded covers", desc: "Rounded corners on game covers",
          value: function () { return th ? th.roundedCovers : false },
          toggle: function () { if (th) th.roundedCovers = !th.roundedCovers } },

        // was Settings > Accessibility
        { type: "section", label: "Accessibility" },
        { type: "choice", label: "Interface scale", desc: "Bigger or smaller text and controls everywhere",
          value: function () { return th ? Math.round((0.8 + 0.4 * th.interfaceScale) * 100) + "%" : "100%" },
          next: function () { customizationPage.scaleStep(0.05) }, prev: function () { customizationPage.scaleStep(-0.05) } },
        { type: "choice", label: "Library rows", desc: "Games per row in the Library",
          value: function () { return th ? th.libraryRows + " per row" : "3 per row" },
          next: function () { customizationPage.step("libraryRows", 1, 3, 8) }, prev: function () { customizationPage.step("libraryRows", -1, 3, 8) } },
        { type: "choice", label: "Search rows", desc: "Games per row in Search",
          value: function () { return th ? th.searchRows + " per row" : "3 per row" },
          next: function () { customizationPage.step("searchRows", 1, 3, 8) }, prev: function () { customizationPage.step("searchRows", -1, 3, 8) } },
        { type: "toggle", label: "Asynchronous loading", desc: "Pages load faster; pictures may pop in a moment later",
          value: function () { return th ? th.asyncLoading : false },
          toggle: function () { if (th) th.asyncLoading = !th.asyncLoading } },
        { type: "toggle", label: "Animated covers", desc: "Play animated artwork (can slow the interface down)",
          value: function () { return th ? th.animatedCovers : false },
          toggle: function () { if (th) th.animatedCovers = !th.animatedCovers } },
        { type: "toggle", label: "Animate only the selected game",
          enabled: function () { return !!th && th.animatedCovers },
          value: function () { return th ? th.animationInFocus : false },
          toggle: function () { if (th) th.animationInFocus = !th.animationInFocus } },
        { type: "toggle", label: "Game launch animation", desc: "The animation when a game starts",
          value: function () { return th ? th.gameLaunchingAnimation : true },
          toggle: function () { if (th) th.gameLaunchingAnimation = !th.gameLaunchingAnimation } }
    ]

    FolderPicker {
        id: bgPicker
        title: "Background"
        hint: "Open folders with A, go back with B. Pick a picture (PNG, JPG, WebP), a GIF or a video (MP4, WebM, MKV)."
        filesMode: true
        fileExtensions: [".png", ".jpg", ".jpeg", ".webp", ".gif", ".mp4", ".webm", ".mkv", ".mov", ".m4v"]
        onPicked: { if (th) th.backgroundFile = customizationPage.fileUrl(path); goToZone(1) }
        onClosed: goToZone(1)
    }
    TextEntry {
        id: hexEntry
        title: "Colour code"
        hint: "Like #ff8800"
        maxLength: 9
        onAccepted: {
            var t = text.trim()
            if (t.charAt(0) !== "#") t = "#" + t
            if (th && /^#[0-9a-fA-F]{6}$/.test(t)) th.accentManual = t.toLowerCase()
            goToZone(1)
        }
    }
}
