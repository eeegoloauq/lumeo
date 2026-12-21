# The interface

## The client's look: dark, poster-first, one accent, one signature

The interface is translated; the data in it is not. Our labels come from
`desktop/i18n/*.ts` through Qt's translations, by id, while titles, genres, runtimes and
descriptions stay as Cinemeta sends them, in English. It was English-only at
first on the argument that a half-translated screen reads worse than one
language, but that made every viewer read English menus to spare them English
descriptions they get anyway. A translation table of our own for genre names
was tried and removed: it goes stale the moment the provider adds one.
Localised data waits on a provider that has it (TMDB, roadmap).

The language follows the desktop's; one with no translation gets English.
Settings → General lists every translation shipped by its own name, and a
choice applies at once, no restart. It is kept in `client.json`, not the core:
the first frame needs it, before the core could answer.

Dark and poster-led is the genre's convention and it is followed on purpose —
this is a place where people watch films, and fighting that costs recognition
for nothing. The choices that are ours: the ground is black, and there is
exactly one accent. It is white unless the viewer picks amber, red, violet,
blue or teal under Settings → Appearance (the core's `accent` preference), because white
is what the player's own bar already is and a second colour next to it read as
a theme. Controls read it as `Theme.accent`, never as a constant.
Waiting is a spinner held back 300 ms, not a line of our own: a
local core usually answers before anything would have flashed. A line that
says what is being waited for, such as the sources under Play, is held back
the same way and keeps what it said before until then.

The ground was blue-black for most of the project's life, on the reasoning
that posters are warm and a cool ground makes them ring. What that produced
was a page reading as "the dark blue theme" rather than as absence, and a
worse second-order problem: with the ground at #0B0E14 and the first surface
at #141926, a panel was three per cent lighter than the page it sat on, which
is invisible. Every panel therefore ended up with a grey outline round it to
be seen at all — and an outline is the weakest surface there is, a rectangle
drawn with a thread. The border was the symptom; the palette was the cause.

So: black, and lightness does the lifting, because on black a shadow has
nothing to darken into. Four rungs — page, a row under the pointer, a chosen
row or a pill, a floating panel — with real distance between them, and the
blue moved off the ground onto the things standing on it, so a raised surface
stays cool and never reads as dirty grey. A visible outline is left to one
thing, a ghost button; a floating panel is edged with white at seven per cent
instead, which reads as the surface catching the light rather than as a line
drawn round it. Rows of one list are separated by a divider at half that
weight, and nothing surrounds them.

Two radii, plus one exception: six for anything pressed or lying on the page,
fourteen for anything floating above it — on black a rounded edge is what says
"on top of", where a square one reads as cut out of the page — and two for
artwork, which is a printed object whose corners are not ours to round. The
numbers 3, 4, 8 and 10 were all in use at once before this, one per call site,
and the seam between two of them is visible to somebody who cannot say why.

The ground stays black all the way down. An ambient wash — one colour taken
out of the artwork and laid under the whole page at a tenth of its strength —
was tried and taken out: under the banner it
read as a dirty tint on a page that had been black a moment before, not as the
film's colour. The banner is finished by its own scrim instead, and a film's
banner is the whole window, so there is no page under the picture for a line
to be drawn on; its copies open in a drawer over it.

How much of a title physically exists on your disk is a number only Lumeo can
show: a stream has nothing to fill, and a library built from files you already
have is always full. It was a fill bar under every poster until watching got a
bar of its own, and two white bars on one poster read as two timelines. So the
one bar along a picture's bottom edge is how far the viewer is, the player's
timeline in small, and what is on disk is a corner mark: the download glyph
when all of it is here, a filling ring while it arrives.

A title seen to the end (a film watched, a series caught up with, specials
aside) has an eye in that corner, in one pill with the on-disk mark when
both apply (`StatusMark`), so a picture never carries two badges. Both are
white; the accent stays the arriving ring's. Every poster has it, on Home,
in search and in My list, and so does an episode's card. A full bar said the
same and read as a timeline at its end, and a finished title was otherwise
the same poster as one never opened. Nothing is hidden from a shelf for
being seen: a shelf is the catalogue's, and the eye is enough to pass it
over. Which titles are finished is asked of the core in one request
(`/api/v1/finished`) when the window comes back and after a mark.

Type does two jobs. Plex Sans speaks, titles included: a title set in a display
face reads as decoration next to the real title cards the artwork carries, and
the artwork is the title whenever the provider drew one. Secondary lines —
year, size, speed, peers, quality — are Plex Sans too, smaller and dimmer.
They were Plex Mono, to make parsed values look parsed; small grey monospace
read as a terminal and made every panel look cheaper, and the reason for it
does not hold: Plex Sans draws all ten digits one width, so a changing number
does not jitter. Monospace is left to strings someone might copy into a terminal: the
download folder, the core's address, an addon URL, commands, codec names; it
is the system's monospace, which is the terminal's, not a face we ship.
Unbounded survives on one word, the wordmark.

Title artwork is measured before it is trusted. A logo is usually white
lettering on transparency, but some titles ship one drawn dark for a light
poster, and on our ground it disappears completely. So the mark's mean
luminance over its opaque pixels decides: below 0.18 it is filled white — the
shape is the design, only the ink changes — and anything above keeps its
colours. The line sits far below the dark-but-coloured case (a measured 0.28)
on purpose, because repainting one of those would be the worse bug.
Until the measured logo is there, the title is its text in the logo's box:
not at once, since a logo close at hand would flash the text first, but
after 400 ms, the logo cross-fading in over it when it comes and the text
staying when it never does. A blank space held for the logo was what a
viewer on a slow line read as the title for longer than the page.

Sizes are fixed, not scaled from the window. A wider screen should hand the
viewer more posters and more air, not larger letters — text that grows with the
window turns a desktop app into a television. The scale itself is hand-picked
rather than modular (12 / 14 / 15 / 16 / 18 / 52): every role here is pinned to
something physical — the width of a poster, the height of a control, the space
a hero leaves — and a ratio would fight all three.

The banner's height is derived, not chosen. A share of the window — it was
62% for an afternoon — is a number that happens to look right on the screen it
was picked on, and the promise this page makes is not about a share: on Home,
opening the app lands you on something to choose from rather than on a poster
and a scrollbar, so the banner is what the screen has left over above one
entire shelf, label and posters. Every number in that block is asked of the
item that draws it, so changing the shelf moves the banner and nothing has to
be re-tuned. On a film or series page, the unified Play button already sits
inside the hero and most visits press it directly, so the hero fills the
window: the full height for a film, and the window less the season header row
for a series, leaving `Season 1 ⌄` cleanly in view at the bottom edge so the
page never presents a false floor while keeping the banner large and
consistent with a film's. Scrolling down reveals the episode strip.

Two numbers stay chosen for Home, because they cannot be derived from anything:
a floor, below which a banner stops being a picture, and a ceiling, above which
the page it heads becomes a screen with nothing on it to pick. A film or series
page keeps the floor alone. Every hero in every design system has both bounds;
what it should not have is a percentage somebody liked.

On top of the artwork, the scrim stays as light as arbitrary artwork allows.
Curated catalogues can drop the wash almost entirely because their hero frames
are chosen with dark lower corners; Cinemeta and Metahub return bright skies,
busy posters, and white backgrounds, so white type and logos still need a soft
fall along the bottom edge and under the bar. It does not need a heavy dark slab
across half the frame or a dim down the right side: the scrim stays at its light
baseline on dark and mid-tone frames and only lifts the eased left-side wash
behind the logo and overview when the decoded backdrop measures bright in that
copy zone (`ArtworkTone`). While a trailer preview plays in place of the still
backdrop, the extra boost eases back to the light baseline so dark trailers are
not dimmed by a white poster. The heading stays without an offscreen shadow
layer over the copy.

Both are for the picture; what is written on it sets its own minimum. On a
short window the floor is less than a title, a synopsis and the buttons, and a
banner of fixed height pushed them out of its bottom and over the row under
it. So `BannerBox` is the derived height or its content, whichever is taller:
the page scrolls a little further rather than stacking controls on controls.

One accent needs a sentence saying what it means, or it spreads. It had:
the rating on a title page, the link that opens the table of copies, the link
that lengthens it, and the tab of the season being looked at were all amber,
which is four things that are not the play button and not what is on disk. On the
blue ground that was merely untidy; on black the amber carries and the page
ends up with five things shouting equally.

So the rule is a meaning rather than a count: **the accent marks what will
play, and how much of it is already here.** That is the play button, the
row of the sources drawer Play would use, and the episode selected in a season —
every one of them an answer to "what happens when I press play". A rating is a
fact and is set in plain text; a link is a link; a season is navigation and is
marked by being raised instead. The one exception is the keyboard's focus
ring, which is in the accent because it is transient and has to be findable on top of
somebody's artwork.

The result is rounded to whole device pixels, and that is not fussiness. A
height that lands inside a physical pixel is drawn with that row antialiased,
and the scrim over the artwork gets the same treatment: both end up a little
short of opaque, and what shows through the gap is the picture — one warm line
straight across the page, exactly where the banner ends. It shipped twice, and
the second attempt moved the gradient's stops, which was never where it came
from.

The window keeps the system's title bar (decided 2026-10-25): KDE and Windows
draw it, and on GNOME, which leaves decorations to the client, Qt's Wayland
decorations do. The bar under it carries the wordmark, Back, the tabs, search
and the downloads ring, and it does not scroll away: what it can stop doing
is reading as a separate slab. It has no fill
and no edge of its own; over artwork it is nothing at all, and once the page
scrolls under it the ground arrives as a wash that fades out downwards. The
hairline under a flat panel is what the eye reads as "another thing", and a
full-bleed banner does not have a border across its top.

The top of the title page carries up to three starring names from `item.cast`
as plain text in the bottom-right corner of the hero, where Cinemeta gives
them. There is no circular avatar shelf or person page until a provider such
as TMDB supplies portraits and roles: empty circles with placeholders read as
unfinished. Trailers stay as the banner preview and the `⋯` menu action until
a provider returns titled trailer metadata and thumbnails. Related titles,
bonus content, and full technical/accessibility footers wait on the same.

Shelves are dense on purpose: eight pixels between posters, no captions under
them. A poster is a title card already, and a caption under every one turns a
shelf into a table.

Continue watching is the one shelf of wide cards: a title's backdrop with the
title's logo overlaid inside (falling back to set text when no logo is
present) and a soft bottom gradient holding a play glyph, a short progress bar,
and the episode and remaining time (`S1, E1 · 47 min`, compact, without a
trailing "left"). Keeping everything
inside the 16:9 card keeps the row calm and legible without a caption stack
underneath. The time shown is what remains rather than total runtime, because
that is what decides whether there is time to finish it; the season and episode
stay beside it so the viewer sees where they are across devices. The backdrop
is used rather than the episode's still, which may be blurred when the viewer
turns spoiler blurring on.

