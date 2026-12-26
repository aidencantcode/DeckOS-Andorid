// DECKOS: Settings > High Contrast, on DeckSettingsPage. The theme keeps and saves the values.
import QtQuick 2.15
import "parts"

DeckSettingsPage {
    title: "High Contrast"
    readonly property var th: (typeof theme !== "undefined" && theme) ? theme : null

    function row(name, label, desc) {
        return { type: "toggle", label: label, desc: desc,
                 value: function () { return th ? th[name] : false }, toggle: function () { if (th) th[name] = !th[name] } }
    }
    rows: [
        { type: "section", label: "Interface" },
        row("highContrastHome", "Home", "No background picture or gradients on Home"),
        row("highContrastGameMenu", "Game page", "No background picture on the game page"),
        row("highContrastLogo", "Game logos", "The game's name as text instead of its logo"),
        row("highContrastBottomBar", "Bottom bar", "A solid black bar behind the button hints")
    ]
}
