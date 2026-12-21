import QtQuick
import QtQuick.Controls.Basic
import Lumeo

// The one action the whole product is built around: one on a screen, in the
// accent (decisions/interface.md). When resuming, the pill trades its label
// for a short progress bar and remaining time.
Button {
    id: button

    // 0..1 when resuming part way through; negative for the standard text button.
    property real progress: -1
    property string remaining: ""
    readonly property bool resuming: progress >= 0 && remaining !== ""

    implicitHeight: 52
    leftPadding: 22
    rightPadding: 22
    spacing: 8
    focusPolicy: Qt.TabFocus
    font.family: Tokens.fontSans
    font.pixelSize: 15
    font.weight: Font.DemiBold
    font.letterSpacing: 0.1
    icon.source: "qrc:/qt/qml/Lumeo/icons/play_arrow.svg"
    icon.width: 22
    icon.height: 22
    icon.color: Tokens.page
    palette.buttonText: Tokens.page
    Accessible.name: resuming ? text + " · " + remaining : text
    // Nothing to play: present, so the page does not shift, but out.
    opacity: enabled ? 1 : 0.4

    contentItem: Row {
        spacing: button.resuming ? 10 : button.spacing

        Glyph {
            anchors.verticalCenter: parent.verticalCenter
            glyph: "play_arrow"
            size: 22
            color: Tokens.page
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: !button.resuming
            text: button.text
            color: Tokens.page
            font: button.font
        }
        Item {
            anchors.verticalCenter: parent.verticalCenter
            visible: button.resuming
            width: 58
            height: 6

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                height: 3
                radius: 1.5
                color: Qt.alpha(Tokens.page, 0.25)

                Rectangle {
                    width: Math.max(3, parent.width * Math.min(1, Math.max(0, button.progress)))
                    height: parent.height
                    radius: parent.radius
                    color: Tokens.page
                }
            }
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                x: Math.max(0, Math.min(parent.width - width,
                                        parent.width * Math.min(1, Math.max(0, button.progress)) - width / 2))
                width: 6
                height: 6
                radius: 3
                color: Tokens.page
            }
        }
        Text {
            objectName: "playRemaining"
            anchors.verticalCenter: parent.verticalCenter
            visible: button.resuming
            text: button.remaining
            color: Tokens.page
            font: button.font
        }
    }

    background: Rectangle {
        radius: Tokens.radiusControl
        color: Theme.accent

        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: Tokens.page
            opacity: button.down ? 0.1 : button.hovered ? 0.08 : 0
        }
        // Outside the fill, which is the accent the ring is drawn in.
        Rectangle {
            anchors.fill: parent
            anchors.margins: -4
            radius: parent.radius + 4
            color: "transparent"
            visible: button.visualFocus
            border.width: 2
            border.color: Theme.accent
        }
    }

    HoverHandler { cursorShape: Qt.PointingHandCursor }
}
