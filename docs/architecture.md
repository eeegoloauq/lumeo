# Architecture

    metadata provider (Cinemeta, addon protocol)
              |
    +---------v---------+
    |     Go core       |   SQLite: library, downloads, watch progress,
    |                   |   My list, ratings
    |  catalog          |   HTTP API, streaming, storage policy
    |  sources          |
    |  acquisition      |
    +---------+---------+
              | HTTP
      +-------+-------+
      |       |       |
   desktop  mobile   TV

## Packages in core

    internal/config    runtime knobs; local vs server mode differ only here
    internal/api       the only entry point; same handlers for both modes
    internal/catalog   the domain model — MediaItem, Episode, our ids — plus
                       the metadata Provider interface and the cached Service
                       every catalog request goes through
    internal/store     SQLite: schema, migrations, catalog cache and the map
                       from our ids to external ones
    internal/acquire   Backend/Task/File interfaces and the Manager that owns
                       downloads: what exists, where its bytes are, which
                       backend is moving them
    internal/acquire/torrent
                       the only backend so far: anacrolix/torrent, sequential
                       pieces and readahead behind a plain ReadSeekCloser
    internal/sources   Provider interface, MediaSource, Locator
    internal/subtitles Provider interface, the OpenSubtitles video hash, and
                       the Service that ranks candidates and is the only thing
                       that fetches a subtitle file
    internal/stremio   Stremio addon protocol client: catalog, meta, stream
                       and subtitles resources from one implementation, which
                       is why it sits beside sources rather than inside it
    internal/addons    the installed addons: one list in the database, each
                       a URL whose manifest says which of those resources it
                       serves; the catalog, subtitle and source services ask
                       it for their providers on every call
    internal/preferences
                       settings shared by every client, with the environment
                       as the default and the stored value winning
    internal/progress  watch positions per film or episode, what an item
                       should play next — the latest entry if unfinished, else
                       the episode after the latest watched one — and the
                       history, which is a query over the same rows
    internal/watchlist My list, how far the viewer is into each title on it,
                       and the new and coming-up episodes of the series
                       they follow
    internal/ratings   the viewer's own scores, 1 to 10, of titles and
                       episodes
    internal/searches  what the viewer searched for, the last ten, once per
                       word: recorded when a search is submitted or one of
                       its answers opened, never per keystroke
    internal/personal  the viewer's own data as one file, titles named by
                       IMDb id, for moving it to another core
    internal/token     the API token in the data directory
    internal/remote    a core's link to the server it forwards to: the
                       credential, the HTTP client and stream proxy, the
                       server as a metadata provider, and the server's ids
                       seen in its answers
    internal/release   release-name parser (the structure addons do not give us)
    internal/library   the keep policy: frees watched downloads when Keep or
                       the disk limit says so, and a half copy of an episode
                       once another copy of it has played; measures what
                       downloads take on disk for it and for Storage

## Ids

`internal/catalog` is the bottom of the import graph: sources, store and api
all speak its types. Every item gets an id we mint on first sight, kept in
`external_ids` alongside the imdb/tmdb/tvdb ids providers know it by. The
client only ever sees ours — `/api/v1/sources?item=<our id>` translates to the
IMDb id the source addons need — so swapping the metadata provider does not
touch the library.

A shared link is the one place a title travels between machines, so it names
the title by its IMDb id. The app's Share button copies a link to the page in
`site/` (`/movie/?tt0063350-Night-of-the-Living-Dead-1968`), whose Open button
hands `lumeo://title/movie/tt0063350` to the desktop; the client turns that
into ours with `GET /api/v1/find?imdb=…&kind=…`, which adds the title to the
catalogue the first time.

## Caching

Catalog pages and item metadata are cached in SQLite with a TTL (6h and 24h).
Cinemeta is free, has no SLA and, without a VPN in some countries, can take
the full 15 s to fail, so a cached copy is always the answer: past the TTL it
is served at once and Cinemeta is asked in the background, and the next open
shows what came back. Only a page or title never fetched waits for Cinemeta,
and falls back to what the cache has (a title's catalog row) when it fails.
Requests for the same page or title while one is out join it: opening a
title asks for it three times at once (the page, its progress, its sources).
The request runs on the catalog's own context (`internal/flight`), so a page
closed before Cinemeta answered still gets its answer cached.

The rows each provider last answered are kept too (`catalog_rows`) and stand
in when it fails, so a home screen built from cached pages survives a
provider that is down at start. A relay's kept rows (a linked core's server)
answer at once, the server asked behind them: it is another machine, which
may not answer at all, and an addon's rows come from its stored manifest
anyway.

