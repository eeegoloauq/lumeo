pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Effects
import Lumeo
import "format.js" as Format

// A title being watched, in Continue watching: wide 16:9 backdrop with the
// title logo overlaid (falling back to set text) and a compact bottom row
// holding play, a short progress bar, the episode and remaining minutes
// without a trailing "left" (decisions/interface.md).
AbstractButton {
    id: card

    required property var item
    property int season
    property int episode
    // The share of it seen, and the seconds left: 0 when not started.
    property real watched
    property real remaining
    // Its download mark's key (DownloadMark.key).
    property string markKey

    readonly property bool lifted: hovered || visualFocus
    readonly property string whereText: [
        card.episode > 0 ? qsTrId("downloadsSeasonEpisode").arg(card.season).arg(card.episode) : "",
        card.remaining > 0 ? Words.minutes(card.remaining) : "",
    ].filter(p => p).join(" · ")

    implicitWidth: 300
    implicitHeight: Math.round(300 * 9 / 16)
    focusPolicy: Qt.TabFocus
    hoverEnabled: true
    // Over its neighbours while lifted, or the next one covers its shadow.
    z: lifted ? 1 : 0
    Accessible.name: item.title

    // The right button where it was pressed, or the Menu key or Shift+F10 at
    // its middle: the title menu (TitleActions).
    signal menu(point at)
    TapHandler { acceptedButtons: Qt.RightButton; onTapped: point => card.menu(point.position) }
    Keys.onMenuPressed: menu(Qt.point(width / 2, height / 2))
    Keys.onPressed: event => {
        if (event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier) {
            menu(Qt.point(width / 2, height / 2))
            event.accepted = true
        }
    }
    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()
    HoverHandler { cursorShape: Qt.PointingHandCursor }

    background: null
    contentItem: Item {
        id: picture
        scale: card.lifted ? 1.05 : 1
        Behavior on scale { NumberAnimation { duration: 140; easing.type: Easing.OutQuad } }
        layer.enabled: card.lifted
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: "#b3000000"
            shadowBlur: 0.7
            shadowVerticalOffset: 8
            shadowHorizontalOffset: 0
        }

        Rectangle { anchors.fill: parent; color: Tokens.raised }
        Image {
            anchors.fill: parent
            source: Format.art(card.item.background ?? "")
            // Decoded at the size it is drawn, with a little to spare for the lift.
            sourceSize.width: Math.ceil(card.width * 1.1)
            fillMode: Image.PreserveAspectCrop
        }
        // Soft bottom wash keeps the overlaid logo and compact progress line
        // readable over arbitrary backdrops without hiding the upper frame.
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.25; color: Qt.alpha(Tokens.page, 0) }
                GradientStop { position: 0.68; color: Qt.alpha(Tokens.page, 0.7) }
                GradientStop { position: 1.0; color: Qt.alpha(Tokens.page, 0.9) }
            }
        }
        // Logo inside the card, falling back cleanly to text when absent or
        // unready; no timer or animation inside a pooled delegate.
        Image {
            id: logoImage
            objectName: "resumeLogo"
            anchors { left: parent.left; bottom: metaRow.top; leftMargin: 12; bottomMargin: 8 }
            width: Math.min(180, card.width - 24)
            height: 44
            source: Format.logo(card.item.logo ?? "")
            sourceSize.height: 48
            fillMode: Image.PreserveAspectFit
            horizontalAlignment: Image.AlignLeft
            verticalAlignment: Image.AlignBottom
            visible: card.item.logo !== undefined && card.item.logo !== "" && status === Image.Ready
        }
        Text {
            objectName: "resumeTitle"
            anchors { left: parent.left; right: parent.right; bottom: metaRow.top; leftMargin: 12; rightMargin: 12; bottomMargin: 6 }
            visible: !logoImage.visible
            text: card.item.title ?? ""
            color: Tokens.text
            font.family: Tokens.fontSans
            font.pixelSize: 18
            font.weight: Font.Bold
            elide: Text.ElideRight
        }
        Row {
            id: metaRow
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 12; rightMargin: 12; bottomMargin: 10 }
            spacing: 7

            Glyph {
                anchors.verticalCenter: parent.verticalCenter
                glyph: "play_arrow"
                size: 16
                color: Tokens.text
            }
            Rectangle {
                objectName: "resumeBar"
                anchors.verticalCenter: parent.verticalCenter
                visible: card.watched > 0
                width: 48
                height: 3
                radius: 1.5
                color: Qt.alpha(Tokens.text, 0.3)

                Rectangle {
                    width: Math.max(3, parent.width * Math.min(1, Math.max(0, card.watched)))
                    height: parent.height
                    radius: parent.radius
                    color: Tokens.text
                }
            }
            Text {
                objectName: "where"
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, parent.width - x)
                visible: text !== ""
                text: card.whereText
                color: Tokens.dim
                font.family: Tokens.fontSans
                font.pixelSize: Tokens.textCode
                font.weight: Font.Medium
                elide: Text.ElideRight
            }
        }
        StatusMark {
            anchors { top: parent.top; right: parent.right; margins: 8 }
            markKey: card.markKey
        }
        // The keyboard's ring, in the accent, findable on any artwork.
        Rectangle {
            anchors.fill: parent
            visible: card.visualFocus
            color: "transparent"
            border.width: 2
            border.color: Theme.accent
        }
    }
}
