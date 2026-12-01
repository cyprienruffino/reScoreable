// Builds a chord symbol for the selected note or rest: root, accidental,
// quality and an optional bass note; or hands over to typing any symbol.
import QtQuick

Rectangle {
    id: panel
    color: "white"
    border.width: 3
    visible: false

    signal apply(string symbol)
    // Typing a symbol the buttons can't build, starting from this one
    signal type(string symbol)

    // Opens on the chord symbol shown there, if any
    function open(current) {
        const parts = /^([A-G])([b#]?)(.*?)(?:\/([A-G])([b#]?))?$/.exec(current || "")
        if (current && (!parts || qualities.indexOf(parts[3]) < 0)) {
            // Not one the buttons build: type it
            type(current)
            return
        }
        root = parts ? parts[1] : "C"
        accidental = parts ? parts[2] : ""
        quality = parts ? parts[3] : ""
        bass = parts && parts[4] ? parts[4] : ""
        bassAccidental = parts && parts[5] ? parts[5] : ""
        visible = true
    }

    property string root: "C"
    property string accidental: ""
    property string quality: ""
    property string bass: ""
    property string bassAccidental: ""

    readonly property string symbol: root + accidental + quality + (bass ? "/" + bass + bassAccidental : "")
    readonly property var qualities: ["", "m", "7", "maj7", "m7", "m7b5", "dim", "dim7", "aug", "sus2", "sus4", "6", "m6", "9", "add9", "7b9", "13"]

    MouseArea { anchors.fill: parent }

    Column {
        anchors { fill: parent; margins: 24 }
        spacing: 12

        Row {
            width: parent.width
            Text { text: panel.symbol; font.pixelSize: 34; font.bold: true; width: parent.width - closeRow.width }
            Row {
                id: closeRow
                spacing: 10
                Chip { text: "Type…"; onClicked: { panel.visible = false; panel.type(panel.symbol) } }
                Chip { text: "Remove"; onClicked: { panel.apply(""); panel.visible = false } }
                Chip { text: "Apply"; onClicked: { panel.apply(panel.symbol); panel.visible = false } }
            }
        }
        Text { text: "Root"; font.pixelSize: 24 }
        Row {
            spacing: 8
            Repeater {
                model: ["C", "D", "E", "F", "G", "A", "B"]
                delegate: Chip { width: 84; text: modelData; checked: panel.root === modelData; onClicked: panel.root = modelData }
            }
            Chip { width: 70; text: "♭"; checked: panel.accidental === "b"; onClicked: panel.accidental = panel.accidental === "b" ? "" : "b" }
            Chip { width: 70; text: "♯"; checked: panel.accidental === "#"; onClicked: panel.accidental = panel.accidental === "#" ? "" : "#" }
        }
        Text { text: "Quality"; font.pixelSize: 24 }
        Flow {
            width: parent.width
            spacing: 8
            Repeater {
                model: panel.qualities
                delegate: Chip { width: 120; text: modelData || "major"; checked: panel.quality === modelData; onClicked: panel.quality = modelData }
            }
        }
        Text { text: "Bass"; font.pixelSize: 24 }
        Row {
            spacing: 8
            Chip { width: 84; text: "–"; checked: panel.bass === ""; onClicked: panel.bass = "" }
            Repeater {
                model: ["C", "D", "E", "F", "G", "A", "B"]
                delegate: Chip { width: 72; text: modelData; checked: panel.bass === modelData; onClicked: panel.bass = modelData }
            }
            Chip { width: 64; text: "♭"; checked: panel.bassAccidental === "b"; onClicked: panel.bassAccidental = panel.bassAccidental === "b" ? "" : "b" }
            Chip { width: 64; text: "♯"; checked: panel.bassAccidental === "#"; onClicked: panel.bassAccidental = panel.bassAccidental === "#" ? "" : "#" }
        }
    }
}