The cache holds what the core's code made of Cinemeta's answer, so a core of
another version starts with all of it past the TTL: a parser change takes
effect on the next open, not a day later. It is still served while the new
answer loads, so an update never makes a page wait for Cinemeta, and without
a network the home screen is yesterday's rather than a spinner.

Lists of titles nobody is opening right now — My list, the series whose new
episodes are looked for — are answered from the cache as it is, whatever the
age of each title, and the stale ones are asked for behind the answer, four
at a time. Waiting on each would make the library as slow as its slowest
title, and asking for forty at once is how a free service learns to refuse
us.

Artwork URLs in API responses point to `GET /api/v1/artwork/{key}`. The core
registers each URL in SQLite and caches fetched images under the XDG cache
directory (or `LUMEO_CACHE`), up to 512 MiB with least recently used eviction.
Tiles asking for one image not yet cached share one fetch.
`GET /api/v1/storage` reports artwork bytes as `cache`; `DELETE /api/v1/cache`
clears the files and retries previously missing images.

## Acquisition

The core hands a `sources.Locator` to whichever `acquire.Backend` claims its
scheme and gets back a `Task`: progress cheap enough to poll per request, and a
`File` whose `Open()` returns a reader that blocks until the bytes it needs
have arrived. That reader is the whole point — it is what makes the pieces be
fetched in the order a player asks for them, so playback starts long before the
download finishes, and it is a plain `io.ReadSeekCloser`, so an HTTP backend
later needs no new concept.

