pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Lumeo

// A download playing, or a title's trailer, with the bar over it. Keys and mouse buttons go to mpv
// as its own keys, down and up; everything the bar shows is read back from
// mpv's properties (decisions/player.md).
FocusScope {
    id: player

    required property string downloadId
    // What the page that started it called it.
    required property string name
    // A title's trailers in place of a download: {urls, start, play, played,
    // failed}, [start] the seconds into the first, [play] naming what the
    // title's Play starts and [played] starting it, [failed] told each url
    // that would not play.
    property var trailer: null

    readonly property alias mpv: video
    // Where the clock and the bar stand. A seek past the end lands on the
    // last picture, which on a file whose soundtrack outlasts it sits short
    // of the length: at the end both say the end, not that picture's second.
    readonly property real shownPosition: video.ended && video.duration > 0 ? video.duration : video.position
    // The window's, which the player only asks for: mpv's own fullscreen is
    // not used, so the window and mpv cannot disagree.
    property bool fullscreen: false
    signal fullscreenAsked(bool on)
    // The window's too: kept above the others, and sized to the picture at
    // [width] by [height] screen pixels, as mpv's T and Alt+0 to 2 ask.
    property bool staysOnTop: false
    signal staysOnTopAsked(bool on)
    signal sizeAsked(real width, real height)
    // The window minimised. A film playing then pauses, where the setting
    // says, and plays on when the window is back; one already paused is left
    // as it was.
    property bool minimised: false
    property bool pausedByMinimising: false
    onMinimisedChanged: {
        if (minimised && LocalSettings.pauseMinimised && !video.paused) {
            pausedByMinimising = true
            video.set("pause", true)
        } else if (!minimised && pausedByMinimising) {
            pausedByMinimising = false
            video.set("pause", false)
        }
    }
    readonly property alias playback: session

    // The film is left: the window goes back to the pages.
    signal closed()
    // Another download takes this one's place, in the same sitting.
    signal next(string downloadId, string name)
    // Another player took the window: this one only goes.
    property bool handedOver: false
    // Settings › Storage was asked for: the film goes, the page comes.
    signal storage()
    // Its position has reached the core, or three seconds went by: it may go.
    signal finished()

    function close() {
        session.close()
    }

    // A notice's words. A decoder is said to be missing only once mpv has
    // said so; until then it only failed.
    function trouble(kind, codec) {
        const missing = MpvFacts.has(codec) === 0
        const hint = missing && MpvFacts.installHint ? " " + MpvFacts.installHint : ""
        switch (kind) {
        case "sound":
            return (missing ? qsTrId("playerNoSoundDecoder") : qsTrId("playerNoSoundDecodeFailed")).arg(codec) + hint
        case "picture":
            return (missing ? qsTrId("playerPictureDecoder") : qsTrId("playerPictureDecodeFailed")).arg(codec) + hint
        case "broken":
            return qsTrId("playerDecoderBroken").arg(codec).arg(MpvFacts.unreliable(codec))
                + (MpvFacts.installHint ? " " + MpvFacts.installHint : "")
        case "subtitle":
            return qsTrId("playerSubtitleFailed")
        default:
            return qsTrId("playerCouldNotStartFile")
        }
    }

    // The menu open over the bar, "" for none. Which one is the screen's,
    // since mpv's `c` opens one too.
    property string menu: ""

    function toggleMenu(name) {
        menu = menu === name ? "" : name
        if (menu === "tracks")
            session.tracks.show()
        if (menu === "settings" || menu === "download")
            askCopies = true
        chrome.poke()
    }

    // The title's copies are asked for once something needs them: the
    // Source page, or another copy to offer when this one finds no peers.
    property bool askCopies: session.findingNoPeers
    // Another copy was picked and is starting.
    property bool switching: false

    function pickCopy(index) {
        switching = true
        video.set("pause", true)
        choice.choose(index, true)
    }

    SourceChoice {
        id: choice
        itemId: player.askCopies || player.switching ? session.download.itemId ?? "" : ""
        season: session.download.season ?? 0
        episode: session.download.episode ?? 0
        onStarted: downloadId => player.next(downloadId, session.title)
        onRefused: reason => {
            player.switching = false
            note.say(reason)
        }
    }

    MpvItem {
        id: video
        anchors.fill: parent

        // Esc undoes one thing at a time: an open menu, then fullscreen, then
        // the film, so that one stray press does not end it; q leaves at once.
        onAction: name => {
            if (name === "tracks")
                player.toggleMenu("tracks")
            else if (name === "next") {
                if (session.next && session.next.canAdvance())
                    session.next.advance()
                else
                    video.command(["add", "chapter", "1"])
            }
            else if (name === "escape" && player.menu !== "")
                player.menu = ""
            else if (name === "fullscreen")
                player.fullscreenAsked(!player.fullscreen)
            else if (name === "ontop") {
                note.say(player.staysOnTop ? qsTrId("playerNotOnTop") : qsTrId("playerOnTop"))
                player.staysOnTopAsked(!player.staysOnTop)
            } else if (name.startsWith("size-")) {
                const scale = { half: 0.5, video: 1, double: 2 }[name.slice(5)]
                // The picture as shown, its aspect applied.
                video.get("video-params", params => {
                    if (params?.dw > 0)
                        player.sizeAsked(params.dw * scale, params.dh * scale)
                })
            }
            else if (name === "back" || (name === "escape" && !player.fullscreen))
                player.close()
            else if (name === "escape")
                player.fullscreenAsked(false)
        }
    }

    Playback {
        id: session
        mpv: video
        downloadId: player.downloadId
        urls: player.trailer?.urls ?? []
        trailerPoster: player.trailer?.poster ?? ""
        start: player.trailer?.start ?? 0
        name: player.name
        onClosed: player.closed()
        onFinished: player.finished()
        onMediaPauseRequested: player.pausedByMinimising = false
        onNotice: (kind, codec) => note.say(player.trouble(kind, codec))
        onTrailerFailed: url => player.trailer.failed?.(url)
    }

    function systemMediaKey(key: int): bool {
        return session.systemMediaKeys && (key === Qt.Key_MediaPlay || key === Qt.Key_MediaPause
            || key === Qt.Key_MediaTogglePlayPause || key === Qt.Key_MediaStop
            || key === Qt.Key_MediaNext || key === Qt.Key_MediaPrevious)
    }

    // The desktop delivers transport keys through its media session while it is registered.
    Keys.onPressed: event => event.accepted = player.systemMediaKey(event.key)
        || video.press(event.key, event.text, event.modifiers, event.nativeScanCode, event.isAutoRepeat)
    Keys.onReleased: event => event.accepted = player.systemMediaKey(event.key)
        || video.release(event.key, event.nativeScanCode, event.isAutoRepeat)
    onActiveFocusChanged: if (!activeFocus) video.releaseKeys()
    // A gamepad follows the keyboard: mpv's while the keys are.
    Binding {
        target: Gamepad
        property: "player"
        value: video
        when: player.activeFocus
    }

    // The picture: buttons go to mpv as they change, so its bindings decide,
    // its double click included. Not before there is a picture, or a click
    // would pause a film nobody has seen.
    MouseArea {
        id: picture

        property int sent: Qt.NoButton

        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        cursorShape: chrome.shown ? Qt.ArrowCursor : Qt.BlankCursor

        onPressedButtonsChanged: {
            const now = pressedButtons
            // A click that closes a menu is only that, not a pause.
            if (now !== Qt.NoButton && player.menu !== "") {
                player.menu = ""
                return
            }
            for (const button of [Qt.LeftButton, Qt.RightButton, Qt.MiddleButton, Qt.BackButton, Qt.ForwardButton]) {
                const down = (now & button) !== 0
                if (down === ((sent & button) !== 0) || (down && !video.hasPicture))
                    continue
                video.button(button, down)
                sent = down ? sent | button : sent & ~button
            }
            chrome.held = now !== Qt.NoButton
            chrome.poke()
        }
        onPositionChanged: mouse => {
            if (video.hasPicture)
                video.pointer(mouse.x, mouse.y)
            chrome.poke()
        }
        onWheel: wheel => {
            if (video.hasPicture)
                video.wheel(wheel.angleDelta, wheel.modifiers)
        }
    }

    // Another episode starting is waited for over the picture, as another
    // copy is.
    PlayerWaiting {
        readonly property bool advancing: session.next?.advancing ?? false

        anchors.fill: parent
        visible: !video.hasPicture || player.switching || advancing
        playback: session
        title: advancing ? Words.episodeName(session.next.starting) : session.title
        copies: advancing ? session.next.choice : choice
        switching: player.switching || advancing
        overPicture: video.hasPicture
        onPickCopy: index => player.pickCopy(index)
        onRetrySwitch: advancing ? session.next.retry() : choice.start()
    }

    Connections {
        target: session.next
        function onNext(downloadId) { player.next(downloadId, session.title) }
    }

    BusyIndicator {
        anchors.centerIn: parent
        width: 56
        height: 56
        visible: video.buffering && video.hasPicture
        running: visible
        palette.dark: "white"
    }

    // A line over the picture under the top band, longer than a page's:
    // what went wrong with the file can take a while to read.
    Toast {
        id: note
        objectName: "notice"
        edge: Qt.TopEdge
        margin: 84
        lasts: 8000
    }

    // The bar follows the mouse and nothing else: up when the pointer moves,
    // gone half a second after it stops. A pointer on a band or a button held
    // keeps it; a key, a pause or a seek does not bring it up.
    Item {
        id: chrome

        property bool shown: true
        property bool held: false
        readonly property bool overBand: topHover.hovered || bottomHover.hovered

        function poke() {
            shown = true
            idle.restart()
        }

        anchors.fill: parent
        opacity: shown ? 1 : 0
        enabled: shown
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 200 } }

        onOverBandChanged: poke()
        onHeldChanged: if (!held) poke()

        Timer {
            id: idle
            interval: 500
            running: true
            onTriggered: chrome.shown = !video.hasPicture || chrome.overBand || chrome.held
                                        || seek.pressed || volume.pressed || player.menu !== ""
        }
        Connections {
            target: video
            function onHasPictureChanged() { if (video.hasPicture) chrome.poke() }
        }

        Rectangle {
            anchors { left: parent.left; right: parent.right; top: parent.top }
            height: 72
            gradient: Gradient {
                GradientStop { position: 0; color: "#8c000000" }
                GradientStop { position: 1; color: "transparent" }
            }
        }

        Rectangle {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 120
            gradient: Gradient {
                GradientStop { position: 0; color: "transparent" }
                GradientStop { position: 1; color: "#b3000000" }
            }
        }

        // A band takes every click and wheel that misses its controls, so
        // none of them reaches the picture.
        MouseArea {
            anchors.fill: topBand
            acceptedButtons: Qt.AllButtons
            onWheel: wheel => wheel.accepted = true
        }

        RowLayout {
            id: topBand
            anchors { left: parent.left; right: parent.right; top: parent.top }
            anchors { leftMargin: 24; rightMargin: 14; topMargin: 16 }
            height: 40
            spacing: 16

            HoverHandler { id: topHover }

            PlayerButton {
                objectName: "playerBack"
                glyph: "arrow_back"
                tip: qsTrId("playerBackEsc")
                onClicked: player.close()
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0

                Text {
                    Layout.fillWidth: true
                    text: session.title
                    elide: Text.ElideRight
                    color: "white"
                    font.family: Tokens.fontSans
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }

                Text {
                    readonly property int season: session.download.season ?? 0
                    readonly property int episode: session.download.episode ?? 0

                    Layout.fillWidth: true
                    visible: episode > 0 || !!player.trailer
                    text: player.trailer ? (session.trailers.length > 1
                                            ? qsTrId("playerTrailerOf").arg(session.trailer + 1).arg(session.trailers.length)
                                            : qsTrId("itemTrailer"))
                        : !visible ? "" : session.episodeTitle === ""
                        ? qsTrId("playerEpisodeId").arg(season).arg(episode)
                        : qsTrId("playerEpisodeTitle").arg(season).arg(episode).arg(session.episodeTitle)
                    elide: Text.ElideRight
                    color: "#b3ffffff"
                    font.family: Tokens.fontSans
                    font.pixelSize: 13
                }
            }
        }

        MouseArea {
            anchors.fill: bottomBand
            acceptedButtons: Qt.AllButtons
            onWheel: wheel => wheel.accepted = true
        }

        ColumnLayout {
            id: bottomBand
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            anchors { leftMargin: 16; rightMargin: 16; bottomMargin: 8 }
            spacing: 4

            HoverHandler { id: bottomHover }

            // Dragged, it pauses and seeks by keyframes so the picture
            // follows the thumb; released, it seeks exactly and plays on.
            Scrubber {
                id: seek

                property bool wasPlaying: false

                objectName: "seekBar"
                Layout.fillWidth: true
                duration: video.duration
                time: player.shownPosition
                chapters: video.chapters
                previews: session.previews
                acquired: {
                    const progress = session.download.progress ?? {}
                    return progress.total > 0 ? progress.completed / progress.total : 0
                }
                onMoved: video.command(["seek", String(value * duration), "absolute+keyframes"])
                onPressedChanged: {
                    if (pressed) {
                        wasPlaying = !video.paused
                        if (wasPlaying)
                            video.set("pause", true)
                        return
                    }
                    video.command(["seek", (value * duration).toFixed(3), "absolute+exact"])
                    if (wasPlaying)
                        video.set("pause", false)
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                spacing: 0

                PlayerButton {
                    objectName: "playPause"
                    glyph: video.paused ? "play_arrow" : "pause"
                    tip: video.paused ? qsTrId("playerPlaySpace") : qsTrId("playerPauseSpace")
                    onClicked: if (video.hasPicture) video.command(["cycle", "pause"])
                }

                PlayerButton {
                    objectName: "previousButton"
                    visible: session.trailer > 0
                    glyph: "skip_previous"
                    tip: qsTrId("playerPreviousTrailer")
                    onClicked: session.playTrailer(session.trailer - 1)
                }

                // The next episode, or the next of a title's trailers.
                PlayerButton {
                    objectName: "nextButton"
                    readonly property bool trailer: !!player.trailer
                    visible: trailer ? session.trailer + 1 < session.trailers.length : !!session.next?.episode.number
                    glyph: "skip_next"
                    tip: trailer ? qsTrId("playerNextTrailer") : qsTrId("playerNextEpisode")
                    onClicked: trailer ? session.playTrailer(session.trailer + 1) : session.next.advance()
                }

                // The slider shows under the pointer; the mark on it is 100%,
                // past which mpv amplifies.
                Row {
                    id: volumeControl

                    readonly property real shown: video.muted ? 0 : video.volume
                    // What the button gives back after the slider went to zero.
                    property real audible: 100

                    HoverHandler { id: volumeHover }

                    Connections {
                        target: video
                        function onVolumeChanged() { if (video.volume > 0) volumeControl.audible = video.volume }
                    }

                    PlayerButton {
                        objectName: "mute"
                        glyph: volumeControl.shown === 0 ? "volume_off"
                            : volumeControl.shown < 60 ? "volume_down" : "volume_up"
                        tip: video.muted ? qsTrId("playerUnmute") : qsTrId("playerMute")
                        onClicked: {
                            if (video.volume === 0) {
                                video.set("volume", volumeControl.audible)
                                video.set("mute", false)
                            } else {
                                video.command(["cycle", "mute"])
                            }
                        }
                    }

                    Slider {
                        id: volume

                        objectName: "volume"
                        anchors.verticalCenter: parent.verticalCenter
                        width: volumeHover.hovered || pressed ? 76 : 0
                        visible: width > 0
                        clip: true
                        padding: 6
                        focusPolicy: Qt.NoFocus
                        from: 0
                        to: 150
                        Behavior on width { NumberAnimation { duration: 150 } }
                        Binding on value { when: !volume.pressed; value: volumeControl.shown }
                        onMoved: {
                            video.set("volume", value)
                            if (video.muted && value > 0)
                                video.set("mute", false)
                        }

                        background: Rectangle {
                            x: volume.leftPadding
                            anchors.verticalCenter: parent.verticalCenter
                            width: volume.availableWidth
                            height: 3
                            color: "#40ffffff"

                            Rectangle {
                                width: parent.width * volume.visualPosition
                                height: parent.height
                                color: "white"
                            }

                            Rectangle {
                                x: parent.width * 100 / volume.to - 1
                                width: 2
                                height: parent.height
                                color: "black"
                            }
                        }

                        handle: Rectangle {
                            x: volume.leftPadding + volume.visualPosition * volume.availableWidth - width / 2
                            anchors.verticalCenter: parent.verticalCenter
                            width: 12
                            height: 12
                            radius: 6
                            color: "white"
                        }
                    }
                }

                Text {
                    objectName: "clock"
                    Layout.leftMargin: 8
                    text: Words.clock(player.shownPosition) + " / " + Words.clock(video.duration)
                    color: "white"
                    font.family: Tokens.fontSans
                    font.pixelSize: 14
                    font.features: { "tnum": 1 }
                }

                Text {
                    readonly property int chapter: seek.chapterAt(player.shownPosition)

                    Layout.fillWidth: true
                    Layout.leftMargin: 8
                    text: chapter >= 0 ? "· " + seek.chapterLabel(chapter) : ""
                    elide: Text.ElideRight
                    color: "#b3ffffff"
                    font.family: Tokens.fontSans
                    font.pixelSize: 14
                }

                PlayerButton {
                    objectName: "downloadButton"
                    visible: !!session.download.id
                    glyph: "download"
                    tip: session.download.state === "done" ? qsTrId("playerOnDisk") : qsTrId("playerDownload")
                    onClicked: player.toggleMenu("download")
                }

                PlayerButton {
                    objectName: "tracksButton"
                    glyph: session.tracks?.subtitlesOn ? "closed_caption" : "closed_caption_outlined"
                    tip: qsTrId("playerSubtitlesShortcut")
                    onClicked: player.toggleMenu("tracks")
                }

                PlayerButton {
                    objectName: "settingsButton"
                    glyph: "settings"
                    tip: qsTrId("playerSettings")
                    onClicked: player.toggleMenu("settings")
                }

                PlayerButton {
                    objectName: "episodesButton"
                    visible: (session.download.episode ?? 0) > 0 || session.trailers.length > 1
                    glyph: "playlist_play"
                    tip: player.trailer ? qsTrId("playerTrailers") : qsTrId("playerEpisodes")
                    onClicked: player.toggleMenu("episodes")
                }

                // What the title's own Play would start, from here; the
                // trailer goes first.
                PlayButton {
                    objectName: "trailerPlay"
                    visible: !!player.trailer?.play
                    implicitHeight: 36
                    Layout.rightMargin: 8
                    text: player.trailer?.play ?? ""
                    onClicked: {
                        player.close()
                        player.trailer.played()
                    }
                }

                PlayerButton {
                    objectName: "fullscreen"
                    glyph: player.fullscreen ? "fullscreen_exit" : "fullscreen"
                    tip: player.fullscreen ? qsTrId("playerExitFullscreen") : qsTrId("playerFullscreen")
                    // mpv's `f` and the button toggle the same property.
                    onClicked: player.fullscreenAsked(!player.fullscreen)
                }
            }
        }
    }

    // Over the picture, whether the bar is up or not: past the opening or an
    // ending with a scene after it, and the next episode.
    Button {
        id: skip
        objectName: "skipButton"
        anchors { right: parent.right; rightMargin: 16; bottom: parent.bottom; bottomMargin: 76 }
        visible: player.menu !== "episodes" && ["intro", "ending"].includes(session.next?.offer ?? "")
        focusPolicy: Qt.NoFocus
        implicitHeight: 44
        leftPadding: 18
        rightPadding: 18
        text: session.next?.offer === "intro" ? qsTrId("playerSkipOpening") : qsTrId("playerSkipEnding")
        font.family: Tokens.fontSans
        font.pixelSize: 15
        font.weight: Font.DemiBold
        palette.buttonText: Tokens.text
        onClicked: session.next.skip()
        background: Rectangle {
            radius: Tokens.radiusControl
            color: Qt.alpha(Tokens.floating, 0.92)
            border.color: Tokens.rim
            clip: true
            // How far the part to skip has run, moved on each position
            // mpv reports, about once a frame.
            Rectangle {
                width: parent.width * (session.next?.fill ?? 0)
                height: parent.height
                radius: parent.radius
                color: Tokens.tint
            }
        }
    }

    NextCard {
        objectName: "nextCard"
        anchors { right: parent.right; rightMargin: 24; bottom: parent.bottom; bottomMargin: 96 }
        visible: player.menu !== "episodes" && session.next?.offer === "next"
        episode: session.next?.episode ?? ({})
        stills: Preferences.current.episodeArtwork ?? "show"
        frame: EpisodeFrames.revision >= 0
               ? EpisodeFrames.of(session.download.itemId + "/" + (session.next?.episode.season ?? 0)
                                  + "/" + (session.next?.episode.number ?? 0))
               : ""
        fill: session.next?.fill ?? 0
        counting: session.next?.counting ?? false
        countdownMs: session.next?.countdownMs ?? 0
        secondsLeft: session.next?.secondsLeft ?? -1
        onClicked: session.next.advance()
    }

    // Every menu ends 24 px from the window's right edge, over the bar.
    TracksMenu {
        objectName: "tracksMenu"
        anchors { right: parent.right; rightMargin: 24; bottom: parent.bottom; bottomMargin: 76 }
        visible: player.menu === "tracks"
        tracks: session.tracks
        room: player.height - 92
        onDone: player.menu = ""
        onVisibleChanged: style = false
    }

    SettingsMenu {
        id: settingsMenu
        objectName: "settingsMenu"
        anchors { right: parent.right; rightMargin: 24; bottom: parent.bottom; bottomMargin: 76 }
        visible: player.menu === "settings"
        mpv: player.mpv
        playback: session
        copies: choice
        room: player.height - 92
        onDone: player.menu = ""
        onTracks: player.toggleMenu("tracks")
        onPickCopy: index => player.pickCopy(index)
        onVisibleChanged: page = ""
    }

    DownloadPanel {
        id: downloadPanel
        objectName: "downloadPanel"
        anchors { right: parent.right; rightMargin: 24; bottom: parent.bottom; bottomMargin: 76 }
        visible: player.menu === "download"
        playback: session
        source: {
            const at = session.playingCopy(choice.sources)
            const s = at >= 0 ? choice.sources[at] : null
            return s ? [s.release?.resolution ?? "", Words.sourceTitle(s)].filter(p => p).join(" · ") : ""
        }
        onOpenSource: {
            player.menu = "settings"
            settingsMenu.page = "source"
        }
        onStorage: player.storage()
    }

    EpisodesPanel {
        objectName: "episodesPanel"
        anchors { right: parent.right; rightMargin: 24; top: parent.top; topMargin: 24 }
        visible: player.menu === "episodes"
        playback: session
        room: player.height - 24 - 76
        onPlay: episode => {
            player.menu = ""
            if (player.trailer)
                session.playTrailer(episode.number - 1)
            else
                session.next.play(episode)
        }
    }

    component PlayerButton: IconButton {
        implicitWidth: 40
        implicitHeight: 40
        glyphSize: 24
        tone: "white"
        // The keyboard stays with the film.
        focusPolicy: Qt.NoFocus
    }
}
