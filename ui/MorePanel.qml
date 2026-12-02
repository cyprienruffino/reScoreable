// Markings, measures, clef and key, for the selected note or rest. Stays open
// for several changes.
import QtQuick

Rectangle {
    id: panel
    color: "white"
    border.width: 3
    visible: false

    property var selection: ({})
    property int fifths: 0
    property bool canPaste: false
    property int copied: 0
    property int scale: 100
    property var staves: [] // [{n, name, shown}]
    property bool chordSymbolsShown: true
    property bool multiRests: false
    signal command(string action, var args)
    signal chordSymbol()
    signal lyrics()
    signal read()
    signal text(string kind, string label, string current)

    readonly property bool hasEvent: ["note", "chord", "rest", "mRest", "mRpt"].indexOf(selection.kind) >= 0
    readonly property bool hasNote: selection.kind === "note" || selection.kind === "chord"
    function hasArtic(artic) {
        return (selection.artic || "").indexOf(" " + artic + " ") >= 0
    }

    // Keeps taps from reaching the page behind
    MouseArea { anchors.fill: parent }

    // As tall as its content
    readonly property real contentHeight: content.implicitHeight + 40

    // Scrolls when taller than the screen
    Flickable {
        id: scroller
        anchors.fill: parent
        clip: true
        contentHeight: panel.contentHeight
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: content
            x: 20
            y: 20
            width: scroller.width - 40
            spacing: 10

            Row {
                width: parent.width
                Text { text: "Markings"; font.pixelSize: 26; width: parent.width - closeButton.width }
                Chip { id: closeButton; text: "Close"; onClicked: panel.visible = false }
            }
            Flow {
                width: parent.width
                spacing: 8
                Chip { text: "· staccato"; enabled: panel.hasNote; checked: panel.hasArtic("stacc"); onClicked: panel.command("artic", { artic: "stacc" }) }
                Chip { text: "> accent"; enabled: panel.hasNote; checked: panel.hasArtic("acc"); onClicked: panel.command("artic", { artic: "acc" }) }
                Chip { text: "– tenuto"; enabled: panel.hasNote; checked: panel.hasArtic("ten"); onClicked: panel.command("artic", { artic: "ten" }) }
                Chip { text: "^ marcato"; enabled: panel.hasNote; checked: panel.hasArtic("marc"); onClicked: panel.command("artic", { artic: "marc" }) }
                Chip { text: "fermata"; enabled: panel.hasEvent; checked: !!panel.selection.fermata; onClicked: panel.command("fermata", {}) }
                Chip { text: "slur ⌒"; enabled: panel.hasNote; checked: !!panel.selection.slur; onClicked: panel.command("slur", {}) }
                Chip { text: "triplet 3"; enabled: panel.hasEvent; checked: !!panel.selection.triplet; onClicked: panel.command("triplet", {}) }
                Chip { text: "chord symbol"; enabled: panel.hasEvent; onClicked: panel.chordSymbol() }
                Chip { text: "lyrics"; enabled: panel.hasNote; onClicked: panel.lyrics() }
                Chip { text: "tempo"; enabled: panel.hasEvent; checked: !!panel.selection.tempo; onClicked: panel.text("tempo", "Tempo, like Allegro or Andante", panel.selection.tempo || "") }
                Chip { text: "text"; enabled: panel.hasEvent; checked: !!panel.selection.text; onClicked: panel.text("dir", "Text above the staff, like rit. or swing", panel.selection.text || "") }
            }
            Flow {
                width: parent.width
                spacing: 8
                Repeater {
                    model: ["pp", "p", "mp", "mf", "f", "ff", "sfz"]
                    delegate: Chip {
                        width: 96
                        text: modelData
                        enabled: panel.hasEvent
                        checked: panel.selection.dynamic === modelData
                        onClicked: panel.command("dynamic", { dynamic: modelData })
                    }
                }
            }

            Text { text: "Measures"; font.pixelSize: 26 }
            Flow {
                width: parent.width
                spacing: 8
                Chip { text: "Insert before"; enabled: panel.hasEvent; onClicked: panel.command("insertMeasure", {}) }
                Chip { text: "Add at the end"; onClicked: panel.command("addMeasure", {}) }
                Chip { text: "Delete"; enabled: panel.hasEvent; onClicked: panel.command("deleteMeasure", {}) }
                Chip { text: "Copy"; enabled: panel.hasEvent; onClicked: panel.command("copyMeasure", {}) }
                // From the measure copied through this one
                Chip { text: "Copy to here"; enabled: panel.hasEvent && panel.canPaste; onClicked: panel.command("copyMeasure", { extending: true }) }
                Chip {
                    text: panel.copied > 1 ? "Paste " + panel.copied : "Paste"
                    enabled: panel.hasEvent && panel.canPaste
                    onClicked: panel.command("pasteMeasure", {})
                }
                Chip { text: "//// slashes"; enabled: panel.hasEvent; checked: !!panel.selection.slash; onClicked: panel.command("slashes", {}) }
                Chip { text: "% same again"; enabled: panel.hasEvent; checked: panel.selection.kind === "mRpt"; onClicked: panel.command("measureRepeat", {}) }
            }
            Flow {
                width: parent.width
                spacing: 8
                Chip { text: "|: repeat"; enabled: panel.hasEvent; checked: panel.selection.barLeft === "rptstart"; onClicked: panel.command("barline", { barline: "rptstart" }) }
                Chip { text: "repeat :|"; enabled: panel.hasEvent; checked: panel.selection.barRight === "rptend"; onClicked: panel.command("barline", { barline: "rptend" }) }
                Chip { text: "double ||"; enabled: panel.hasEvent; checked: panel.selection.barRight === "dbl"; onClicked: panel.command("barline", { barline: "dbl" }) }
                Chip { text: "final"; enabled: panel.hasEvent; checked: panel.selection.barRight === "end"; onClicked: panel.command("barline", { barline: "end" }) }
            }
            // Stage directions: at the measure's start, or its end
            Text { text: "Stage directions"; font.pixelSize: 26 }
            Flow {
                width: parent.width
                spacing: 8
                Repeater {
                    model: [["segno", "Segno"], ["coda", "Coda"], ["toCoda", "To Coda"], ["fine", "Fine"],
                        ["dc", "D.C."], ["dcFine", "D.C. al Fine"], ["dcCoda", "D.C. al Coda"], ["ds", "D.S."], ["dsFine", "D.S. al Fine"],
                        ["dsCoda", "D.S. al Coda"]]
                    delegate: Chip {
                        text: modelData[1]
                        minimumWidth: 100
                        enabled: panel.hasEvent
                        checked: (panel.selection.marks || "").indexOf(" " + modelData[0] + " ") >= 0
                        onClicked: panel.command("stageMark", { mark: modelData[0] })
                    }
                }
            }

            Row {
                spacing: 8
                Text { text: "Notation size " + panel.scale + "%"; font.pixelSize: 26; height: 72; verticalAlignment: Text.AlignVCenter; width: 260 }
                Chip { text: "Smaller"; enabled: panel.scale > 60; onClicked: panel.command("zoom", { scale: panel.scale - 15 }) }
                Chip { text: "Larger"; enabled: panel.scale < 160; onClicked: panel.command("zoom", { scale: panel.scale + 15 }) }
            }
            // Staves and chord symbols can be hidden, on pages and in PDFs: to
            // see and play one part
            Text { text: "Shown, here and in PDFs"; font.pixelSize: 26 }
            Flow {
                width: parent.width
                spacing: 8
                Repeater {
                    model: panel.staves
                    delegate: Chip {
                        text: modelData.name
                        minimumWidth: 110
                        checked: modelData.shown
                        onClicked: {
                            // The last staff shown stays
                            if (!modelData.shown || panel.staves.filter(staff => staff.shown).length > 1) {
                                panel.command("showStaff", { n: modelData.n, shown: !modelData.shown })
                            }
                        }
                    }
                }
                Chip {
                    text: "Chord symbols"
                    checked: panel.chordSymbolsShown
                    onClicked: panel.command("showChords", { shown: !panel.chordSymbolsShown })
                }
                // Rests of several measures counted, as in printed parts
                Chip {
                    text: "Rests joined"
                    checked: panel.multiRests
                    onClicked: panel.command("multiRests", { on: !panel.multiRests })
                }
            }
            Text { text: "Clef of this staff"; font.pixelSize: 26 }
            Flow {
                width: parent.width
                spacing: 8
                Repeater {
                    model: [["treble", "Treble"], ["bass", "Bass"], ["treble8vb", "Treble 8vb"], ["bass8vb", "Bass 8vb"], ["alto", "Alto"], ["tenor", "Tenor"]]
                    delegate: Chip {
                        text: modelData[1]
                        minimumWidth: 110 // all on one row
                        enabled: panel.hasEvent
                        checked: panel.selection.clef === modelData[0]
                        onClicked: panel.command("clef", { clef: modelData[0] })
                    }
                }
            }
            // Shown written for a transposing instrument; the score stays at
            // concert pitch
            Text { text: "Written for"; font.pixelSize: 26 }
            Flow {
                width: parent.width
                spacing: 8
                Repeater {
                    model: [["", "Concert pitch"], ["Bb", "B♭"], ["Eb", "E♭"], ["F", "F"], ["A", "A"]]
                    delegate: Chip {
                        text: modelData[1]
                        minimumWidth: 96
                        enabled: panel.hasEvent
                        checked: panel.hasEvent && (panel.selection.transposed || "") === modelData[0]
                        onClicked: panel.command("transposeStaff", { instrument: modelData[0] })
                    }
                }
            }
            Text { text: "Tablature under this staff"; font.pixelSize: 26 }
            Flow {
                width: parent.width
                spacing: 8
                Repeater {
                    model: [["bass4", "Bass, 4 strings"], ["guitar6", "Guitar, 6 strings"]]
                    delegate: Chip {
                        text: modelData[1]
                        enabled: panel.hasEvent
                        checked: panel.selection.tablature === modelData[0]
                        onClicked: panel.command("addTablature", { tuning: modelData[0] })
                    }
                }
                Chip {
                    text: "None"
                    enabled: panel.hasEvent
                    checked: panel.hasEvent && !panel.selection.tablature
                    onClicked: panel.command("removeTablature", {})
                }
            }

            Text { text: "Key: " + (panel.fifths === 0 ? "no sharps or flats" : Math.abs(panel.fifths) + (panel.fifths > 0 ? " ♯" : " ♭")); font.pixelSize: 26 }
            Row {
                spacing: 8
                Chip { text: "♭"; width: 96; onClicked: panel.command("key", { fifths: Math.max(-7, panel.fifths - 1) }) }
                Chip { text: "None"; onClicked: panel.command("key", { fifths: 0 }) }
                Chip { text: "♯"; width: 96; onClicked: panel.command("key", { fifths: Math.min(7, panel.fifths + 1) }) }
                Item { width: 24; height: 1 }
                Text { text: "Transpose"; font.pixelSize: 26; height: 76; verticalAlignment: Text.AlignVCenter }
                Chip { text: "−½"; width: 82; onClicked: panel.command("transposeScore", { semitones: -1 }) }
                Chip { text: "+½"; width: 82; onClicked: panel.command("transposeScore", { semitones: 1 }) }
                Chip { text: "8va"; width: 82; onClicked: panel.command("transposeScore", { semitones: 12 }) }
                Chip { text: "8vb"; width: 82; onClicked: panel.command("transposeScore", { semitones: -12 }) }
            }
        }
    }
}