Acquired downloads own a directory `<id>` and a row in SQLite, the directory
under the title's folders in the download directory: `Title (Year)/<id>` for a
film, `Title (Year)/Season 01/<id>` (or `Specials`) for an episode, the way
media servers read a library. Only those folders are named by us, made safe
for Windows on every system, and taken out once the last download in them goes
and nothing else is there; the torrent's files inside `<id>` keep their names,
which seeding needs, and `<id>` keeps what the backend knows of the torrent
beside them, so two torrents never share one. A title the catalogue cannot
name goes straight under the root. The download directory is the
`downloadDir` preference, else `LUMEO_DOWNLOADS`, which the desktop app sets
to `Videos/Lumeo` for the core it starts, else `<data>/downloads`, as on a
server; a change of it takes the downloads started after it, and the episodes
of a pack already begun stay with their torrent. `/about` and `/storage`
report the one in effect. Progress is not
persisted: it is cheaper to ask the backend than to keep a stale number honest.
The exception is a pause, which freezes it. A download says `resolved` once the backend knows
which file it is (a magnet's metadata has arrived), so the client can tell
"Finding peers" (nobody yet) from "Fetching metadata" (peers, no file yet)
from bytes arriving. The metadata is kept beside the bytes once it arrives
(`.lumeo-<infohash>.info` in the torrent's directory), so a download started again
resolves at once, offline included. The client's list of downloads is a poll, slow while
nothing moves; a download this client starts is put in it from the start
call's answer, not from the next poll. Stopping a download and discarding what it fetched
are separate intentions and separate calls.

What the download JSON says about the transfer, besides `progress.completed`,
`total`, `peers`, `seeders` and `rate`:

- `waitingSince` (RFC 3339): while an active download gets nothing (no
  metadata yet, no peers, or ten seconds without a byte), since when: the
  last byte, or the start. Absent while bytes arrive.
- `progress.eta`: whole seconds to the end at a rate smoothed over about
  twenty seconds, only while bytes arrive, so never beside `waitingSince`.
- `pausedByUser`: the `paused` state came from a pause somebody asked for,
  not from a finished file gone missing.
- `release`: the name read by the release parser the source list uses
  (`resolution`, `hdr`, …), derived on every read and never stored.
- `progress.upload` and `progress.sent`: bytes a second sent, and bytes sent
  since the torrent joined the client. Both are the torrent's, like `rate`,
  so the episodes of one pack report the same numbers.
- `seeding`: a finished download whose torrent is still in the client and
  sharing (decisions/downloads.md, Acquisition).

`PATCH /api/v1/downloads/{id}` takes `{"paused": true}` or `{"paused": false}`
and answers with the download. A pause stops the transfer, keeps the bytes and
how far it had got, and lasts until it is resumed or played, restarts of the
core included. Resuming a failed download retries it. A finished download, or a
file on this machine, has nothing to pause: 400, as is any other body; an
unknown id is 404. Pausing one episode of a pack stops asking the swarm for
that episode; the torrent runs on for the others.

## Preferences

`GET /api/v1/preferences` is the whole document, each key at its stored value
or its default; `PATCH` sets the keys it names, `null` putting one back to its
default, and refuses the whole document for one bad value; `DELETE` puts every
key back and answers with the defaults. A choice that should follow the viewer
to another client is a key here; a fact about one machine or screen stays in
the client's own `client.json`.

The keys the client applies (subtitles, accent, `seekStep`, `nextNotice`,
`nextCountdown`, `advancedKeys`) the core only validates and stores. The ones only the core can
apply it applies itself, before the change is answered: `keep`, `keepDays` and
`diskLimit` run a pass of the keep policy; `downloadDir` is checked on the
spot (absolute, made if missing, a probe file written and removed) and moves
where new downloads go; `uploadLimit` and `downloadLimit` change the running
torrent client; `checkUpdates` gates `GET /api/v1/update`. Whatever applies a preference subscribes to the
service (`preferences.Service.Subscribe`); nothing reads a global copy.

`GET /api/v1/about` is what a settings page cannot learn from its own side:
`version`, `addr` (where the core listens), `dataDir`, `downloadDir` (in
effect), and `logPath` when the core's log goes to a file (on Windows the app
hands it `core.log`; the journal and a terminal have no path, and the key is
left out).

`GET /api/v1/update` answers with a published release newer than the core,
`{"version", "url", "notes"}`, where `notes` is that release's AppStream file;
204 when there is none, when `checkUpdates` is off, or when GitHub could not
be asked (logged). The answer is kept for a day (decisions/shipping.md).

## Local files

"Open with Lumeo" on a video sends its path to `POST /api/v1/local`, and the
core makes it a download of the `file` scheme (`internal/acquire/local`): done
from the start, streamed like any other, so the player, watch progress,
Continue watching, subtitles by hash and the next episode need nothing new.
A file Lumeo downloaded itself is recognised by its path and answered with
that download.

`internal/local` names the title the way media servers do, from the file
name: the release parser gives a title, year and SxxEyy, and the parent
folders fill in what the name lacks (`Show/Season 2/…`). The title is looked
up in the catalogue. A match has to share a word with the name, and a film
with no year has to carry the name exactly, because a search answers with
whatever it has; a series match has to have that episode. An episode number
with no season counts through the regular seasons, as fansub releases number
a show. The other episodes of the show in the same folder are registered with
it, so the next one plays from the folder rather than from a swarm. A file
nothing matches still plays, and keeps its position under its OpenSubtitles
hash (`local:<hash>`), outside Continue watching.

The request does not wait for that: the download is registered with no title
and answered at once, and the lookup runs behind it, as slow as the provider.
The player plays it meanwhile and reports no progress until the download has
a title, which it reads on its next poll along with the name it shows.

A folder can be linked to a series from its page
(`POST /api/v1/items/{id}/folders`): each file in it, or in its folders one
level down, that carries an episode number of the series and names no other
show becomes such a download of that title, and the folder becomes the
title's pick. A thousand files at most are looked at, and links are not
followed. `GET` on the same path lists the title's releases on disk.

The file is the user's: it gets no directory under `<data>/downloads`,
Storage and Free leave it out, and removing its download removes the row
only. A title's source list offers it first, as a finished copy.

The core reads such a file by a path a caller gave it, and a caller is any
process of the user's that holds the API token, so the path is trusted for
nothing. A file is read only
while it holds a video container, checked on the open file that is then
served (a link called film.mkv to a key file is refused, and so is a video
swapped for one after it was opened), and a download request cannot name a
file: only `POST /api/v1/local` and a linked folder add one. Because the
core reads files by path, on a loopback listener it answers only
loopback `Host` names and the explicit `LUMEO_PUBLIC_URL` hostname: a page
that rebinds its own domain to 127.0.0.1 would
otherwise read them. A request a browser sends from another site that would
change something is refused on its `Sec-Fetch-Site` or `Origin` header,
whatever its content type.

## The API token

Every request carries `Authorization: Bearer <token>`, and the core answers
401 without it. The core keeps the token in `<data>/api-token`, mode 0600,
created on the first start and the same after (`internal/token`); it is
written before the core listens, so a client refused by a core finds that
core's token in the file. Only the user's own processes can read it, which is
exactly the set that may control the core; other accounts on the machine
reach the port and get nothing.

The client reads the file from the data directory the core picks (LUMEO_DATA
first, as the core does) when it talks to the default address. An address
overridden with `LUMEO_CORE` gets neither this token nor a saved remote key.
It reads the local token file again after a 401 and
retries once if the token changed: a core started for the first time writes
it after the client may have looked. mpv gets it as `http-header-fields`,
through `Core::headers()` for the player and the frame grabber. Both check an
HTTPS core's certificate (`tls-verify`, off in mpv by default); on Windows
against the certificates Qt reads from the system, given as `tls-ca-file`,
and everywhere with a core's own pinned certificate beside them.

A remote client pairs over verified HTTPS with a random single-use code the
owner issues through `lumeo-core pair`. A core serving its own certificate
(`LUMEO_TLS`) is paired by a proof of the code over that certificate, which
the client pins in `core.json`, or hands to the local core with a media
server's credential (decisions/security.md). `Pins` lets the client's
requests to that origin, its artwork included, past the one certificate. The code expires in ten minutes and
is replaced on the next issue. The core stores the device's token hash in
SQLite. The pair answer says the server's mode: the desktop keeps a full
server's token in a private `core.json` in its configuration directory, and
hands a media server's to the local core (A core linked to a server). It
applies only to that saved origin. Every server paired with stays saved, so
switching back needs no new code; switching cores requires restarting the
app, which keeps every store, request and playback with the core it began on. Console `devices` and `revoke` commands
use the owner token locally; device tokens cannot administer enrollment.
The reverse proxy deployment uses `LUMEO_PUBLIC_URL` for external artwork
addresses instead of trusting forwarded headers. See [remote-core.md](remote-core.md).

Artwork is the one route without it: an image fetches by address
alone. The address is the credential instead, its key an HMAC of the
picture's source address under the token, so it cannot be worked out from a
poster URL and reaches only a client that listed the title.

## A core linked to a server

A core with a link chosen in `<data>/server.json` (written by `lumeo-core link`)
forwards to that server what the server owns, and the client talks to it as to any other
core. The server streams; this core passes the bytes on.

- The server is a media server (`LUMEO_MODE=media`): it keeps none of its
  devices' personal data and answers a device asking for it with 403. Its
  owner's token never leaves its machine, so the owner keeps a full core
  there. Every answer carries the mode (`Lumeo-Mode`); `link` refuses a full
  server before pairing, and a linked core refuses any answer from a server
  that is no longer media, forwarding nothing until it is again. Carrying on
  would leave the viewer's data split between the two.
- The client links its own core. It pairs with the server itself and reads
  the mode from the answer; a media server's credential goes to the local
  core (`PUT /api/v1/link`, owner token only), which checks it with the
  server and keeps it in `server.json` beside the media servers linked
  before, choosing it. The client keeps their addresses alone, to list them
  while it uses a full server and the local core is not running, and talks
  only to the local core. A full server it already uses directly whose
  answers start saying `media` is handed over the same way, with the
  credential in use. The link is read at start: routes pick local or
  forwarded when they are registered and the catalogue takes its provider
  when it is built, so linking while running would make each of them
  switchable for a change made once per device. The app restarts with its
  core instead, as for any change of core; `GET /api/v1/link` says the
  server chosen and the one in use, and they differ until then. A media
  server is never linked itself.
- What a media server answers a device reads nothing of its owner's data:
  no choice in `/sources` or `/folders`, no languages in the ranking or a
  subtitle lookup, and a download a device starts records no pick there.

- Its catalogue takes the server as its one metadata provider
  (`remote.Provider`): rows, pages, searches and details come from the
  server's own providers, and this core mints its own ids for them by IMDb id.
  It is a relay (`catalog.Relay`): rows keep the server's provider ids, as
  the server answers them, and a page names the server's provider it is of.
  The server's artwork goes through this core's own artwork cache, so an
  image is fetched from the server once, not again after a restart. Only
  addresses of the server's artwork route (`remote.Server.Artwork`: a key and
  at most an `?or=` fallback key, which the server resolves) are fetched over
  the link, with its address and pinned certificate and no credential;
  everything else an addon names stays on public addresses.
