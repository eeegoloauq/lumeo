pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import Lumeo

// One episode in a season's strip: text sits over a soft gradient inside the
// 16:9 frame, with up to two lines of synopsis for watched episodes and the
// next one to play. Clicking or Enter plays directly; ⋯, right-click and
// Menu open TitleMenu for copy choice, download, watched and rating.
AbstractButton {
    id: card

    required property var episode
    // Highlights the episode Play in the hero starts next.
    property bool current
    // Show up to two lines of synopsis (watched episodes and next to play only).
    property bool showSynopsis
    // Fallback duration label from the series metadata.
    property string runtime
    // How the still is shown: "show", "blur" until watched, or "hide".
    property string stills: "show"
    // How far into it the viewer is; 0 for none. Seen to the end is the eye.
    property real bar
    property bool watched
    // Its download mark's key (DownloadMark.key).
    property string markKey
    readonly property alias onDisk: status.onDisk
    // A frame from the file on disk, for an episode with no still.
    property string frame
    // Out, but nothing can fetch it and it is not on disk.
    property bool unreachable

    signal played()
    // Left or right from this card, by one.
    signal step(int by)
    // The right button where it was pressed, the ⋯ button, or Menu / Shift+F10.
    signal menu(point at)

    readonly property bool upcoming: !!episode.released && new Date(episode.released) > new Date()
    readonly property string named: Words.episodeTitle(episode)
    readonly property bool hasSynopsis: showSynopsis && !!episode.overview
    readonly property string metaLine: {
        const parts = []
        const released = card.episode.released
        if (released && card.upcoming)
            parts.push(qsTrId("itemOutDate").arg(Words.shortDate(released)))
        else {
            if (card.runtime)
                parts.push(card.runtime)
            // Only lately out is the air date worth showing.
            if (released && (new Date() - new Date(released)) / 86400000 <= 14)
                parts.push(Words.shortDate(released))
        }
        if (card.episode.rating > 0)
            parts.push(Number(card.episode.rating).toLocaleString(Qt.locale(), "f", 1))
        return parts.join(" · ")
    }

    implicitWidth: 300
    implicitHeight: Math.round(300 * 9 / 16)
    hoverEnabled: true
    Accessible.name: Words.episodeName(episode)

    onClicked: if (!upcoming) played()
    TapHandler { acceptedButtons: Qt.RightButton; onTapped: point => card.menu(point.position) }
    Keys.onMenuPressed: menu(Qt.point(width / 2, height / 2))
    Keys.onPressed: event => {
        if (event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier) {
            menu(Qt.point(width / 2, height / 2))
            event.accepted = true
        }
    }
    Keys.onLeftPressed: step(-1)
    Keys.onRightPressed: step(1)
    Keys.onReturnPressed: if (!upcoming) played()
    Keys.onEnterPressed: if (!upcoming) played()
    HoverHandler { cursorShape: card.upcoming ? Qt.ArrowCursor : Qt.PointingHandCursor }

    background: null
    contentItem: Item {
        EpisodeStill {
            id: still
            anchors.fill: parent
            episode: card.episode
            stills: card.stills
            watched: card.watched
            bar: card.bar
            faint: card.upcoming || card.unreachable
            frame: card.frame
        }

        // Keeps episode text legible over arbitrary stills without flattening
        // the upper part of the frame.
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.25; color: Qt.alpha(Tokens.page, 0) }
                GradientStop { position: 0.65; color: Qt.alpha(Tokens.page, 0.72) }
                GradientStop { position: 1.0; color: Qt.alpha(Tokens.page, 0.92) }
            }
        }

        StatusMark {
            id: status
            anchors { top: parent.top; right: parent.right; margins: 8 }
            watched: card.watched
            markKey: card.markKey
        }

        // Subtle play glyph centered on hover; clicking anywhere plays.
        Rectangle {
            anchors.centerIn: parent
            width: 44
            height: 44
            radius: width / 2
            color: "#e6ffffff"
            visible: card.hovered && !card.upcoming && !moreBtn.hovered
            Glyph { anchors.centerIn: parent; glyph: "play_arrow"; size: 24; color: "black" }
        }

        Column {
            anchors {
                left: parent.left
                right: moreBtn.left
                bottom: parent.bottom
                leftMargin: 12
                rightMargin: 6
                bottomMargin: 10
            }
            spacing: 2

            Text {
                width: parent.width
                text: qsTrId("itemEpisodeNumber").arg(card.episode.number)
                color: card.current ? Tokens.text : Tokens.dim
                font.family: Tokens.fontSans
                font.pixelSize: 10
                font.weight: Font.Bold
                font.letterSpacing: 0.4
                font.capitalization: Font.AllUppercase
                elide: Text.ElideRight
            }
            Text {
                width: parent.width
                visible: card.named !== ""
                text: card.named
                color: card.upcoming || card.unreachable ? Tokens.muted : Tokens.text
                font.family: Tokens.fontSans
                font.pixelSize: Tokens.textCard
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Text {
                objectName: "episodeSynopsis"
                width: parent.width
                visible: card.hasSynopsis
                text: card.episode.overview ?? ""
                color: Tokens.dim
                font.family: Tokens.fontSans
                font.pixelSize: 11
                lineHeightMode: Text.FixedHeight
                lineHeight: 14
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            Row {
                width: parent.width
                visible: card.metaLine !== ""
                spacing: 4
                topPadding: 2

                Glyph {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !card.upcoming && !card.unreachable
                    glyph: "play_arrow"
                    size: 13
                    color: Tokens.dim
                }
                Text {
                    width: parent.width - (card.upcoming || card.unreachable ? 0 : 17)
                    anchors.verticalCenter: parent.verticalCenter
                    text: card.metaLine
                    color: Tokens.dim
                    font.family: Tokens.fontSans
                    font.pixelSize: Tokens.textCode
                    elide: Text.ElideRight
                }
            }
        }

        AbstractButton {
            id: moreBtn
            objectName: "episodeMore"
            anchors { right: parent.right; bottom: parent.bottom; rightMargin: 6; bottomMargin: 6 }
            width: 28
            height: 28
            z: 2
            focusPolicy: Qt.NoFocus
            hoverEnabled: true
            ToolTip {
                text: qsTrId("itemMore")
                visible: moreBtn.hovered
            }
            onClicked: card.menu(moreBtn.mapToItem(card, moreBtn.width / 2, moreBtn.height / 2))
            HoverHandler { cursorShape: Qt.PointingHandCursor }

            background: Rectangle {
                radius: width / 2
                color: moreBtn.hovered ? Qt.alpha(Tokens.text, 0.2) : "transparent"
            }
            contentItem: Item {
                Glyph {
                    anchors.centerIn: parent
                    glyph: "more_horiz"
                    size: 18
                    color: moreBtn.hovered ? Tokens.text : Tokens.dim
                }
            }
        }

        // Outside the picture, so it reads at a glance over any still.
        Rectangle {
            anchors.fill: parent
            anchors.margins: -2
            radius: Tokens.radiusArt + 2
            color: "transparent"
            visible: card.activeFocus
            border.width: 2
            border.color: card.upcoming ? Tokens.muted : Tokens.text
        }
    }
}