Hover adds only what the artwork cannot say — year and rating — and never the
title, because nearly every poster prints its own and saying it twice reads as
a mistake. The card lifts slightly instead of expanding: an expanding
card shoves its neighbours aside, and a shelf that rearranges under the
pointer is harder to aim at, not easier to read. How much of a title is on disk
is not hover material at all; that is status, and it stays visible.

Acquisition lives in a pinned indicator rather than a block in the page. It is
a background operation, not content: given a block, it would push the catalogue
down and make the layout jump every time a download starts or finishes. When
watch progress exists, *that* goes on top as the first shelf, because a title
you are part-way through is content.

The panel it opens is grouped by what can be done, not by title: Ready to
watch (Play), Arriving (Pause), Waiting (Resume, Retry, Stop). One list sorted
by title made every row carry every button and said nothing at a glance about
whether the evening's film was here yet. A series in the same state is one row
whatever its seasons, which opens into its episodes; each season was a row of
its own with the same poster. The ring in the bar is always there, a plain
arrow at rest, so its place does not come and go, and what arrives fills in
the accent, which marks how much is here. A finished download stays in the
panel a day or until Clear; how long was a setting nobody needed. A finished
series' Play opens the episode the core's progress names next. Stop and discard is offered
on what waits, not on what arrives: a row with bytes flowing is paused first,
so a download that is going well is never thrown away by one click beside the
pause button.

