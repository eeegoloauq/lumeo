pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import Lumeo
import "format.js" as Format

// Everything about one title on one page, a film and a series alike. Play
// and its copies belong to whatever Play would start, not to the title.
ShellPage {
    id: page

    // The catalogue's row the page was opened from.
    required property var item
    // Play was pressed on the way here: the first list of copies starts.
    property bool play
    // The episode to open on, {season, episode}, in place of where watching
    // goes on: a line of the history, a new episode.
    property var at: null

    // Play started this download.
    signal watch(string downloadId, string name)
    // The trailer to play, as Player.trailer.
    signal trailer(var trailer, string name)
    // The way to add a source addon, which none ships with.
    signal addSource()

    readonly property var shown: about.status === Title.Ready ? about.item : page.item
    readonly property var episodes: about.item.episodes ?? []
    readonly property bool series: episodes.length > 0
    // Regular seasons go in the dropdown; specials (season 0) sit in their
    // own strip below when regular seasons exist.
    readonly property var regularSeasons: [...new Set(episodes.map(e => e.season))].filter(s => s > 0).sort((a, b) => a - b)
    readonly property var specials: episodes.filter(e => e.season === 0)
    readonly property bool hasSeparateSpecials: regularSeasons.length > 0 && specials.length > 0
    readonly property var seasons: regularSeasons.length > 0 ? regularSeasons : (specials.length > 0 ? [0] : [])
    // The season shown, once one is picked from the dropdown; until then the
    // page opens where watching goes on.
    property int seasonPicked: -1
    // An episode clicked directly in the strip, started via cardChoice without
    // re-pointing the hero's Play button or its badges.
    property var cardEpisode: null
    // Card index to focus once a season switch rebuilds the strip delegates.
    property int pendingFocus: -1
    readonly property var resumed: {
        const at = page.at ?? about.opening
        return episodes.find(e => e.season === at.season && e.number === at.episode) ?? null
    }
    readonly property int season: seasonPicked >= 0 ? seasonPicked
                                : (resumed && (resumed.season > 0 || !hasSeparateSpecials) ? resumed.season : seasons[0] ?? 0)
    readonly property var inSeason: episodes.filter(e => e.season === season)
    // The one episode the hero plays and lists badges/copies for: where
    // watching goes on, else the first aired episode.
    readonly property var current: {
        if (!series)
            return null
        return page.resumed ?? episodes.find(e => !upcoming(e)) ?? episodes[0] ?? null
    }
    readonly property string castLine: {
        const names = (page.shown.cast ?? []).slice(0, 3)
        return names.length > 0 ? qsTrId("itemStarring").arg(names.join(", ")) : ""
    }

    // The trailers the metadata names, in its order, which mpv plays through
    // yt-dlp, less those found not to play here: YouTube keeps some to a few
    // countries. The banner plays the first.
    readonly property var trailerUrls: (MpvFacts.ytdl ? about.item.trailers ?? [] : [])
                                       .filter(url => !unplayable.includes(url))
    property var unplayable: []
    // How long the page is up before the trailer plays in its banner; a test
    // shortens it.
    property int previewDelay: 3000

    readonly property string playText: {
        const s = current?.season, e = current?.number
        if (resume)
            return series ? qsTrId("playerResumeEpisode").arg(s).arg(e) : qsTrId("playerResume")
        return series ? qsTrId("playerPlayEpisode").arg(s).arg(e) : qsTrId("commonPlay")
    }

    readonly property var watched: entryOf(current)
    // Far enough in to go on from, and not at the end.
    readonly property bool resume: !!watched && watched.position > 10 && watched.duration > watched.position

    function upcoming(episode) {
        return !!episode.released && new Date(episode.released) > new Date()
    }

    function same(a, b) {
        return !!a && !!b && a.season === b.season && a.number === b.number
    }

    readonly property var progressByKey: {
        const map = {}
        for (const e of about.progress.entries ?? [])
            map[e.season + "/" + e.episode] = e
        return map
    }

    function entryOf(episode) {
        if (!episode)
            return undefined
        return progressByKey[(episode.season ?? 0) + "/" + (episode.number ?? 0)]
    }

    // The trailers in the player, as Player.trailer, [start] seconds into the
    // first.
    function playTrailers(start) {
        page.trailer({
            urls: page.trailerUrls,
            poster: page.shown.poster,
            start: start,
            play: copies.playable ? page.playText : "",
            played: () => page.playEpisode(page.current),
            failed: url => page.unplayable = [...page.unplayable, url],
        }, page.shown.title)
    }

    // Plays [episode] now: the hero's episode uses the listed copies (and
    // honours "Ask every time"); another card starts directly via cardChoice.
    function playEpisode(episode) {
        if (!episode || same(episode, page.current)) {
            if (Preferences.current.askCopy && copies.sources.length > 0) {
                drawer.asking = true
                drawer.open()
                return
            }
            copies.start()
            return
        }
        page.cardEpisode = episode
    }

    // The keyboard onto card [index] of the season shown, or past either end
    // into the next season; the dropdown is the mouse's way between seasons.
    // Specials are not part of the run.
    function step(index, by) {
        const to = index + by
        if (to >= 0 && to < inSeason.length) {
            focusCard(to)
            return
        }
        const runs = seasons.filter(s => s > 0)
        const at = runs.indexOf(season)
        if (at < 0 || at + by < 0 || at + by >= runs.length)
            return
        page.pendingFocus = by > 0 ? 0 : -1
        page.seasonPicked = runs[at + by]
        if (by < 0)
            page.pendingFocus = inSeason.length - 1
    }

    function focusCard(index) {
        strip.positionViewAtIndex(index, ListView.Contain)
        strip.itemAtIndex(index)?.forceActiveFocus(Qt.TabFocusReason)
    }

    function playName(episode) {
        if (!episode)
            return shown.title
        return qsTrId("itemPlaybackTitle").arg(shown.title)
            .arg(Words.padded(episode.season)).arg(Words.padded(episode.number))
    }

    scrolled: view.contentY > 12

    // Back from the player, or from a page over this one: once something was
    // watched, the page opens where watching now goes on.
    onVisibleChanged: if (visible) about.refreshProgress()

    // Changed from a menu, on this page or over another.
    Connections {
        target: TitleActions
        function onChanged(itemId) { if (itemId === page.item.id) about.refreshProgress() }
    }

    Title {
        id: about
        itemId: page.item.id
        onMoved: {
            page.at = null
            page.seasonPicked = -1
            page.cardEpisode = null
        }
    }

    Mine {
        id: mine
        itemId: page.item.id
        onRefused: what => {
            const said = {
                add: qsTrId("libraryCouldNotAdd"),
                remove: qsTrId("libraryCouldNotRemove"),
                rate: qsTrId("libraryRatingNotSaved"),
                clear: qsTrId("libraryRatingNotRemoved"),
            }[what]
            refusal.parent = what === "add" || what === "remove" ? listButton : ratingButton
            refusal.show(said, 3000)
        }
    }

    // What the core refused, over the button that asked.
    ToolTip { id: refusal }

    SourceChoice {
        id: copies
        // Named once the title is here: a series' first list is for its
        // episode, not for the title as a whole.
        itemId: about.status === Title.Ready ? page.item.id : ""
        season: page.current?.season ?? 0
        episode: page.current?.number ?? 0
        released: page.current?.released ?? ""
        startWhenReady: page.play
        onStarted: id => page.watch(id, page.playName(page.current))
    }

    // Plays an episode card other than the hero's current episode without
    // re-pointing the hero's Play button, badges or copy line.
    SourceChoice {
        id: cardChoice
        itemId: page.cardEpisode ? page.item.id : ""
        season: page.cardEpisode?.season ?? 0
        episode: page.cardEpisode?.number ?? 0
        released: page.cardEpisode?.released ?? ""
        startWhenReady: !!page.cardEpisode
        onStarted: id => {
            const ep = page.cardEpisode
            page.cardEpisode = null
            page.watch(id, page.playName(ep))
        }
        onChanged: {
            if (page.cardEpisode && !loading && !starting && picked < 0 && (listed || errorStatus >= 0))
                page.cardEpisode = null
        }
    }

    SourcesDrawer {
        id: drawer
        objectName: "sourcesDrawer"
        choice: copies
        episodes: page.episodes
        onAddSource: page.addSource()
    }

    Loading {
        anchors.centerIn: parent
        waiting: about.status === Title.Loading
    }

    Trouble {
        anchors.centerIn: parent
        visible: about.status === Title.Failed
        title: qsTrId("itemLoadFailed")
        hint: qsTrId("itemLoadFailedHint")
        detail: about.error
        action: qsTrId("commonTryAgain")
        onActed: about.load()
    }

    Flickable {
        id: view
        objectName: "titleView"
        anchors.fill: parent
        visible: about.status === Title.Ready
        contentHeight: banner.height + (page.series ? block.height : 0)
        boundsBehavior: Flickable.StopAtBounds

        // Derived from the season header row so a series leaves Season 1
        // cleanly visible at the bottom edge with no false floor, while
        // films fill the window.
        readonly property real reveal: page.series ? seasonHeader.height : 0

        Item {
            id: banner
            width: view.width
            // Full window for films; window less the season header row for
            // series, with a floor and room for the hero copy.
            height: Math.max(Theme.whole(Math.max(420, view.height - view.reveal), Screen.devicePixelRatio),
                             Theme.whole(words.implicitHeight + 90 + 26, Screen.devicePixelRatio))

            Banner {
                anchors.fill: parent
                url: page.shown.background ?? ""
                // Under another page; under the player it stays, for the
                // way back from the film.
                held: page.StackView.status !== StackView.Inactive
                playing: !!bannerPreview.video && bannerPreview.video.hasPicture && !bannerPreview.video.ended

                // The trailer in place of the backdrop, muted, a moment after
                // the page is up. Once it has ended or the page was left it
                // stays gone: back from a film, the page is for what is next.
                Item {
                    id: bannerPreview
                    property bool over: false
                    property MpvItem video: null
                    readonly property bool active: LocalSettings.trailerPreviews && page.trailerUrls.length > 0
                                                   && page.visible && previewDue.done && !over
                    anchors.fill: parent

                    function retire() {
                        if (!video)
                            return
                        const old = video
                        video = null
                        old.retire()
                    }

                    onActiveChanged: {
                        if (active) {
                            if (!video)
                                video = previewComponent.createObject(bannerPreview) as MpvItem
                        } else {
                            if (previewDue.done)
                                over = true
                            retire()
                        }
                    }
                    Component.onDestruction: retire()

                    Component {
                        id: previewComponent

                        MpvItem {
                            objectName: "trailerPreview"
                            property string url
                            anchors.fill: parent
                            preview: true
                            keepsLog: false
                            opacity: hasPicture && !ended ? 1 : 0
                            Behavior on opacity { NumberAnimation { duration: 600 } }
                            // Filling the banner would leave an upright one a sliver.
                            onAspectChanged: if (aspect > 0 && aspect < 1) setFit(0)
                            // Pause while scrolled down, flicking episodes, or minimised.
                            readonly property bool away: view.contentY > banner.height / 2
                                                         || strip.moving
                                                         || !page.visible
                                                         || page.Window.visibility === Window.Minimized
                            onAwayChanged: set("pause", away)
                            // Faded out at its end, then gone.
                            onOpacityChanged: if (opacity === 0 && ended) bannerPreview.over = true
                            // One that would not open gives way to the next; one that
                            // broke off after playing is only over. Keep the last link
                            // in the menu so a manual click can report why yt-dlp failed.
                            onLoadFailed: {
                                if (hasPicture) {
                                    bannerPreview.over = true
                                    return
                                }
                                if (page.trailerUrls.length > 1) {
                                    page.unplayable = [...page.unplayable, url]
                                    open(url = page.trailerUrls[0])
                                } else {
                                    bannerPreview.over = true
                                }
                            }
                            Component.onCompleted: {
                                if (!LocalSettings.hardwareDecoding)
                                    set("hwdec", "no")
                                set("mute", true)
                                set("volume", LocalSettings.volume)
                                // Asked no taller than it fills the banner: a muted
                                // background starts slower and costs the network
                                // more at 4K, for nothing it shows.
                                const fill = Math.max(bannerPreview.width * 9 / 16, bannerPreview.height)
                                             * Screen.devicePixelRatio
                                set("ytdl-format", MpvFacts.trailerFormat(Math.ceil(fill)))
                                // Filling the banner as its artwork does, cut at the edges.
                                // Bias framing toward the top so faces stay in view without
                                // pinning letterboxed trailers flush against a black bar.
                                set("video-align-y", -0.5)
                                setFit(1)
                                open(url = page.trailerUrls[0])
                            }
                        }
                    }
                }
                Timer {
                    id: previewDue
                    property bool done: false
                    interval: page.previewDelay
                    running: about.status === Title.Ready && page.visible && !done
                    onTriggered: done = true
                }
            }
            // Its sound while it plays, and the player going on from here.
            // Top-right under the floating bar so the cast line stays clear.
            Row {
                readonly property MpvItem trailerClip: bannerPreview.video
                anchors { right: parent.right; top: parent.top; topMargin: 90; rightMargin: Tokens.gutter }
                spacing: 8
                visible: !!trailerClip && trailerClip.hasPicture && !trailerClip.ended

                TintButton {
                    objectName: "trailerSound"
                    filled: true
                    glyph: parent.trailerClip?.muted ?? true ? "volume_off" : "volume_up"
                    tip: parent.trailerClip?.muted ?? true ? qsTrId("itemTrailerSoundOn") : qsTrId("itemTrailerSoundOff")
                    onClicked: parent.trailerClip.set("mute", !parent.trailerClip.muted)
                }
                TintButton {
                    objectName: "trailerFullscreen"
                    filled: true
                    glyph: "fullscreen"
                    tip: qsTrId("playerFullscreen")
                    onClicked: page.playTrailers(parent.trailerClip.position)
                }
            }

            Column {
                id: words
                x: Tokens.gutter
                width: Math.max(0, parent.width - 2 * Tokens.gutter - (castText.visible ? castText.width + 32 : 0))
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 26

                Heading {
                    id: heading
                    width: parent.width
                    item: page.shown
                    overviewWidth: 560
                    overviewLines: 2
                    overviewGap: 14
                    expandable: true
                    facts: {
                        const seasons = new Set(page.episodes.map(e => e.season).filter(s => s > 0))
                        return [Format.years(page.shown),
                                seasons.size ? qsTrId("itemSeasonCount", seasons.size) : "",
                                page.shown.runtime,
                                (page.shown.genres ?? []).slice(0, 3).join(" / ")]
                    }
                    badges: copies.picked >= 0 ? Words.qualityBadges(copies.sources[copies.picked]) : []
                    reserveBadges: true
                }
                Item { width: 1; height: 24 }
                Row {
                    spacing: 16

                    PlayButton {
                        objectName: "titlePlay"
                        enabled: copies.playable
                        text: page.playText
                        progress: page.resume ? page.watched.position / page.watched.duration : -1
                        remaining: page.resume ? Words.minutes(page.watched.duration - page.watched.position) : ""
                        onClicked: page.playEpisode(page.current)
                    }
                    // A film's copy Play would start, fetched without
                    // playing; once all of it is here the button goes, and
                    // the line under Play says On disk.
                    DownloadButton {
                        objectName: "filmDownload"
                        readonly property var mark: filmMark.mark
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !page.series && !mark?.done
                        fraction: copies.starting ? 0 : mark?.fraction ?? -1
                        enabled: copies.picked >= 0 && !running
                        tip: running ? qsTrId("itemDownloadingPercent").arg(Math.floor(fraction * 100))
                                     : qsTrId("commonDownload")
                        onClicked: copies.download()

                        DownloadMark { id: filmMark; key: page.item.id }
                    }
                    // What the viewer keeps and thinks of the title: quiet
                    // marks beside the one action, not second ones; ⋯ has
                    // the rest of the title's menu.
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8

                        TintButton {
                            id: listButton
                            objectName: "listButton"
                            enabled: mine.known
                            glyph: mine.inList ? "bookmark_filled" : "bookmark"
                            tip: mine.inList ? qsTrId("libraryRemoveFromList") : qsTrId("libraryAddToList")
                            onClicked: mine.toggle()
                        }
                        RatingButton {
                            id: ratingButton
                            objectName: "ratingButton"
                            enabled: mine.known
                            score: mine.score
                            onRated: score => mine.rate(score)
                            onCleared: mine.clear()
                        }
                        TintButton {
                            id: moreButton
                            objectName: "titleMore"
                            glyph: "more_horiz"
                            tip: qsTrId("itemMore")
                            onClicked: TitleActions.ask({
                                item: page.item, page: "title", source: moreButton, x: 0, y: moreButton.height + 6,
                                trailer: page.trailerUrls.length > 0 ? () => page.playTrailers(0) : null,
                            })
                        }
                    }
                }
                Item { width: 1; height: 8 }
                PlayLine {
                    width: parent.width
                    choice: copies
                    onAddSource: page.addSource()
                    onChoose: drawer.open()
                }
            }

            // Quiet plain-text cast summary at bottom-right; portraits wait on TMDB.
            Text {
                id: castText
                objectName: "castLine"
                anchors { right: parent.right; bottom: parent.bottom; rightMargin: Tokens.gutter; bottomMargin: 26 }
                width: Math.min(420, Math.round(banner.width * 0.34))
                visible: page.castLine !== "" && banner.width >= 960
                text: page.castLine
                color: Tokens.dim
                font.family: Tokens.fontSans
                font.pixelSize: Tokens.textData
                lineHeightMode: Text.FixedHeight
                lineHeight: Tokens.textData * 1.4
                horizontalAlignment: Text.AlignRight
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
        }

        Column {
            id: block
            y: banner.height
            // Why the season's download stopped, until the next try.
            property string trouble

            Connections {
                target: about
                function onSeasonFailed(reason) { block.trouble = qsTrId("itemSeasonStartFailed").arg(reason) }
            }
            width: view.width
            visible: page.series

            // Compact season dropdown above the strip; right-click and Menu
            // still open the season's actions.
            Item {
                id: seasonHeader
                x: Tokens.gutter
                width: parent.width - 2 * Tokens.gutter
                height: 54

                AbstractButton {
                    id: seasonButton
                    objectName: "seasonButton"
                    anchors.verticalCenter: parent.verticalCenter
                    enabled: page.seasons.length > 1
                    implicitHeight: 36
                    implicitWidth: seasonRow.implicitWidth + 16
                    focusPolicy: Qt.TabFocus
                    hoverEnabled: true
                    onClicked: {
                        const winH = seasonButton.Window.window ? seasonButton.Window.window.height : 900
                        const below = winH - seasonButton.mapToItem(null, 0, seasonButton.height).y
                        const menuH = page.seasons.length * 36 + 12
                        seasonMenu.y = below < menuH + 12 ? -menuH - 6 : seasonButton.height + 6
                        seasonMenu.open()
                    }
                    HoverHandler { cursorShape: seasonButton.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }

                    // The title menu about the season: marked up to its last
                    // aired episode, or downloaded.
                    function menu(at) {
                        const out = page.episodes.filter(e => e.season === page.season && !page.upcoming(e))
                        TitleActions.ask({
                            item: page.item, season: page.season, page: "title", source: seasonButton, x: at.x, y: at.y,
                            aired: out.length > 0 ? Math.max(...out.map(e => e.number)) : 0,
                            download: () => {
                                block.trouble = ""
                                about.downloadSeason(out)
                            },
                        })
                    }
                    TapHandler { acceptedButtons: Qt.RightButton; onTapped: point => seasonButton.menu(point.position) }
                    Keys.onMenuPressed: menu(Qt.point(width / 2, height / 2))
                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier) {
                            menu(Qt.point(width / 2, height / 2))
                            event.accepted = true
                        }
                    }

                    background: Rectangle {
                        radius: Tokens.radiusControl
                        color: seasonButton.enabled && (seasonButton.hovered || seasonMenu.opened)
                               ? Tokens.hover : "transparent"
                        border.width: seasonButton.visualFocus ? 2 : 0
                        border.color: Theme.accent
                    }
                    contentItem: Row {
                        id: seasonRow
                        x: 8
                        spacing: 4
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: page.season === 0 ? qsTrId("itemSpecials")
                                                    : qsTrId("itemSeason").arg(page.season)
                            color: Tokens.text
                            font.family: Tokens.fontSans
                            font.pixelSize: Tokens.textShelf
                            font.weight: Font.DemiBold
                        }
                        Glyph {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: page.seasons.length > 1
                            glyph: "expand_more"
                            size: 20
                            color: Tokens.dim
                        }
                    }

                    Menu {
                        id: seasonMenu
                        objectName: "seasonMenu"
                        y: seasonButton.height + 6
                        padding: 6
                        background: Rectangle {
                            implicitWidth: 180
                            radius: Tokens.radiusFloating
                            color: Qt.alpha(Tokens.floating, 0.97)
                            border.color: Tokens.rim
                        }

                        Repeater {
                            model: page.seasons
                            delegate: MenuItem {
                                id: seasonOption
                                required property int modelData
                                objectName: "season-" + modelData
                                implicitHeight: 36
                                leftPadding: 10
                                rightPadding: 12
                                onTriggered: page.seasonPicked = modelData

                                background: Rectangle {
                                    radius: Tokens.radiusControl
                                    color: seasonOption.highlighted ? Tokens.hover : "transparent"
                                }
                                contentItem: Row {
                                    spacing: 8
                                    Glyph {
                                        anchors.verticalCenter: parent.verticalCenter
                                        glyph: "check"
                                        size: 16
                                        color: Tokens.text
                                        opacity: seasonOption.modelData === page.season ? 1 : 0
                                    }
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: seasonOption.modelData === 0 ? qsTrId("itemSpecials")
                                                                           : qsTrId("itemSeason").arg(seasonOption.modelData)
                                        color: Tokens.text
                                        font.family: Tokens.fontSans
                                        font.pixelSize: Tokens.textCard
                                        font.weight: seasonOption.modelData === page.season ? Font.DemiBold : Font.Normal
                                    }
                                }
                            }
                        }
                    }
                }

                // Every released episode of the season, each the copy Play
                // would start for it.
                DownloadButton {
                    id: seasonDownload
                    objectName: "seasonDownload"
                    readonly property var out: page.inSeason.filter(e => !page.upcoming(e))
                    // This season's downloads by episode, failed ones aside.
                    readonly property var rows: {
                        const rows = {}
                        for (const d of Downloads.all)
                            if (d.itemId === page.item.id && d.season === page.season && d.state !== "failed")
                                rows[d.episode] = d
                        return rows
                    }
                    readonly property int have: out.filter(e => rows[e.number]?.state === "done").length
                    readonly property bool queued: about.queueing
                                                   || Object.values(rows).some(d => d.state === "active")
                    readonly property string name: page.season === 0 ? qsTrId("itemSpecialsDownload")
                                                                     : qsTrId("itemSeasonDownload").arg(page.season)
                    readonly property string named: page.season === 0 ? qsTrId("itemSpecials")
                                                                      : qsTrId("itemSeason").arg(page.season)

                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    visible: out.length > 0
                    done: have === out.length
                    fraction: !queued ? -1 : out.map(e => {
                        const d = rows[e.number]
                        if (!d)
                            return 0
                        if (d.state === "done")
                            return 1
                        return d.progress?.total > 0 ? d.progress.completed / d.progress.total : 0
                    }).reduce((a, b) => a + b, 0) / out.length
                    tip: done ? qsTrId("itemDownloadOnDisk").arg(named)
                       : queued ? qsTrId("itemDownloadProgress").arg(named).arg(have).arg(out.length)
                       : have > 0 ? qsTrId("itemDownloadRest").arg(name)
                       : qsTrId("itemDownloadNamed").arg(name)
                    onClicked: {
                        block.trouble = ""
                        about.downloadSeason(out)
                    }
                }
            }

            Text {
                x: Tokens.gutter
                width: parent.width - 2 * Tokens.gutter
                visible: block.trouble !== ""
                bottomPadding: 8
                text: block.trouble
                color: Tokens.warn
                font.family: Tokens.fontSans
                font.pixelSize: Tokens.textData
                wrapMode: Text.Wrap
            }

            Strip {
                id: strip
                objectName: "episodes"
                width: parent.width
                height: Math.round(300 * 9 / 16) + 4
                topMargin: 2
                spacing: 14
                model: page.inSeason
                // At the current episode (or the card crossed into from the
                // previous/next season) once the season's delegates exist.
                onModelChanged: Qt.callLater(() => {
                    const wantFocus = page.pendingFocus >= 0
                    const at = wantFocus ? page.pendingFocus
                                         : page.inSeason.findIndex(e => page.same(e, page.current))
                    const target = Math.max(0, Math.min(page.inSeason.length - 1, at))
                    page.pendingFocus = -1
                    place(target)
                    if (wantFocus || page.Window.activeFocusItem === page)
                        itemAtIndex(target)?.forceActiveFocus(Qt.TabFocusReason)
                })

                delegate: EpisodeCard {
                    id: card
                    required property int index
                    required property var modelData
                    readonly property var entry: page.entryOf(card.modelData)

                    episode: card.modelData
                    current: page.same(card.modelData, page.current)
                    runtime: page.shown.runtime ?? ""
                    // One stop for Tab: the current card, else the first.
                    focusPolicy: current || (card.index === 0 && page.current?.season !== page.season)
                                 ? Qt.TabFocus : Qt.NoFocus
                    stills: Preferences.current.episodeArtwork ?? "show"
                    watched: card.entry?.watched ?? false
                    bar: card.entry?.position > 0 && card.entry.duration > 0 ? card.entry.position / card.entry.duration : 0
                    markKey: page.item.id + "/" + card.modelData.season + "/" + card.modelData.number
                    frame: EpisodeFrames.revision >= 0 ? EpisodeFrames.of(markKey) : ""
                    // With no provider to ask, only what is on disk plays.
                    unreachable: copies.unreachable && !card.onDisk
                    ListView.onPooled: focus = false
                    onPlayed: page.playEpisode(card.modelData)
                    onMenu: at => TitleActions.ask({
                        item: page.item, episode: card.modelData, page: "title", source: card, x: at.x, y: at.y,
                        play: () => page.playEpisode(card.modelData),
                    })
                    onStep: by => page.step(card.index, by)
                }
            }
            Item { width: 1; height: 24 }

            // Specials sit in their own strip below regular seasons so they
            // stay discoverable without cluttering the season dropdown.
            Column {
                id: specialsBlock
                objectName: "specialsBlock"
                width: parent.width
                visible: page.hasSeparateSpecials

                Item {
                    x: Tokens.gutter
                    width: parent.width - 2 * Tokens.gutter
                    height: 54

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTrId("itemSpecials")
                        color: Tokens.text
                        font.family: Tokens.fontSans
                        font.pixelSize: Tokens.textShelf
                        font.weight: Font.DemiBold
                    }

                    DownloadButton {
                        objectName: "specialsDownload"
                        readonly property var out: page.specials.filter(e => !page.upcoming(e))
                        readonly property var rows: {
                            const rows = {}
                            for (const d of Downloads.all)
                                if (d.itemId === page.item.id && d.season === 0 && d.state !== "failed")
                                    rows[d.episode] = d
                            return rows
                        }
                        readonly property int have: out.filter(e => rows[e.number]?.state === "done").length
                        readonly property bool queued: about.queueing
                                                       || Object.values(rows).some(d => d.state === "active")
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        visible: out.length > 0
                        done: have === out.length
                        fraction: !queued ? -1 : out.map(e => {
                            const d = rows[e.number]
                            if (!d)
                                return 0
                            if (d.state === "done")
                                return 1
                            return d.progress?.total > 0 ? d.progress.completed / d.progress.total : 0
                        }).reduce((a, b) => a + b, 0) / out.length
                        tip: done ? qsTrId("itemDownloadOnDisk").arg(qsTrId("itemSpecials"))
                           : queued ? qsTrId("itemDownloadProgress").arg(qsTrId("itemSpecials")).arg(have).arg(out.length)
                           : have > 0 ? qsTrId("itemDownloadRest").arg(qsTrId("itemSpecialsDownload"))
                           : qsTrId("itemDownloadNamed").arg(qsTrId("itemSpecialsDownload"))
                        onClicked: {
                            block.trouble = ""
                            about.downloadSeason(out)
                        }
                    }
                }

                Strip {
                    id: specialsStrip
                    objectName: "specials"
                    width: parent.width
                    height: Math.round(300 * 9 / 16) + 4
                    topMargin: 2
                    spacing: 14
                    model: page.hasSeparateSpecials ? page.specials : []

                    delegate: EpisodeCard {
                        id: specialCard
                        required property int index
                        required property var modelData
                        readonly property var entry: page.entryOf(specialCard.modelData)

                        episode: specialCard.modelData
                        current: page.same(specialCard.modelData, page.current)
                        runtime: page.shown.runtime ?? ""
                        focusPolicy: specialCard.index === 0 ? Qt.TabFocus : Qt.NoFocus
                        stills: Preferences.current.episodeArtwork ?? "show"
                        watched: specialCard.entry?.watched ?? false
                        bar: specialCard.entry?.position > 0 && specialCard.entry.duration > 0
                             ? specialCard.entry.position / specialCard.entry.duration : 0
                        markKey: page.item.id + "/0/" + specialCard.modelData.number
                        frame: EpisodeFrames.revision >= 0 ? EpisodeFrames.of(markKey) : ""
                        unreachable: copies.unreachable && !specialCard.onDisk
                        ListView.onPooled: focus = false
                        onPlayed: page.playEpisode(specialCard.modelData)
                        onMenu: at => TitleActions.ask({
                            item: page.item, episode: specialCard.modelData, page: "title",
                            source: specialCard, x: at.x, y: at.y,
                            play: () => page.playEpisode(specialCard.modelData),
                        })
                        onStep: by => {
                            const to = specialCard.index + by
                            if (to >= 0 && to < page.specials.length) {
                                specialsStrip.positionViewAtIndex(to, ListView.Contain)
                                specialsStrip.itemAtIndex(to)?.forceActiveFocus(Qt.TabFocusReason)
                            }
                        }
                    }
                }
                Item { width: 1; height: 24 }
            }
        }
    }

    WheelScroll { flickable: view }
}
