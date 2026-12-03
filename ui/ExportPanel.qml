// Exports the score: as a PDF into My files (the staves shown, or the chord
// grid), or as a file in a folder of the tablet (MuseScore, MusicXML, MEI,
// MIDI), the whole score.
import QtQuick

Rectangle {
    id: panel
    color: "white"
    border.width: 3
    visible: false

    property string folder: ""
    signal pdf()
    signal gridPdf()
    signal file(string format)
    signal changeFolder()

    // Keeps taps from reaching the page behind
    MouseArea { anchors.fill: parent }

    Column {
        anchors { fill: parent; margins: 24 }
        spacing: 14

        Row {
            width: parent.width
            Text { text: "Export"; font.pixelSize: 34; font.bold: true; width: parent.width - closeButton.width }
            Chip { id: closeButton; text: "Close"; onClicked: panel.visible = false }
        }

        Text { text: "PDF, into My files"; font.pixelSize: 26 }
        Flow {
            width: parent.width
            spacing: 8
            Chip { text: "Score"; onClicked: { panel.visible = false; panel.pdf() } }
            Chip { text: "Chord grid"; onClicked: { panel.visible = false; panel.gridPdf() } }
        }
        Text {
            width: parent.width
            text: "With the staves shown (⋯ → Shown)."
            wrapMode: Text.Wrap
            font.pixelSize: 22
            color: "#555"
        }

        Text { text: "File, into a folder"; font.pixelSize: 26 }
        Flow {
            width: parent.width
            spacing: 8
            Chip { text: "MuseScore"; onClicked: { panel.visible = false; panel.file("mscz") } }
            Chip { text: "MusicXML"; onClicked: { panel.visible = false; panel.file("musicxml") } }
            Chip { text: "MEI"; onClicked: { panel.visible = false; panel.file("mei") } }
            Chip { text: "MIDI"; onClicked: { panel.visible = false; panel.file("mid") } }
            Chip { text: "iReal Pro"; onClicked: { panel.visible = false; panel.file("html") } }
        }
        Row {
            width: parent.width
            spacing: 12
            Text {
                width: parent.width - changeButton.width - 12
                height: 72
                verticalAlignment: Text.AlignVCenter
                text: "To " + panel.folder
                elide: Text.ElideLeft
                font.pixelSize: 24
            }
            Chip { id: changeButton; text: "Change…"; onClicked: panel.changeFolder() }
        }
        Text {
            width: parent.width
            text: "The whole score, all its staves; iReal Pro gets its chord grid. Share over Wi-Fi (in the score list) also downloads MuseScore, MusicXML, MEI and iReal Pro files."
            wrapMode: Text.Wrap
            font.pixelSize: 22
            color: "#555"
        }
    }
}
