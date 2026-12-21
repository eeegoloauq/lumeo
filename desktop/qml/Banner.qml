import QtQuick
import Lumeo
import "format.js" as Format

// The artwork at the head of a page, under the scrim that turns a frame we
// do not control into the page. Decoded at the screen's width: the window
// can grow to it, not past it.
Item {
    id: root

    property string url
    // Off, the picture is let go: at the screen's width it is the most a page
    // holds, decoded and as a texture, and a page under another shows none.
    property bool held: true
    // True while a trailer plays in place of the still backdrop so the scrim
    // eases back to its light baseline instead of carrying the still's boost.
    property bool playing: false
    // Measured 80th-percentile luminance of the hero copy zone for [url].
    property real tone: 0
    // Over the artwork and under the scrim: a picture moving in its place.
    default property alias content: slot.data

    function smoothstep(edge0, edge1, x) {
        const t = Math.max(0, Math.min(1, (x - edge0) / (edge1 - edge0)))
        return t * t * (3 - 2 * t)
    }

    readonly property real targetBoost: root.playing ? 0 : smoothstep(0.30, 0.85, root.tone)
    property real boost: root.targetBoost
    Behavior on boost { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }

    Component.onCompleted: root.tone = ArtworkTone.luminance(root.url)
    onUrlChanged: root.tone = ArtworkTone.luminance(root.url)

    Connections {
        target: ArtworkTone
        function onMeasured(url, luminance) {
            if (url === root.url)
                root.tone = luminance
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Tokens.surface
        visible: art.status !== Image.Ready
    }
    Image {
        id: art
        objectName: "bannerArt"
        anchors.fill: parent
        source: root.held ? Format.art(root.url) : ""
        sourceSize.width: Screen.width
        fillMode: Image.PreserveAspectCrop
        verticalAlignment: Image.AlignTop
    }
    Item {
        id: slot
        anchors.fill: parent
    }
    ShaderEffect {
        objectName: "bannerScrim"
        anchors.fill: parent
        property color ground: Tokens.page
        property real boost: root.boost
        fragmentShader: "qrc:/qt/qml/Lumeo/shaders/scrim.frag.qsb"
    }
}
