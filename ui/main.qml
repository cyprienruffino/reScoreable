// Score's frontend: shows the pages the backend draws. Tap the left or right
// edge of the page, or the arrows, to turn pages; PDF exports the score into
// My files.
import QtQuick
import net.asivery.AppLoad 1.0

Rectangle {
    id: root
    anchors.fill: parent
    color: "white"

    // Must match backend/main.cpp
    readonly property int msgOpen: 1
    readonly property int msgPage: 2
    readonly property int msgExportPdf: 3
    readonly property int msgReady: 100
    readonly property int msgOpened: 101
    readonly property int msgDrawn: 102
    readonly property int msgExported: 103
    readonly property int msgError: 104

    property string title: ""
    property int page: 1
    property int pages: 0
    property string status: "Opening…"
    // Elements on the current page: {id, kind, x, y, w, h} in image pixels
    property var elements: []

    function unloading() {
        backend.terminate()
    }

    function send(type, object) {
        backend.sendMessage(type, JSON.stringify(object))
    }

    function showPage(number) {
        if (pages === 0) {
            return
        }
        const clamped = Math.max(1, Math.min(pages, number))
        if (clamped !== page || pageImage.source == "") {
            page = clamped
            status = "Drawing…"
            send(msgPage, { page: clamped })
        }
    }

    function readJson(path) {
        const request = new XMLHttpRequest()
        request.open("GET", "file://" + path, false)
        request.send()
        try {
            return JSON.parse(request.responseText)
        } catch (error) {
            return []
        }
    }

    AppLoad {
        id: backend
        applicationID: "score"
        onMessageReceived: (type, contents) => {
            const message = JSON.parse(contents || "{}")
            switch (type) {
            case root.msgReady:
                root.send(root.msgOpen, { width: Math.round(pageArea.width), height: Math.round(pageArea.height) })
                break
            case root.msgOpened:
                root.title = message.title
                root.pages = message.pages
                root.page = 0
                root.showPage(1)
                break
            case root.msgDrawn:
                root.page = message.page
                root.pages = message.pages
                pageImage.source = "file://" + message.image
                root.elements = root.readJson(message.elements)
                root.status = ""
                break
            case root.msgExported:
                root.status = "Adding the PDF to My files…"
                library.importFiles([message.path])
                break
            case root.msgError:
                root.status = message.message
                break
            }
        }
    }

    Library {
        id: library
        onImported: (documentId, name) => root.status = "Exported to My files: " + name
        onFailed: path => root.status = "Couldn't add the PDF to My files"
    }

    // Toolbar
    Rectangle {
        id: toolbar
        anchors { top: parent.top; left: parent.left; right: parent.right }
        height: 96
        color: "white"

        Row {
            anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
            spacing: 12
            ToolButton { text: "‹"; enabled: root.page > 1; onClicked: root.showPage(root.page - 1) }
            Text {
                width: 150
                height: 72
                verticalAlignment: Text.AlignVCenter
                horizontalAlignment: Text.AlignHCenter
                text: root.pages ? root.page + " / " + root.pages : ""
                font.pixelSize: 30
            }
            ToolButton { text: "›"; enabled: root.page < root.pages; onClicked: root.showPage(root.page + 1) }
        }
        Text {
            anchors { centerIn: parent }
            width: parent.width - 2 * 300
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: root.title
            font.pixelSize: 30
            font.bold: true
        }
        ToolButton {
            anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
            width: 140
            text: "PDF"
            enabled: root.pages > 0
            onClicked: {
                root.status = "Exporting…"
                root.send(root.msgExportPdf, { path: "/tmp/score/" + (root.title || "Score") + ".pdf" })
            }
        }
        Rectangle { anchors { bottom: parent.bottom; left: parent.left; right: parent.right } height: 3; color: "black" }
    }

    // The page
    Item {
        id: pageArea
        anchors { top: toolbar.bottom; left: parent.left; right: parent.right; bottom: parent.bottom }

        Image {
            id: pageImage
            anchors.fill: parent
            fillMode: Image.PreserveAspectFit
            cache: false
            smooth: false
        }

        // Page turns: the outer quarters of the page
        TapHandler {
            onTapped: (point) => {
                if (point.position.x < pageArea.width / 4) {
                    root.showPage(root.page - 1)
                } else if (point.position.x > pageArea.width * 3 / 4) {
                    root.showPage(root.page + 1)
                }
            }
        }

        Text {
            anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: 24 }
            visible: root.status !== ""
            text: root.status
            font.pixelSize: 28
            Rectangle { z: -1; anchors.fill: parent; anchors.margins: -12; color: "white"; border.width: 2 }
        }
    }

    component ToolButton: Rectangle {
        id: button
        property string text
        signal clicked()
        width: 72
        height: 72
        radius: 8
        border.width: 3
        opacity: enabled ? 1 : 0.3
        color: tap.pressed ? "black" : "white"
        Text {
            anchors.centerIn: parent
            text: button.text
            font.pixelSize: 40
            color: tap.pressed ? "white" : "black"
        }
        TapHandler { id: tap; onTapped: button.clicked() }
    }
}
