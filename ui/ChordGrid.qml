// The score as a chord grid: four measures a row, with the chord symbols
// placed by beat (two split the box), repeats and rehearsal marks. Tapping a
// box edits its chords, in the score itself.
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

    readonly property int columns: 4
    readonly property real boxWidth: (width - 48) / columns
    readonly property real boxHeight: Math.round(boxWidth * 0.62)
    readonly property real rowHeight: boxHeight + 44 // room for rehearsal marks
    readonly property int rowsPerPage: Math.max(1, Math.floor((body.height - 16) / rowHeight))
    readonly property int pages: Math.max(1, Math.ceil(measures.length / (columns * rowsPerPage)))
    property int page: 1
    onPagesChanged: page = Math.min(page, pages)

    // Keeps taps from reaching the score behind
    MouseArea { anchors.fill: parent }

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
                y: 16 + 40 + Math.floor(index / grid.columns) * grid.rowHeight
                width: grid.boxWidth
                height: grid.boxHeight

                Rectangle { anchors.fill: parent; border.width: 2; color: "transparent" }
                // Barlines: repeats, double and final bars
                Rectangle { visible: cell.modelData.left === "rptstart"; width: 8; height: parent.height; color: "black" }
                Column {
                    visible: cell.modelData.left === "rptstart"
                    anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
                    spacing: 22
                    Rectangle { width: 10; height: 10; radius: 5; color: "black" }
                    Rectangle { width: 10; height: 10; radius: 5; color: "black" }
                }
                Rectangle {
                    visible: ["rptend", "end"].indexOf(cell.modelData.right) >= 0
                    anchors.right: parent.right; width: 8; height: parent.height; color: "black"
                }
                Column {
                    visible: cell.modelData.right === "rptend"
                    anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                    spacing: 22
                    Rectangle { width: 10; height: 10; radius: 5; color: "black" }
                    Rectangle { width: 10; height: 10; radius: 5; color: "black" }
                }
                Rectangle {
                    visible: cell.modelData.right === "dbl"
                    anchors { right: parent.right; rightMargin: 7 }
                    width: 2; height: parent.height; color: "black"
                }
                Text {
                    anchors { left: parent.left; leftMargin: 8; top: parent.top; topMargin: 4 }
                    text: cell.modelData.n
                    font.pixelSize: 16
                    color: "#555"
                }
                Rectangle {
                    visible: !!cell.modelData.rehearsal
                    anchors { left: parent.left; bottom: parent.top; bottomMargin: 4 }
                    width: 36; height: 34; border.width: 2
                    Text { anchors.centerIn: parent; text: cell.modelData.rehearsal || ""; font.pixelSize: 24; font.bold: true }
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
                        font.pixelSize: count <= 2 ? 34 : count === 3 ? 26 : 22
                        font.bold: true
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 16
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
                MouseArea { anchors.fill: parent; onClicked: grid.edit(cell.modelData) }
            }
        }
    }

    Text {
        id: hint
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 24 }
        text: "Tap a measure to set its chords. The chords are the score's: the pages show them too."
        wrapMode: Text.Wrap
        font.pixelSize: 22
        color: "#555"
    }
}
