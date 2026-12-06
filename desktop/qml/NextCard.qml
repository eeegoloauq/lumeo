import QtQuick
import QtQuick.Controls.Basic
import Lumeo

// The next episode, offered over the credits or the held last frame: its
// still, a ring that fills as the countdown runs, and its name. A press
// starts it.
AbstractButton {
    id: card

    required property var episode
    property string stills: "show"
    // A frame from its file on disk, when it has no still.
    property string frame
    property real fill
    // Counting down on the held last frame: the ring animates smoothly to 1
    // over countdownMs instead of stepping with the 100 ms C++ timer.
    property bool counting: false
    property int countdownMs: 0
    // Seconds until it starts by itself; -1 when it waits for a press.
    property int secondsLeft: -1

    implicitWidth: 340
    implicitHeight: column.implicitHeight
    focusPolicy: Qt.NoFocus
    hoverEnabled: true
    HoverHandler { cursorShape: Qt.PointingHandCursor }

    background: Rectangle {
        radius: 12
        color: card.hovered ? "#f02a2a2a" : "#e01c1c1c"
    }

    contentItem: Column {
        id: column

        EpisodeStill {
            width: card.width
            height: 180
            episode: card.episode
            stills: card.stills
            frame: card.frame

            // Over the credits the ring follows the video position directly; on
            // the held last frame a vsync-driven animation sweeps it smoothly.
            Item {
                anchors.centerIn: parent
                width: 56
                height: 56
                visible: card.secondsLeft >= 0

                ProgressRing {
                    id: ring
                    objectName: "nextRing"
                    anchors.fill: parent
                    fraction: card.counting ? animatedFraction : card.fill
                    stroke: 3
                    color: "white"

                    property real animatedFraction: 0

                    function syncSweep() {
                        sweep.stop()
                        if (!card.counting || !card.visible || card.countdownMs <= 0)
                            return
                        animatedFraction = card.fill
                        sweep.from = card.fill
                        sweep.duration = card.countdownMs
                        sweep.start()
                    }

                    NumberAnimation {
                        id: sweep
                        target: ring
                        property: "animatedFraction"
                        to: 1
                    }

                    Connections {
                        target: card
                        function onCountingChanged() { Qt.callLater(ring.syncSweep) }
                        function onVisibleChanged() { Qt.callLater(ring.syncSweep) }
                    }
                }
            }

            Glyph { anchors.centerIn: parent; glyph: "play_arrow"; size: 30; color: "white" }
        }

        Column {
            width: card.width
            padding: 12
            spacing: 3

            Text {
                text: card.secondsLeft >= 0 ? qsTrId("playerNextIn", card.secondsLeft) : qsTrId("playerNextEpisode")
                color: "#aaaaaa"
                font.family: Tokens.fontSans
                font.pixelSize: 12
            }

            Text {
                width: parent.width - 24
                text: Words.episodeName(card.episode)
                elide: Text.ElideRight
                color: "white"
                font.family: Tokens.fontSans
                font.pixelSize: 15
                font.weight: Font.DemiBold
            }
        }
    }
}