- Item ids are translated at the boundary: a forwarded request carries the
  server's id, found by IMDb id with `/find`; an answer comes back with ours,
  through `/items/{id}` and our catalogue. Both directions are remembered in
  memory, so most lookups do not reach the network.
- Addons go to the server as they are. Downloads, streams, the subtitles of a
  download and storage go to the server, ids rewritten. Exceptions are a
  download this core already has, a file opened on this machine or one begun
  before the link: their routes stay here. Streams go through
  `httputil.ReverseProxy` with every chunk flushed at once, so nothing is
  buffered beyond its copy buffer. Range and validators pass unchanged.
- Progress, scores, My list, searches, preferences and the copy chosen stay
  here, and the server never sees them. `/sources` is the server's copies
  plus the ones on this machine, ranked here by `rankSources` and
  `preferKnown` with this core's languages and choice. The server adds what
  only it knows to each copy: whether it is on its disk (`local`) and whether
  it fits there (`fits`). Folders are the server's and this machine's, the
  current one by the choice kept here.
- The server's keep policy frees what its devices are done with, and keeps
  the subtitles its viewers want, but both are recorded on the devices. A
  device holds the server's downloads it started or played (`acquire.Hold`,
  the `holds` table), and the server makes the hold then, since it knows the
  device by its credential: a viewer's progress alone holds nothing, so a
  hold a device let go of is not taken back by it. Each device writes only
  its own (`PUT /downloads/{id}/hold`): whether its viewer watched the
  episode, the subtitle languages to keep, and its keep rules, so one device
  not having watched an episode never takes back another's mark.
  `KeepHolds` compares them with what is here after every change of
  progress, preferences or choice and every ten minutes.
