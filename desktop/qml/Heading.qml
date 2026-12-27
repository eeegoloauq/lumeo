pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import Lumeo
import "format.js" as Format

// What a banner says: the title card the provider drew, or the title set in
// type, a line of facts with optional quality badges, and the overview. The
// scrim handles legibility without an offscreen shadow layer over the copy.
Column {
    id: heading

    required property var item
    // The facts after the rating, in order; empty ones are left out.
    property var facts: []
    // Short monochrome release badges shown beside the facts ("4K", "DV").
    property var badges: []
    // Reserve the badge row's height even before sources arrive so nothing
    // above jumps upward when quality tags appear.
    property bool reserveBadges: false
    // The rating bold, where it heads the line on its own.
    property bool strongRating
    property real overviewWidth: 520
    property int overviewLines: 3
    property real overviewGap: 12
    // Lets a truncated overview expand inline (title page).
    property bool expandable: false
    property bool expanded: false

    // Fixed height for the logo/title slot so switching from a catalog row
    // (no logo yet) to detailed metadata (with logo) never shifts the layout.
    Item {
        width: Math.min(640, heading.width)
        height: 132

        HeroLogo {
            anchors.fill: parent
            url: heading.item.logo ?? ""
            title: heading.item.title ?? ""
        }
    }
    Item { width: 1; height: 14 }
    Flow {
        width: parent.width
        spacing: 6

        readonly property string rating: Format.rating(heading.item.imdbRating, Qt.locale())
        readonly property string factText: heading.facts.filter(part => !!part).join(" · ")

        Text {
            visible: parent.rating !== ""
            text: parent.rating
            color: Tokens.text
            font.family: Tokens.fontSans
            font.pixelSize: Tokens.textMeta
            font.weight: heading.strongRating ? Font.Bold : Font.Medium
        }
        Text {
            visible: parent.rating !== "" && parent.factText !== ""
            text: "·"
            color: Tokens.dim
            font.family: Tokens.fontSans
            font.pixelSize: Tokens.textMeta
        }
        Text {
            visible: parent.factText !== ""
            text: parent.factText
            color: Tokens.dim
            font.family: Tokens.fontSans
            font.pixelSize: Tokens.textMeta
            font.weight: Font.Medium
            font.letterSpacing: 0.1
            elide: Text.ElideRight
        }
    }
    Item { width: 1; height: heading.overviewGap; visible: overview.visible }
    Text {
        id: overview
        objectName: "overviewText"
        width: Math.min(heading.overviewWidth, parent.width)
        visible: text !== ""
        text: heading.item.overview ?? ""
        color: Tokens.text
        font.family: Tokens.fontSans
        font.pixelSize: Tokens.textBody
        lineHeightMode: Text.FixedHeight
        lineHeight: Tokens.textBody * 1.45
        wrapMode: Text.Wrap
        maximumLineCount: heading.expanded ? 100 : heading.overviewLines
        elide: Text.ElideRight
    }
    AbstractButton {
        id: toggle
        objectName: "overviewToggle"
        visible: heading.expandable && overview.visible && (overview.truncated || heading.expanded)
        topPadding: 4
        bottomPadding: 2
        leftPadding: 0
        rightPadding: 0
        focusPolicy: Qt.TabFocus
        onClicked: heading.expanded = !heading.expanded
        HoverHandler { cursorShape: Qt.PointingHandCursor }

        contentItem: Text {
            text: heading.expanded ? qsTrId("itemOverviewLess") : qsTrId("itemOverviewMore")
            color: toggle.hovered ? Tokens.text : Tokens.dim
            font.family: Tokens.fontSans
            font.pixelSize: Tokens.textData
            font.weight: Font.DemiBold
        }
    }
    // Technical badges sit on their own quiet row beneath the overview so the
    // facts line stays uncluttered and badges never crowd the genres.
    Item { width: 1; height: 10; visible: badgeSlot.visible }
    Item {
        id: badgeSlot
        width: parent.width
        height: Math.max(18, badgeRow.implicitHeight)
        visible: heading.reserveBadges || heading.badges.length > 0

        Flow {
            id: badgeRow
            objectName: "qualityBadges"
            width: parent.width
            spacing: 6
            visible: heading.badges.length > 0

            Repeater {
                model: heading.badges

                Rectangle {
                    id: badge
                    required property string modelData
                    height: 18
                    width: badgeText.implicitWidth + 10
                    radius: 3
                    color: "transparent"
                    border.width: 1
                    border.color: Qt.alpha(Tokens.text, 0.45)

                    Text {
                        id: badgeText
                        anchors.centerIn: parent
                        text: badge.modelData
                        color: Tokens.text
                        font.family: Tokens.fontSans
                        font.pixelSize: 10
                        font.weight: Font.Bold
                        font.letterSpacing: 0.3
                    }
                }
            }
        }
    }
}