## A title's menu, from any poster or card

Everything a title page does is one right-click away on every poster,
Continue watching card, episode card, season tab and History line, and on
the Menu key and Shift+F10 for the keyboard. It is one menu (`TitleMenu`),
held by the shell and opened where the press was; a card asks for it through
`TitleActions` and says what it is about, an episode, a season or a card in
Continue watching. Buttons on the posters under the pointer were the other
way: they cover the artwork of a dense shelf, the keyboard cannot reach them,
and every poster would carry them.

A poster or a Continue watching card scores the title; an episode is scored
from its card and its History line only, since the episode on a Continue
watching card is half seen. On the title's own page ⋯ beside Play opens the
menu less what is beside it (Play, My list, the score, a film's download),
and an episode's card or a season's tab keeps it to that episode or season.
Marking a
series unwatched waits five seconds for Undo, as a History line does; the
other rows act at once, and every page showing the title reads it again when
the core has the change.

One icon per meaning, menus included, as macOS, Windows 11 and KDE menus
carry them: an eye for watched, a crossed-out eye for unwatched, a bookmark
for My list (outlined to add, filled when on it), a star for the score, the
download arrow for downloading and on disk, a bin for deleting a download
(the only red row), a link for the share link, a film for the trailer, a
cross for leaving Continue watching. A check only marks the choice in use in
a list of choices; as "in My list" it read as "watched".

## Back is an arrow before the wordmark

The wordmark is Home from anywhere, so a page with a way back has an arrow of
its own, in the margin left of the wordmark, which stays where it is on every
page. Escape, Alt+Left and the mouse's back button go the same way; before
the arrow they were the only ways, and nothing on screen said so. The arrow
has no fill at rest: a circle there would touch the wordmark.

A tab is lit only on its own page. A title or a search lit the tab it was
opened from, as if the window were still there; now it lights none, and the
arrow says where the page leads back to.

Back goes where the viewer went, so a tab or Search already in the stack is
gone back to rather than pushed again. A title from a link or a file opened
outside the app takes the place of one opened that way on top: each was
pushed, and following link after link kept a page made, with its rows, for
every one until Back passed them. A page the viewer went on to from it stays.

## Help at the moment it is needed

Nothing greets a first run: a banner on Home would stand between a new viewer
and the films, and say things before they mean anything. What Lumeo does that
a viewer would not guess is said once, when it first happens. Leaving the
player the first time, a card where the update card sits says that the title
is in My list and on this computer and, from the keep setting, when it is
deleted, with the way to Storage; a viewer closing a film after ten seconds
otherwise finds its download running with no reason given. It is shown once
per machine (`keepsTold` in `client.json`), and not for a file opened from
this computer, which is never deleted.

## A season is a strip, not a page

Episodes are a horizontal row of cards, the same gesture the shelves on the
home screen use. Full-width rows meant scrolling past everything to reach
episode nine, and a season of sixty made the page unusable; a strip holds the
whole season within one movement and leaves the rest of the page where it was.
Seasons switch from a compact dropdown (`Season 1 ⌄`) above the strip rather
than a wide row of tabs, keeping the header quiet and leaving the season
download control beside it. Only regular seasons go in the dropdown; specials
(season 0) sit in their own strip below the season strip when regular seasons
exist, so they stay discoverable without mixing story seasons and extras. A
title with only specials shows them as the main strip. The dropdown keeps
right-click and keyboard menu access for marking a season watched or
downloading it.

The hero keeps one Play button for movies and series alike: it plays the film,
the first aired episode, or where watching goes on (resume / next unwatched).
When resuming part way through, the Play pill shows a play glyph, a short
progress bar, and the remaining time, leaving the episode number out of the
button itself. Under the clamped two-line overview and its inline `More`
toggle, monochrome outlined text badges (`4K`, `1080p`, `DV`, `HDR10`,
`HDR10+`, `ATMOS`, `5.1`, `7.1`) sit on a row of their own, reflecting the
parsed release title of the copy Play currently picks
(`SourceChoice.sources[picked]`), never an inaccurate union of every copy an
addon returned. Trademarked Dolby logos and accessibility badges (`CC`, `SDH`,
`AD`) are omitted: the former carry trademark constraints, and the latter are
not known before playback. While no source is listed yet, no badges appear.

Clicking or pressing Enter on an episode card starts that episode directly.
Selecting a card no longer re-points the hero's Play button or fires debounced
source fetches on arrow movement; per-episode source choice, downloading,
marking watched, and scoring live in the card's `⋯` button, right-click menu,
and Menu / Shift+F10 (`TitleMenu`). The keyboard walks the strip with the
arrows (and across season boundaries, specials aside); the strip scrolls so a
whole neighbour stays in sight on either side of the focused card, with a
white 2 px ring outside the still so it reads over any picture.

A card puts its text over a soft bottom gradient inside the 16:9 frame:
episode number, title, runtime or air date, and `⋯` for the menu, plus the
eye and on-disk pill (`StatusMark`) in the top corner. Episode synopses are
omitted from these compact cards because small copy over detailed stills reads
poorly and clips mid-sentence. The air date is shown
only when it means something — that the episode is not out yet, or that it
landed in the last fortnight. On an episode from 2008 the date is trivia
standing in a place where nothing needs to stand.

Play has what is done to the title most beside it, in one row: a film's
download, My list, the score, and ⋯ for the rest of the title's menu
(trailer, watched, link, deleting a film on disk). Five round buttons of
different kinds beside Play read as a toolbar, and the trailer and the link
are not pressed on every visit. Under them, quieter, is what Play will start
— on disk or a stream, and from which release — as a line that is a button
only under the pointer. It used to be a filled chip in a second row with the
list and rating, three pills of different kinds that read as a toolbar; the
release name says enough without the resolution and the size, which the
menu and the table carry.

Per-episode ratings show only where the provider has them — some titles carry
one for every episode and some for none, and an empty column is worse than no
column.

## Rows scroll the way a desktop expects

A row that eats the mouse wheel stops the page scrolling wherever the pointer
happens to rest. So the wheel belongs to the page, and sideways movement comes
from the three things that mean it — an arrow at each end on hover, shift with
the wheel, and a trackpad's own horizontal gesture. The page moves a step
per notch and glides to a stop, notches that come quickly adding up
(`WheelScroll.qml`, shared with legato); left to the list's own wheel, a
quick spin dropped what was left of each notch and scrolled less the faster
it went. The step is GTK 4's, the view's height to the power 2/3, about 90 px
in an 860 px view, so a notch goes as far as in other GNOME apps. Each quick
notch goes that same step: an earlier gain that took notches under 100 ms
apart up to four steps each made spins fly past.

The wheel lies over the page, not inside it. Declared inside a list, it went
to the list's content, whose bounds are not the page on screen: a header lies
above them and a long list's height is a guess, so a wheel there fell to the
list's own slow scroll. A notch is taken from its angle: Wayland sends a
mouse wheel with both a notch of angle and the compositor's 10 to 15 pixels,
and taking the pixels moved the page 10 px a notch. Only a trackpad's
gesture, which says where it begins and ends, moves the page by its pixels,
under the fingers. Turning the wheel back mid-glide goes back from where the
page is; it used to go on the old way until the unfinished target ran out.
Shift with the wheel passes through to the row under it.

A list read again or narrowed keeps its place: its view is given a model
changed in place (`Rows`, keyed where rows move; `History`), not a new list.
A view handed a new model goes back to its start, which sent My list to its
top on every stage, order and title marked from a menu.

Selecting an episode does not fetch its sources immediately. Clicking along a
season would otherwise fire one provider request per card; the list is fetched
for the episode the pointer settles on.

## Episodes that have not aired

Providers list a whole season the moment the dates are known, so half an
episode list can be things nobody can watch. Those rows stay — the date is
usually why the page was opened — but they carry the date instead of a button.
An offer to play something that does not exist is a lie the interface tells,
and it costs a click and a confusing empty source list to find out.

The same rule decides what is next. A series watched up to the latest aired
episode has no next episode until the following one is out: it leaves
"Continue watching", and its page opens on the episode last watched. It used to stay in the row with
the unaired episode, which pointed Play at an empty list.

A special is an aside. One stopped part way is what goes on, as anything
left part way is; one watched to the end hands back to the story, the episode
after the last of it watched, and only a series of which nothing but specials
was watched goes on through them.

## Stills are shown by default, with blur and hide as options

Episode stills show unblurred by default (`episodeArtwork: "show"`), matching
the clean artwork-first presentation of the strip and hero. Viewers who want
spoiler protection can switch to `"blur"` (blurring unwatched stills while
decoding, via `image://artwork/blur/` and `image://still/blur/`) or `"hide"`
under Settings → Appearance. The placeholder a card falls back to when there
is no still is never blurred: there is nothing in it to spoil, and the episode
number on it has to stay readable.

## Search is one page

The search field stands where the tabs are, and the titles come as the word is
typed: films and series asked at once and answered apart, the best match first
over its backdrop with the grid beside and under it, All, Films and Series to
narrow it, and Enter opens the best match. An empty field offers the searches
from before and the popular films; a search is remembered only when one is
submitted or opened. It replaced a panel of five rows under the field and a
separate page of all results: a catalogue of films is browsed by its posters,
and five lines of text were a second interface for the same question.

## A gamepad is the keys the window already answers

Through SDL3's gamepad API alone (`Gamepad`, `desktop/src/platform/`): SDL
names a pad's buttons by where they sit and carries the mappings that make
thousands of controllers one layout, which Qt no longer has (Qt Gamepad
ended with Qt 5) and a reading of evdev and XInput of our own would have to
keep up with. A pad is not a second interface: its buttons become the keys
every page already answers, the D-pad and the left stick the arrows, the
bottom face button Enter, the right one Esc, Start the Menu key, and they
come in by the window system's way, so a shortcut answers them as it answers
the keyboard. A held arrow repeats as a keyboard's does. Only while one of
our windows is active: SDL sees the pad whatever has the focus, and a game in
front must not drive the app behind it. What was pressed meanwhile is
dropped, not delivered when the window comes back.

In the player the pad follows the keyboard: while the player holds the keys
they go to mpv, and so does the pad, as mpv's `GAMEPAD_*` keys, which mpv's
defaults leave unbound and our own section binds. The bottom button plays
and pauses, the right one steps back as Esc does, the D-pad or the stick
seeks by the arrow step and sets the volume, the shoulders go by chapter.
mpv's own gamepad input was the alternative: it exists only in an mpv built
with SDL2, and reaches the player alone, not the pages. The Shortcuts page
lists the keyboard's keys and leaves the pad's out, as mpv names them in
words nobody would read.

Typing has no answer yet: search needs a keyboard (roadmap).

## Settings: one page, and which choices stay on this machine

Settings is one page that scrolls, with its sections listed beside it: a press
scrolls there, and the section being read is lit as the page moves. It was a
rail of separate pages, and most visits are "where was that": a page to
scroll answers it by looking, a rail by guessing which page to open. The
downloads panel's Storage link opens it scrolled to Downloads
(`storage()` on the shell).

Where a setting lives follows the rule `preferences.go` already had: a choice
that should follow the person to another client is a core preference (accent,
subtitles, the arrow step, when the next episode is offered, what is kept and
where downloads go), and so is anything only the core can apply (the disk,
seeding and rate limits). A fact about one machine or one screen is
`client.json`: timeline previews (whether this machine can afford a second
decoder), where screenshots go (a folder on this machine), the background and
login, the interface's language, the text size, and the start page. Reset puts back both
kinds; downloads, the list and history are not settings.

The text size scales the whole interface, not the text alone: the sizes are
pinned to each other (a poster's width, a control's height), and text grown
inside them breaks out. It is Qt's own factor (`QT_SCALE_FACTOR`, multiplied
into one the environment set), which Qt reads once as the application starts,
so a new size applies from the next start and the row says so. Scaling live
would mean a factor in each of the hand-set sizes in the QML.