- A hold lasts by its device's rules, capped by the owner's
  `deviceMaxKeepDays` (`library.Lasts`): a watched one from the mark, an
  unwatched one from the device's last start or play, or the download
  finishing, and while bytes arrive. The server applies the clocks whether
  or not the device is online, so nothing a device holds stays forever. A
  device deleting a download, or a title from storage, releases its own hold
  (`Manager.Release`); the download leaves that device's lists and is freed
  at once if no other hold lasts (`library.Released`), unless a stream of it
  is open. A download no device held is the owner's, not a device's to
  delete. A released hold (deleted, or a revoked device) stays on record,
  so a download whose holds have all ended is freed rather than taken for
  one nobody held, which only the owner's viewer decides.
  `library.finished` frees a held download once no hold lasts, watched or
  not, unless the server's own viewer has an entry: one they are part way
  through stays, one they watched goes by their Keep. Over the disk limit,
  one every lasting holder watched goes as any watched download does.
  The owner's `deviceDiskLimit` caps what one device holds: every file its
  hold lasts on counts in full (`deviceRoomFor`), so a device cannot spend
  the server's disk by joining files others started. The Keeper keeps every lasting holder's languages, or the
  owner's for a download nobody held. The manager keeps holds apart from
  rows, so a row written back later never takes a newer hold with it.
- Preferences split by owner. The viewer's are this core's. The keep rules
  are this device's, sent with its holds. The download folder, transfer
  limits, keep policy, disk limit and the caps on devices are the server
  owner's: a media server tells a device none of its folders (`/about`,
  `/storage`), and this core's `/about` says `linked`, so Settings shows the
  device's keep rules in their place. This core's own folder, limits and
  keep policy are not shown either, since nothing new is downloaded here.
