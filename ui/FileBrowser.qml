// Browses the tablet's files for scores to open: MEI, MuseScore and
// MusicXML files. Opening one imports it into the score list. Or, choosing
// a folder, browses folders only, to save in one.
import QtQuick

Rectangle {
    id: browser
    color: "white"
    visible: false

    property string path: ""
    property string parentPath: ""
    property var entries: []
    property bool choosingFolder: false
    readonly property var shown: choosingFolder ? entries.filter(entry => entry.folder) : entries
    property int page: 0
    readonly property int perPage: 12
    readonly property int pages: Math.max(1, Math.ceil(shown.length / perPage))

    signal browse(string path)
    signal choose(string path)
    signal chooseFolder(string path)

    function show(folder) {
        path = folder.path
        parentPath = folder.parent
        entries = folder.entries
        page = 0
    }

    // Not on the top edge, where a swipe down opens AppLoad's menu
    MouseArea { anchors { fill: parent; topMargin: 12 } }

    Column {
        anchors { fill: parent; margins: 40 }
        spacing: 16

        Item {
            width: parent.width
            height: 80
            Text { anchors.verticalCenter: parent.verticalCenter; text: browser.choosingFolder ? "Export to a folder" : "Open a score"; font.pixelSize: 48; font.bold: true }
            Chip { anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: "Cancel"; onClicked: browser.visible = false }
        }
        Text {
            width: parent.width
            text: browser.path
            elide: Text.ElideLeft
            font.pixelSize: 26
            color: "#555555"
        }
        Row {
            spacing: 12
            Chip { text: "‹ Up"; enabled: browser.parentPath !== ""; onClicked: browser.browse(browser.parentPath) }
            Chip { text: "Home"; onClicked: browser.browse("") }
            Chip { visible: browser.choosingFolder; text: "Save here"; onClicked: { browser.visible = false; browser.chooseFolder(browser.path) } }
        }

        Column {
            width: parent.width
            Repeater {
                model: browser.shown.slice(browser.page * browser.perPage, (browser.page + 1) * browser.perPage)
                delegate: Rectangle {
                    width: parent.width
                    height: 80
                    color: tap.pressed ? "black" : "white"
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: "black" }
                    Text {
                        anchors { left: parent.left; leftMargin: 8; right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        text: (modelData.folder ? "▸ " : "") + modelData.name + (modelData.folder ? "/" : "")
                        elide: Text.ElideMiddle
                        font.pixelSize: 32
                        font.bold: modelData.folder
                        color: tap.pressed ? "white" : "black"
                    }
                    MouseArea {
                        id: tap
                        anchors.fill: parent
                        onClicked: modelData.folder ? browser.browse(modelData.path) : browser.choose(modelData.path)
                    }
                }
            }
            Text {
                visible: browser.shown.length === 0
                text: browser.choosingFolder ? "No folders here" : "No folders or scores here"
                font.pixelSize: 30
            }
        }
        Row {
            spacing: 12
            visible: browser.pages > 1
            Chip { width: 72; text: "‹"; enabled: browser.page > 0; onClicked: browser.page-- }
            Text { height: 72; verticalAlignment: Text.AlignVCenter; text: (browser.page + 1) + " / " + browser.pages; font.pixelSize: 26 }
            Chip { width: 72; text: "›"; enabled: browser.page < browser.pages - 1; onClicked: browser.page++ }
        }
        Text {
            width: parent.width
            wrapMode: Text.WordWrap
            text: browser.choosingFolder ? "Open the folder to export to, then Save here."
                : "MEI, MuseScore (.mscz, .mscx), MusicXML (.musicxml, .xml, .mxl) and iReal Pro (.html, or a page with irealb:// links) files. Opening one adds a copy to your scores; an iReal Pro playlist becomes a library of charts, at the top of the list."
            font.pixelSize: 24
            color: "#555555"
        }
    }
}