A preference the core would not store is said in the section where it is
set, whoever changed it: the player stores the subtitle size and height from
mpv's keys, and its refusals used to land under Appearance, the section
Settings falls back to. The core accepts mpv's own range for those, since
the keys reach all of it.

A row is its name and its control. A line under the name is for a
consequence the name cannot carry and nobody would guess, such as what Reset
keeps; it is never a restatement of the name, how the feature works inside, or
a tip. When a choice in a strip needs a word, the word goes in that
segment's tooltip. Most rows have no hint, and a page of hints is unreadable:
the eye cannot find a name among them.

A row that does nothing is not shown. On a media server, Downloads shows the
device's two keep rules and leaves out the folder, the disk limit, the keep
policy and the transfer limits: what downloads goes there, and those are the
server owner's. General has the language, the start page and the
background: "Keep running when closed" and, under it, "Start with the system", both
off by default and both this machine's (`client.json`). Login needs the
background, so turning one on or the other off carries the other with it.
The start page, Home or My list, is this machine's for the language's
reason: the first page is drawn before the core could answer. Home stays
under My list, so Back goes there as it does from the tab.
Playback has "Pause when minimised", off by default and this machine's: a film
playing pauses and plays on when the window is back, as mpv's own
pause-when-minimize script does, and one paused by hand is left alone. The row
is not shown on Wayland, which never says a window is minimised.

