// The score as a chord grid: four measures a row, with the chord symbols
// placed by beat (two split the box), repeats and rehearsal marks. Chords are
// written in the boxes with the pen, read when the pen stops ("C|G" for two,
// "C/G" or C over G for a bass, a diagonal across for one in each half), and
// the eraser empties a box; tapping a box edits its chords in the chord
// panel. They're the score's own.
import QtQuick

Rectangle {
    id: grid
    color: "white"

    // [{id, n, beats, chords: [{beat, text}], left, right, rehearsal}]
    property var measures: []
    property string title: ""
    property bool canUndo: false
    property bool canRedo: false
    signal back()
    signal edit(var measure)
    signal command(string action, var args)
    signal exportPdf()

    // Its size, in percent: smaller boxes and text fit more rows on a page
    property int size: 100
    signal resize(int size)
    readonly property real s: size / 100
    readonly property int columns: 4
    readonly property real boxWidth: (width - 48) / columns
    readonly property real boxHeight: Math.round(boxWidth * 0.62 * s)
    readonly property real markRoom: Math.round(40 * s) // above a row, for rehearsal marks
    readonly property real rowHeight: boxHeight + markRoom + 4
    readonly property int rowsPerPage: Math.max(1, Math.floor((body.height - 16) / rowHeight))
    readonly property int pages: Math.max(1, Math.ceil(measures.length / (columns * rowsPerPage)))
    property int page: 1
    onPagesChanged: page = Math.min(page, pages)
    onPageChanged: flush()
    // The ink of a box being read stays until the box shows what was read
    onMeasuresChanged: if (!pending.id) writing.strokes = []

    // The box being written in: its measure, place, and strokes in it
    property var pending: ({ id: "", strokes: [] })

    // The measure and place of the box under a point of the body, or null
    function boxAt(x, y) {
        const column = Math.floor((x - 24) / boxWidth)
        const row = Math.floor((y - 16) / rowHeight)
        if (column < 0 || column >= columns || row < 0 || row >= rowsPerPage) {
            return null
        }
        const index = (page - 1) * columns * rowsPerPage + row * columns + column
        if (index >= measures.length) {
            return null
        }
        return { measure: measures[index], x: 24 + column * boxWidth, y: 16 + markRoom + row * rowHeight }
    }

    // A pen stroke in the body's coordinates: a tap opens the box's chords,
    // writing goes to its box, the eraser empties a box
    function stroke(points, eraser) {
        let left = Infinity, top = Infinity, right = -Infinity, bottom = -Infinity
        for (let i = 0; i + 1 < points.length; i += 2) {
            left = Math.min(left, points[i]); right = Math.max(right, points[i])
            top = Math.min(top, points[i + 1]); bottom = Math.max(bottom, points[i + 1])
        }
        const box = boxAt((left + right) / 2, (top + bottom) / 2)
        if (!box) {
            return false
        }
        if (eraser) {
            if (pending.id === box.measure.id) {
                pending = { id: "", strokes: [] }
                readTimer.stop()
            }
            grid.command("gridClear", { measure: box.measure.id })
            return false
        }
        if (right - left < 8 && bottom - top < 8) {
            flush()
            grid.edit(box.measure)
            return false
        }
        if (pending.id && pending.id !== box.measure.id) {
            flush()
        }
        const local = []
        for (let i = 0; i + 1 < points.length; i += 2) {
            local.push(points[i] - box.x, points[i + 1] - box.y)
        }
        pending = { id: box.measure.id, strokes: pending.strokes.concat([local]) }
        readTimer.restart()
        return true
    }

    // Reads the box written in
    function flush() {
        readTimer.stop()
        if (pending.id) {
            grid.command("gridWrite", { measure: pending.id, width: boxWidth, height: boxHeight, strokes: pending.strokes })
            pending = { id: "", strokes: [] }
        }
    }

    // From the backend, in screen pixels, with native ink
    function penStroke(message) {
        const points = []
        for (let i = 0; i + 1 < message.points.length; i += 2) {
            const point = writing.mapFromGlobal(message.points[i], message.points[i + 1])
            points.push(point.x, point.y)
        }
        if (stroke(points, message.eraser)) {
            writing.strokes = writing.strokes.concat([points])
        }
    }

    Timer {
        id: readTimer
        interval: 1200
        onTriggered: grid.flush()
    }

    // Keeps taps from reaching the score behind; not on the top edge, where
    // a swipe down opens AppLoad's menu
    MouseArea { anchors { fill: parent; topMargin: 12 } }

    Item {
        id: header
        anchors { top: parent.top; left: parent.left; right: parent.right }
        height: 96
        Chip { anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter } width: 120; text: "Score"; onClicked: grid.back() }
        Text {
            anchors { left: parent.left; leftMargin: 144; right: controls.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
            text: grid.title
            elide: Text.ElideRight
            font.pixelSize: 30
            font.bold: true
        }
        Row {
            id: controls
            anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
            spacing: 8
            // Smaller or larger boxes
            PaletteButton { width: 56; height: 76; text: "−"; enabled: grid.size > 55; onClicked: grid.resize(Math.max(55, grid.size - 15)) }
            PaletteButton { width: 56; height: 76; text: "+"; enabled: grid.size < 100; onClicked: grid.resize(Math.min(100, grid.size + 15)) }
            PaletteButton { width: 56; height: 76; text: "‹"; enabled: grid.page > 1; onClicked: grid.page-- }
            Text {
                width: 70; height: 76
                horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                text: grid.page + "/" + grid.pages
                font.pixelSize: 28
            }
            PaletteButton { width: 56; height: 76; text: "›"; enabled: grid.page < grid.pages; onClicked: grid.page++ }
            PaletteButton { width: 70; height: 76; icon: "undo"; enabled: grid.canUndo; onClicked: grid.command("undo", {}) }
            PaletteButton { width: 70; height: 76; icon: "redo"; enabled: grid.canRedo; onClicked: grid.command("redo", {}) }
            Chip { width: 84; text: "PDF"; onClicked: grid.exportPdf() }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 3; color: "black" }
    }

    Item {
        id: body
        anchors { top: header.bottom; left: parent.left; right: parent.right; bottom: hint.top }

        Repeater {
            model: grid.measures.slice((grid.page - 1) * grid.columns * grid.rowsPerPage, grid.page * grid.columns * grid.rowsPerPage)
            delegate: Item {
                id: cell
                required property var modelData
                required property int index
                readonly property var chords: modelData.chords || []
                x: 24 + (index % grid.columns) * grid.boxWidth
                y: 16 + grid.markRoom + Math.floor(index / grid.columns) * grid.rowHeight
                width: grid.boxWidth
                height: grid.boxHeight

                Rectangle { anchors.fill: parent; border.width: 2; color: "transparent" }
                // Barlines: repeats, double and final bars
                Rectangle { visible: cell.modelData.left === "rptstart"; width: 8; height: parent.height; color: "black" }
                Column {
                    visible: cell.modelData.left === "rptstart"
                    anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
                    spacing: Math.round(22 * grid.s)
                    Rectangle { width: Math.round(10 * grid.s); height: width; radius: width / 2; color: "black" }
                    Rectangle { width: Math.round(10 * grid.s); height: width; radius: width / 2; color: "black" }
                }
                Rectangle {
                    visible: ["rptend", "end"].indexOf(cell.modelData.right) >= 0
                    anchors.right: parent.right; width: 8; height: parent.height; color: "black"
                }
                Column {
                    visible: cell.modelData.right === "rptend"
                    anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                    spacing: Math.round(22 * grid.s)
                    Rectangle { width: Math.round(10 * grid.s); height: width; radius: width / 2; color: "black" }
                    Rectangle { width: Math.round(10 * grid.s); height: width; radius: width / 2; color: "black" }
                }
                Rectangle {
                    visible: cell.modelData.right === "dbl"
                    anchors { right: parent.right; rightMargin: 7 }
                    width: 2; height: parent.height; color: "black"
                }
                Text {
                    anchors { left: parent.left; leftMargin: 8; top: parent.top; topMargin: 4 }
                    text: cell.modelData.n
                    font.pixelSize: Math.max(11, Math.round(16 * grid.s))
                    color: "#555"
                }
                Rectangle {
                    visible: !!cell.modelData.rehearsal
                    anchors { left: parent.left; bottom: parent.top; bottomMargin: 4 }
                    width: Math.round(36 * grid.s); height: Math.round(34 * grid.s); border.width: 2
                    Text { anchors.centerIn: parent; text: cell.modelData.rehearsal || ""; font.pixelSize: Math.round(24 * grid.s); font.bold: true }
                }

                // The chords: one in the middle, two split by a diagonal,
                // more side by side, in order
                Canvas {
                    anchors.fill: parent
                    visible: cell.chords.length === 2
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        ctx.lineWidth = 1.5
                        ctx.beginPath()
                        ctx.moveTo(0, height)
                        ctx.lineTo(width, 0)
                        ctx.stroke()
                    }
                }
                Text {
                    anchors.centerIn: parent
                    visible: !!cell.modelData.repeat && cell.chords.length === 0
                    text: "%"
                    font.pixelSize: Math.round(40 * grid.s)
                    font.bold: true
                }
                Repeater {
                    model: cell.chords
                    delegate: Text {
                        required property var modelData
                        required property int index
                        readonly property int count: cell.chords.length
                        readonly property real slice: (cell.width - 16) / Math.max(1, count)
                        x: count === 1 ? 8 : count === 2 ? (index === 0 ? 8 : cell.width / 2 - 8) : 8 + index * slice
                        y: count === 2 ? (index === 0 ? 8 : cell.height / 2) : 0
                        width: count === 1 ? cell.width - 16 : count === 2 ? cell.width / 2 : slice
                        height: count === 2 ? cell.height / 2 - 8 : cell.height
                        text: modelData.text
                        font.pixelSize: Math.round((count <= 2 ? 34 : count === 3 ? 26 : 22) * grid.s)
                        font.bold: true
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 12
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
                MouseArea { anchors.fill: parent; onClicked: grid.edit(cell.modelData) }
            }
        }

        // The pen writes here, with xochitl's ink; strokes come from the
        // backend (or, on a PC, from the mouse)
        NativeInk {
            id: writing
            anchors.fill: parent
            visible: grid.visible
            lineWidth: 2.5
            nativeLineThickness: 1.5
            onStrokesEdited: {
                if (isNative || strokes.length === 0) {
                    return
                }
                const last = strokes[strokes.length - 1]
                if (!grid.stroke(last, false)) {
                    strokes = strokes.slice(0, -1)
                }
            }
        }
    }

    // Swiping a finger left or right turns the page, as on the score: on top
    // of the boxes, which take the finger, and passive, so taps still reach
    // them
    Item {
        anchors { fill: parent; topMargin: 12 }
        z: 10
        PointHandler {
            acceptedDevices: PointerDevice.TouchScreen
            property real dx: 0
            property real dy: 0
            onTranslationChanged: {
                dx = translation.x
                dy = translation.y
            }
            onActiveChanged: {
                if (!active && Math.abs(dx) > 120 && Math.abs(dx) > 2 * Math.abs(dy)) {
                    grid.page = Math.max(1, Math.min(grid.pages, grid.page + (dx < 0 ? 1 : -1)))
                }
                if (!active) {
                    dx = 0
                    dy = 0
                }
            }
        }
    }

    Text {
        id: hint
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 24 }
        text: "Write chords in the boxes: C|G for two, C/G for a bass, or a diagonal across with one in each half. The eraser empties a box; a tap opens it. They're the score's chords."
        wrapMode: Text.Wrap
        font.pixelSize: 22
        color: "#555"
    }
}