- A server that does not answer leaves what is here working. `/sources` lists
  the copies on this machine and names the server as the provider that
  failed, and the download list is this core's. A refused credential
  becomes a 502, never a 401, which the client would take for a wrong token
  of its own.

## Streaming

`GET /api/v1/downloads/{id}/stream` serves that reader over HTTP. Range
parsing, `If-Range`, `206` and `416` are `http.ServeContent`'s job, not ours —
the reader is an `io.ReadSeekCloser` precisely so it can be handed over. What
we add is the content type (sniffing would block a `HEAD` until the first
piece landed), an ETag (a torrent is its content, so the bytes behind an id
cannot change), and the request context, which cancels a read when the player
walks away.

A finished download is served from the filesystem rather than through the
torrent: a restart does not resume completed downloads, and needing a live
swarm to replay something already on disk would make the library evaporate at
every restart. The filesystem is the truth for it: a finished file that is
missing or not its full size (deleted outside the app) turns the download back
to paused, at startup or whenever it is looked at, and the next Play restarts it
in the same directory. Inside a running torrent, the torrent storage checks the
file sizes behind every piece its completion record calls complete. Storage
lists a download only while it runs or its file is there, so a deleted episode
leaves the count; its leftover bytes still count as used until freed.

A download that was running when the core stopped starts again at boot, and so
does one whose backend refused to start it before (`failed`): what refused (a
drive not mounted yet) may be gone. One that fails again stays failed with the
new reason until the next boot or the next Play.

## Subtitles

A subtitle file is timed to one encode, so the question is never "English
subtitles for this film" but "subtitles for the file I am playing". The answer
comes from the OpenSubtitles hash — the file size plus the first and last
64 KiB — which the core computes from the download itself and sends to the
provider, which then answers with tracks matched against that exact copy and
marks them as such.

For a download still arriving, reading the last 64 KiB can wait on the swarm.
The core computes the hash on a subtitle lookup, which the picker or automatic
track selection can start. The hash is cached per download, and the lookup
falls back to the title and available file metadata if the hash deadline passes.

The file itself is fetched through the core, never by the player:
`/api/v1/subtitles` hands out ids of ours and `/api/v1/subtitles/{id}` fetches
the one behind an id. Two things follow. Half of what these databases hold
predates Unicode and declares nothing, so the core decides the encoding once —
the file, then the provider's declared charset, then the code page that
language was written in — and every client gets UTF-8. And no API caller can
name an address for the core to fetch, which on a home server is the
difference between a subtitle endpoint and a proxy into the network it sits on;
the address a provider names is fetched only if it is public (see Egress).

Each download keeps the best match for each wanted language beside its bytes
(`subtitles.Keeper`, a pass a minute): `/api/v1/subtitles` lists those first
with `kept: true`, `/api/v1/downloads/{id}/subtitles` lists them alone, and
`/api/v1/downloads/{id}/subtitles/{file}` serves them, so they play offline.
Removing the download removes them.

Preferences live in the core because the desktop client is only one of several
clients that can use it. Environment values supply defaults, stored values win,
and sending `null` resets a preference to its default.

## Addons

The core is never told what an addon is for. `Addons`, `Metadata` and
`Subtitles` used to be three lists in the configuration holding the same kind
of thing; now there is one list, in the database behind `/api/v1/addons`, and
each entry's manifest says whether it serves `catalog`, `meta`, `stream` or
`subtitles`. The catalog, subtitle and source services take their providers
as a function and call it per request, so a row switched off on the Sources
page is gone from the next answer without a restart. The order of the list is
the order the services ask in: the first catalog is the home screen, and
between two copies that rank the same the higher addon's comes first.

