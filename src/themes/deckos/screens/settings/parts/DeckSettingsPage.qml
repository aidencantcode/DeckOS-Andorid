// DECKOS: one page of Settings, drawn like Steam Big Picture's (Settings › Display): a bold title, section
// headings, flat cards with a thin line between their rows, blue only on switches and sliders.
// settings.qml drives it through activeItemIndex / maxItemIndex / sliderActive / handleAccept() /
// handleLeft() / handleRight() / handleCancel().
//
// rows: array of plain objects
//   { type: "section", label }                          - heading, skipped by navigation; starts a new card
//   { type: "toggle",  label, desc, value(), toggle() }  - on/off switch
//   { type: "choice",  label, desc, value(), next(), prev() }  - Left/Right (or A) cycles the value
//   { type: "slider",  label, desc, value() (0..1), text(), next(), prev(), set(0..1) } - Left/Right, or a finger
//   { type: "button",  label, desc, value(), activate(), accent, danger (red) } - A runs it; value() = text on the right
//   { type: "info",    label, desc, value() }            - read-only text
// value may also be a plain value instead of a function
// optional on every row: enabled() -> bool (greyed out and ignored when false)
// optional on buttons/info: icon (image source, or a letter tile from letter), tags: [{ text, color }]
// (chips after the label), secondary() + secondaryLabel - what X does on that row (shown in the footer),
// progress() 0..1 (a thin bar under the row; below 0: none)
// value()/enabled()/desc/icon/tags may be functions reading QML properties; the page updates when those change.
// header: an Item shown between the title and the rows (scrolls with them)
import QtQuick 2.15

