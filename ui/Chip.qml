// A button with a text label; inverted when checked.
import QtQuick

Rectangle {
    id: chip
    property string text
    property bool checked: false
    signal clicked()

    width: Math.max(140, label.implicitWidth + 40)
    height: 76
    radius: 8
    border.width: 3
    opacity: enabled ? 1 : 0.3
    color: (tap.pressed || checked) ? "black" : "white"

    Text {
        id: label
        anchors.centerIn: parent
        text: chip.text
        font.pixelSize: 30
        color: (tap.pressed || chip.checked) ? "white" : "black"
    }
    TapHandler { id: tap; onTapped: chip.clicked() }
}
