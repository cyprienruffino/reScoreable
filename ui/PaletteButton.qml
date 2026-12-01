// A palette button, with an icon (ui/icons) or a text label; inverted when
// checked.
import QtQuick

Rectangle {
    id: button
    property string text
    property string icon
    property bool checked: false
    signal clicked()

    width: 78 // eleven in a row on the Move's screen
    height: 94
    radius: 8
    border.width: 3
    opacity: enabled ? 1 : 0.3
    color: (tap.pressed || checked) ? "black" : "white"

    Rectangle {
        // The icons are black on transparent: a checked button shows its icon
        // on a white disc
        anchors.centerIn: parent
        visible: button.icon !== "" && (button.checked || tap.pressed)
        width: Math.min(80, button.width - 12)
        height: width
        radius: width / 2
        color: "white"
    }
    Image {
        anchors.centerIn: parent
        visible: button.icon !== ""
        source: button.icon ? "icons/" + button.icon + ".png" : ""
        width: Math.min(86, button.width - 6)
        height: Math.min(86, button.height - 6)
        smooth: true
    }
    Text {
        anchors.centerIn: parent
        visible: button.icon === ""
        text: button.text
        font.pixelSize: 34
        color: (tap.pressed || button.checked) ? "white" : "black"
    }
    // A MouseArea rather than a TapHandler: it takes the tap, which then
    // doesn't reach what's underneath, like the page
    MouseArea { id: tap; anchors.fill: parent; enabled: button.enabled; onClicked: button.clicked() }
}