Installing is `POST` with a URL. The manifest is fetched before anything is
stored — that is the check that the address is alive — and when it names an
addon already installed, that addon is pointed at the new URL rather than
installed twice. This is how an addon's own `/configure` page, which hands
back a URL with the settings inside it, changes the addon. The last manifest
is kept in the row so a core started without a network still knows what each
addon is for. Manifests are refreshed in the background, at start and hourly,
and a request only ever reads the copy in hand. One that has never answered is asked again on the way to
answering a request — waiting up to five seconds, not more than once a
minute — because the first request after a fresh start is the home screen
asking for its catalogue, and an empty answer there is an empty screen.

`LUMEO_ADDONS` is only what a new database starts with: the table is seeded
on the run that creates it, and a list emptied on purpose stays empty.

## Egress

Addon HTTP (manifests, catalogues, stream and subtitle lists, subtitle files,
artwork) goes through one transport, `internal/egress`, which honours
`HTTP_PROXY`/`HTTPS_PROXY`. Peer traffic is the torrent engine's and always
goes direct. A provider that refuses or does not answer is reported in
`/api/v1/sources` as `failed: [{provider, reason}]`, and the client names it
under Play.

What an addon names for the core to fetch on its own — artwork, subtitle
files, HTTP trackers — goes only to public addresses (`egress.Addressed`,
checked on the address dialled, after DNS and on every redirect): otherwise
an addon's answer could send GETs of its choosing to the router or to
anything on localhost. Behind `HTTP_PROXY` the proxy resolves names, so only
an address written into the URL is refused there. The addons' own addresses are the user's choice and
may be on their network. An addon's answer is read up to 16 MiB, and an
image that is not a web address is dropped rather than passed on.

Every request to one host shares one HTTP/2 connection. The transport pings
after 5 s of silence and drops the connection 3 s later, so a connection the
far side stopped answering (a tarpit, a VPN switch) is gone before it is
reused. A GET caught on one is resent once on a new connection; an answer,
403 included, is never resent. The addon client's limit (15 s) is under the
application's (20 s) and providers are asked in parallel, so a slow one costs
its own results, not the list.

## Data flow of the one workflow that matters

    search (Cinemeta)
      -> pick item
      -> providers return MediaSources for movie/season/episode
      -> release parser turns names into quality/codec/audio/language
      -> ranked list, with a smart default so Play needs no decision
      -> acquisition starts, playback starts against the same file
      -> file stays in the library until the keep policy frees it
      -> progress syncs, another device resumes it

## Client

Qt Quick on Linux and Windows (`desktop/`). mpv renders through its render API
into an item of the scene, under a bar that is entirely ours; the viewer never
sees mpv's own interface. State lives in C++ objects that QML binds to: no
request logic in QML, no layout in C++.

    src/api       the core over HTTP and the token (core), the stores
                  (downloads, preferences, addons) and one class per screen's
                  data (home, title, search, library), where the window's
                  pages are (navigation), files and links opened (opening),
                  release notes and updates (releases)
    src/player    the mpv item and its render path (mpvitem), a film's
                  playback, tracks and next episode, the headless mpv that
                  answers decoders and bindings (mpvfacts), the frame grabber
                  behind the seek bar's previews and episode stills
    src/platform  the machine: one instance and the core as a child
                  (instance), tray and login (background), folders,
                  client.json (settings), fonts, languages, a controller
                  as the window's keys or mpv's (gamepad, through SDL3)
    qml/          the screens, the shell and its bar, the player, the theme
                  (Theme.qml over the Tokens.qml design/tokens.json makes)
    tests/        units, app tests and player tests (decisions/testing.md)

The active player publishes a system media session through MPRIS on Linux and
System Media Transport Controls on Windows. The desktop reads the title, artwork
and timeline from it. Media keys use the player's playback and episode actions,
including while the window is minimised. Closing the player withdraws the
session. On Linux, MPRIS fetches the artwork (including pinned TLS cores and WebP), center-crops it to a square JPEG in a private temporary directory, publishes it as a `file://` URL, and reports the series title as `xesam:artist` for named episodes so compact media widgets avoid `Unknown artist` and duplicate lines. On Windows, SMTC uses the core's tokenless artwork route.

The Windows adapter attaches to the top-level window through WinRT. Its source
file uses a pinned set of generated MinGW-w64 WinRT headers because the SDK
shipped with Qt's MinGW lacks the media interfaces. The rest of the client
builds against Qt's SDK.