Running in the background is the window hidden, not the app minimised: the
process and its core stay, closing the window takes a film with it (playing on
behind no window is nobody's wish, and an open stream keeps its torrent
sharing), and launching the app again shows the same window, on the page it
was left on: the pages go while it is hidden and are made again there, at
their top (decisions/performance.md). Sharing follows
the same rule as with the window open (downloads.md), so the background never
turns the player into a seedbox (`Background`, `desktop/src/platform/`):

- A tray icon (Open, Quit) where the desktop shows one: Windows, KDE and most
  others. On Linux it is a StatusNotifierItem over D-Bus, Qt's own.
- Stock GNOME has no tray, so a notification (`org.freedesktop.Notifications`)
  stands in for it while the window is hidden: clicking it opens the window,
  its button quits.
- Ctrl+Q quits from the window, and quitting goes through the same close as
  before, so the player saves its position first.
- Login starts the app with `--background`, from an XDG autostart entry on
  Linux and the per-user Run key on Windows, both rewritten at every start so
  they follow a copy that moved. A login launch that finds the app running shows
  nothing extra, and one whose setting has since been turned off shows the
  window. A build with no core beside it has neither row: another launch of
  it would not bring a hidden window back.

The Shortcuts section is read from mpv with one switch of its own: Advanced
player keys (`advancedKeys`, a core preference, off by default). Off, the
niche single-key defaults are bound to `ignore` and the page lists only the
keys that work — the arrows at the stored step, the modifier keys, the usual
controls and our next-episode and end keys; on, mpv's full default keyboard
is back and listed. The switch is there and not in the player's gear: it is a
viewer's habit, not the film's picture or sources. A key's label is mpv's
comment on its binding, so the page cannot drift from what the keys do. The
arrow step is itself a binding in our section rather than a seek of ours:
the key goes to mpv as every other key does, and mpv seeks.

Show next episode (`nextNotice`) is when the next-episode card appears before
an end the file does not mark. 0, the default, offers it on the last frame.
It is an offer, not the countdown: Play next episode (`nextCountdown`) is the
countdown on the held last frame, 2.5 seconds by default and 0 for on a
press, and credits marked as a chapter still decide on their own. A file
shorter than twice the notice gets the card at its end, or a short one would
carry it from its first minute. PgUp starts the next episode at once, before
the card has appeared, and End goes to the end of the file.

The folder chooser is the system's (`QFileDialog`: the portal on Linux,
`IFileDialog` on Windows). It names this machine's folders, so Change on the
download folder is offered only when the core is on this machine. Sources
move with an arrow up and down rather than by dragging, which the keyboard
reaches too.