Item {
    id: page
    anchors.fill: parent

    property string title: ""
    property var rows: []
    property Component header: null

    property int activeItemIndex: 0
    property int maxItemIndex: Math.max(0, rows.length - 1)
    readonly property var activeRow: (activeItemIndex >= 0 && activeItemIndex < rows.length) ? rows[activeItemIndex] : null
    readonly property color accent: (typeof theme !== "undefined" && theme) ? theme.accent : "#1a9fff"
    // settings.qml hands Left/Right to the page only while this is true (otherwise they switch panes)
    readonly property bool sliderActive: activeZone === 1 && !!activeRow && (activeRow.type === "choice" || activeRow.type === "slider")

    function rowEnabled(r) { return !r.enabled || r.enabled() }

    function playAccept() { try { sAccept.stop(); sAccept.play() } catch (e) {} }
    function playNav() { try { sNav.stop(); sNav.play() } catch (e) {} }

    function handleAccept() {
        var r = activeRow
        if (!r || !rowEnabled(r)) return
        if (r.type === "toggle") { r.toggle(); playAccept() }
        else if (r.type === "choice") { r.next(); playNav() }
        else if (r.type === "slider" && r.reset) { r.reset(); playAccept() }
        else if (r.type === "button") { playAccept(); r.activate() }
    }
    // DECKOS: X on a row that has a second action (an emulator's Get / Update)
    readonly property string secondaryLabel: {
        var r = activeRow
        if (activeZone !== 1 || !r || !r.secondary || !rowEnabled(r)) return ""
        return typeof r.secondaryLabel === "function" ? r.secondaryLabel() : (r.secondaryLabel || "")
    }
    function handleSecondary() {
        var r = activeRow
        if (!r || !r.secondary || !rowEnabled(r) || secondaryLabel === "") return false
        playAccept()
        r.secondary()
        return true
    }
    function stepRow(name) {
        var r = activeRow
        if (r && (r.type === "choice" || r.type === "slider") && rowEnabled(r)) { r[name](); playNav() }
    }
    function handleLeft() { stepRow("prev") }
    function handleRight() { stepRow("next") }
    // sub-pages (e.g. one system on the Emulators page) set this: B returns true when it went back itself
    property var backHandler: null
    function handleBack() { return backHandler ? backHandler() === true : false }
    function handleCancel() {
        activeZone = 0 // back to the left menu, like StMini's pages
        try { sBack.stop(); sBack.play() } catch (e) {}
    }

    // headings are not selectable: keep moving in the direction of travel
    property int _lastIndex: 0
    // first selectable row from `from` in direction `dir`, else in the other direction; -1 if none
    function nearestSelectable(from, dir) {
        var i
        for (i = from; i >= 0 && i < rows.length; i += dir)
            if (rows[i] && rows[i].type !== "section") return i
        for (i = from; i >= 0 && i < rows.length; i -= dir)
            if (rows[i] && rows[i].type !== "section") return i
        return -1
    }
    // iterative (no re-entry): a recursive skip ping-ponged between two headings and overflowed the stack
    property bool _adjusting: false
    function fixIndex(dir) {
        if (_adjusting) return
        var n = nearestSelectable(Math.max(0, Math.min(rows.length - 1, activeItemIndex)), dir)
        if (n >= 0 && n !== activeItemIndex) {
            _adjusting = true
            activeItemIndex = n
            _adjusting = false
        }
    }
    onActiveItemIndexChanged: {
        if (_adjusting) return
        fixIndex(activeItemIndex >= _lastIndex ? 1 : -1)
        _lastIndex = activeItemIndex
        ensureVisible()
    }
    onRowsChanged: { fillRows(Math.max(firstRows, rowModel.count)); fixIndex(1) }
    Component.onCompleted: { fillRows(firstRows); fixIndex(1) }

    // A screenful of rows at once, the rest a few per frame: a long page opens as fast as a short one.
    // (a ListModel: with a plain number every change of the row count made all of them again)
    readonly property int firstRows: 12
    ListModel { id: rowModel }
    function fillRows(upTo) {
        if (rowModel.count > rows.length) rowModel.remove(rows.length, rowModel.count - rows.length)
        var want = Math.min(rows.length, upTo)
        while (rowModel.count < want) rowModel.append({ made: true })
        fillTimer.running = rowModel.count < rows.length
    }
    Timer { id: fillTimer; interval: 16; repeat: true; onTriggered: page.fillRows(rowModel.count + 3) }

    function ensureVisible() {
        if (activeItemIndex >= rowModel.count && activeItemIndex < rows.length) {
            fillRows(activeItemIndex + 1)
            column.forceLayout()
        }
        var item = repeater.itemAt(activeItemIndex)
        if (!item) return
        var first = nearestSelectable(0, 1) === activeItemIndex
        var top = first ? 0 : item.y + column.y - 70 // the heading above it stays in sight
        var bottom = item.y + column.y + item.height
        if (top < flick.contentY) flick.contentY = Math.max(0, top)
        else if (bottom > flick.contentY + flick.height - 20)
            flick.contentY = Math.min(Math.max(0, flick.contentHeight - flick.height), bottom - flick.height + 20)
    }

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.topMargin: 48 // settings.qml's pane reaches under the top bar and the button hints
        anchors.bottomMargin: 50
        contentWidth: width
        contentHeight: column.y + column.height + 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Behavior on contentY { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

        Text {
            id: pageTitle
            x: 54
            y: 22
            text: page.title
            color: "white"
            font.pixelSize: 36
            font.family: extrabold.name
        }

        Loader {
            id: headerLoader
            x: 54
            y: pageTitle.y + pageTitle.height + 22
            width: flick.width - 106
            active: page.header !== null
            sourceComponent: page.header
        }

        Column {
            id: column
            x: 54
            y: headerLoader.active ? headerLoader.y + headerLoader.height : pageTitle.y + pageTitle.height + 6
            width: flick.width - 106

            Repeater {
                id: repeater
                // (handing the array itself to the Repeater would copy each row into a QVariantMap and
                // drop its functions: value/toggle/...)
                model: rowModel

                delegate: Item {
                    id: rowItem
                    readonly property var row: page.rows[index] || ({})
                    readonly property bool isSection: row.type === "section"
                    readonly property bool active: activeZone === 1 && page.activeItemIndex === index && !isSection
                    readonly property bool on: row.enabled ? row.enabled() : true
                    readonly property string descText: typeof row.desc === "function" ? row.desc() : (row.desc || "")
                    // DECKOS: value() or a plain value
                    readonly property var val: typeof row.value === "function" ? row.value() : row.value
                    readonly property string valText: (row.type === "button" || row.type === "info") && val !== undefined && val !== null ? String(val) : ""
                    readonly property string iconSrc: typeof row.icon === "function" ? row.icon() : (row.icon || "")
                    readonly property string letter: row.letter || ""
                    readonly property bool hasIcon: !isSection && (iconSrc !== "" || letter !== "")
                    readonly property var tags: typeof row.tags === "function" ? (row.tags() || []) : (row.tags || [])
                    readonly property real bar: row.progress ? row.progress() : -1
                    readonly property bool last: index + 1 >= page.rows.length || page.rows[index + 1].type === "section"

                    width: column.width
                    height: isSection ? (row.label ? 76 : 30) : Math.max(hasIcon ? 92 : 70, texts.height + 36)

                    // heading
                    Text {
                        visible: rowItem.isSection
                        text: row.label || ""
                        color: "#dcdedf"
                        font.pixelSize: 25
                        font.family: extrabold.name
                        anchors.left: parent.left
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 12
                    }

                    Rectangle {
                        id: card
                        visible: !rowItem.isSection
                        anchors.fill: parent
                        color: rowItem.active ? "#3d4450" : "#23262e"
                        opacity: rowItem.on ? 1.0 : 0.6
                    }
                    Rectangle { // between the rows of one card
                        visible: !rowItem.isSection && !rowItem.last
                        height: 1; color: "#12ffffff"
                        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                        anchors.leftMargin: 18; anchors.rightMargin: 18
                    }
                    Rectangle { // download or scan progress
                        visible: rowItem.bar >= 0
                        height: 4; color: page.accent
                        width: parent.width * Math.max(0, Math.min(1, rowItem.bar))
                        anchors.left: parent.left; anchors.bottom: parent.bottom
                    }

                    // DECKOS: the app's icon, or a letter tile
                    Loader {
                        id: iconTile
                        active: rowItem.hasIcon
                        width: 60; height: 60
                        anchors.left: parent.left
                        anchors.leftMargin: 18
                        anchors.verticalCenter: parent.verticalCenter
                        sourceComponent: Rectangle {
                            radius: 10
                            color: iconImage.status === Image.Ready ? "transparent" : "#3D4450"
                            Text {
                                visible: iconImage.status !== Image.Ready
                                anchors.centerIn: parent
                                text: rowItem.letter !== "" ? rowItem.letter : String(rowItem.row.label || "?").charAt(0).toUpperCase()
                                color: "white"
                                font.pixelSize: 28
                                font.family: bold.name
                            }
                            Image {
                                id: iconImage
                                anchors.fill: parent
                                source: rowItem.iconSrc
                                sourceSize: Qt.size(96, 96)
                                asynchronous: true
                                fillMode: Image.PreserveAspectFit
                            }
                        }
                    }

                    Column {
                        id: texts
                        visible: !rowItem.isSection
                        opacity: rowItem.on ? 1.0 : 0.45
                        anchors.left: rowItem.hasIcon ? iconTile.right : parent.left
                        anchors.leftMargin: 18
                        anchors.right: rightSide.left
                        anchors.rightMargin: 30
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6

                        Item {
                            width: parent.width
                            height: labelText.height
                            Text {
                                id: labelText
                                width: Math.min(implicitWidth, parent.width - (tagRow.width > 0 ? tagRow.width + 16 : 0))
                                text: row.label || ""
                                color: row.danger ? "#ff5a52" : row.accent && rowItem.on ? page.accent : rowItem.active ? "white" : "#dcdedf"
                                font.pixelSize: 25
                                font.family: bold.name
                                elide: Text.ElideRight
                            }
                            // DECKOS: chips after the name (Recommended, RetroAchievements, Deprecated...)
                            Row {
                                id: tagRow
                                anchors.left: labelText.right
                                anchors.leftMargin: 14
                                anchors.verticalCenter: labelText.verticalCenter
                                spacing: 8
                                Repeater {
                                    model: rowItem.tags.length
                                    delegate: Rectangle {
                                        readonly property var tag: rowItem.tags[index] || ({})
                                        height: 28
                                        width: tagText.implicitWidth + 18
                                        radius: 3
                                        color: tag.color || "#3D4450"
                                        Text {
                                            id: tagText
                                            anchors.centerIn: parent
                                            text: tag.text || ""
                                            color: "white"
                                            font.pixelSize: 16
                                            font.family: bold.name
                                            font.capitalization: Font.AllUppercase
                                        }
                                    }
                                }
                            }
                        }
                        Text {
                            visible: rowItem.descText !== ""
                            width: parent.width
                            text: rowItem.descText
                            color: rowItem.active ? "#c7ccd3" : "#a0a5ab"
                            font.pixelSize: 19
                            font.family: bold.name
                            wrapMode: Text.WordWrap
                            maximumLineCount: 3
                            elide: Text.ElideRight
                        }
                    }

                    // what the row has on the right, and only that: made for its type
                    Loader {
                        id: rightSide
                        opacity: rowItem.on ? 1.0 : 0.45
                        anchors.right: parent.right
                        anchors.rightMargin: 22
                        anchors.verticalCenter: parent.verticalCenter
                        height: parent.height
                        width: rowItem.row.type === "toggle" ? 58
                             : rowItem.row.type === "choice" ? 340
                             : rowItem.row.type === "slider" ? Math.min(520, rowItem.width * 0.45)
                             : rowItem.valText !== "" && item ? Math.min(item.wanted + 40, rowItem.width * 0.45)
                             : 40
                        sourceComponent: rowItem.row.type === "toggle" ? switchPart
                                       : rowItem.row.type === "choice" ? choicePart
                                       : rowItem.row.type === "slider" ? sliderPart
                                       : rowItem.row.type === "button" || rowItem.valText !== "" ? valuePart : null
                    }

                    Component {
                        id: switchPart
                        Item {
                            Rectangle {
                                width: 58; height: 33; radius: 17
                                anchors.verticalCenter: parent.verticalCenter
                                color: rowItem.val === true ? page.accent : rowItem.active ? "#5d6472" : "#3d4450"
                                Behavior on color { ColorAnimation { duration: 120 } }
                                Rectangle {
                                    width: 33; height: 33; radius: 17
                                    color: "white"
                                    x: rowItem.val === true ? parent.width - width : 0
                                    Behavior on x { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                                }
                            }
                        }
                    }
                    Component {
                        id: choicePart // a box with arrows
                        Item {
                            Rectangle {
                                width: parent.width; height: 50
                                anchors.verticalCenter: parent.verticalCenter
                                radius: 3
                                color: rowItem.active ? "#67707b" : "#3d4450"
                                Text {
                                    text: "◀"
                                    visible: rowItem.active
                                    color: "white"; font.pixelSize: 16
                                    anchors.left: parent.left; anchors.leftMargin: 14
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                Text {
                                    text: rowItem.val !== undefined ? String(rowItem.val) : ""
                                    color: "white"
                                    font.pixelSize: 22
                                    font.family: bold.name
                                    width: parent.width - 76
                                    horizontalAlignment: Text.AlignHCenter
                                    elide: Text.ElideRight
                                    anchors.centerIn: parent
                                }
                                Text {
                                    text: "▶"
                                    visible: rowItem.active
                                    color: "white"; font.pixelSize: 16
                                    anchors.right: parent.right; anchors.rightMargin: 14
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                        }
                    }
                    Component {
                        id: sliderPart
                        Item {
                            id: slider
                            property alias track: track
                            property alias knob: knob
                            readonly property real part: Math.max(0, Math.min(1, Number(rowItem.val) || 0))
                            Text {
                                id: sliderText
                                width: 92
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                horizontalAlignment: Text.AlignRight
                                text: rowItem.row.text ? rowItem.row.text() : Math.round(slider.part * 100) + "%"
                                color: "white"
                                font.pixelSize: 22
                                font.family: bold.name
                            }
                            Rectangle {
                                id: track
                                height: 8; radius: 4
                                anchors.left: parent.left
                                anchors.right: sliderText.left
                                anchors.rightMargin: 14
                                anchors.verticalCenter: parent.verticalCenter
                                color: rowItem.active ? "#5d6472" : "#3d4450"
                                Rectangle {
                                    height: parent.height; radius: 4
                                    width: knob.x + knob.width / 2
                                    color: page.accent
                                }
                                Rectangle {
                                    id: knob
                                    width: rowItem.active ? 30 : 24; height: width; radius: width / 2
                                    color: "white"
                                    x: slider.part * (track.width - width)
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                        }
                    }
                    Component {
                        id: valuePart // the value's text (button / info) and a button's chevron
                        Item {
                            readonly property real wanted: valueText.implicitWidth
                            Text {
                                id: valueText
                                text: rowItem.valText
                                color: "#c7ccd3"
                                font.pixelSize: 21
                                font.family: bold.name
                                elide: Text.ElideLeft
                                width: Math.min(implicitWidth, parent.width - (chevron.visible ? 34 : 0))
                                anchors.right: chevron.visible ? chevron.left : parent.right
                                anchors.rightMargin: chevron.visible ? 14 : 0
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Text {
                                id: chevron
                                visible: rowItem.row.type === "button"
                                text: "›"
                                color: rowItem.active ? "white" : "#8b929a"
                                font.pixelSize: 36
                                font.family: bold.name
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.verticalCenterOffset: -3
                            }
                        }
                    }

                    MouseArea {
                        id: touch
                        anchors.fill: parent
                        enabled: !rowItem.isSection
                        preventStealing: sliding
                        property bool sliding: false
                        function slide(x) {
                            var s = rightSide.item
                            var p = mapToItem(s.track, x, 0)
                            row.set(Math.max(0, Math.min(1, (p.x - s.knob.width / 2) / (s.track.width - s.knob.width))))
                        }
                        onPressed: {
                            sliding = row.type === "slider" && !!row.set && rowItem.on && mapToItem(rightSide.item.track, mouse.x, 0).x > -20
                            if (sliding) { activeZone = 1; page.activeItemIndex = index; slide(mouse.x) }
                        }
                        onPositionChanged: if (sliding) slide(mouse.x)
                        onReleased: sliding = false
                        onCanceled: sliding = false
                        onClicked: {
                            if (row.type === "slider") { activeZone = 1; page.activeItemIndex = index; return }
                            var here = activeZone === 1 && page.activeItemIndex === index
                            activeZone = 1
                            page.activeItemIndex = index
                            if (here || row.type === "toggle") page.handleAccept()
                        }
                    }
                }
            }
        }
    }
}
