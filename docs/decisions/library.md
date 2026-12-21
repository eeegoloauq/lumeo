# Library and watch progress

## Watch progress lives in the core, and "next" is decided there

The position in a film is stored by the core, not by the client that played
it. The client is one of several by design — the roadmap has a TV and a phone
on the same core — and a position that only the laptop knows is not progress,
it is a bookmark in one program. The same rule already moved preferences into
the core; this is the same rule applied to the thing preferences were the
rehearsal for.

What the Play button should open is also decided in the core, from the same
rows: the most recently touched entry if it is unfinished, otherwise the
episode after it in the catalogue's order, otherwise nothing. Not "the oldest
unfinished episode" — a half-watched pilot from a month ago must not outrank
the episode finished yesterday. Deciding it once in the core keeps every
client's item page, home shelf and player agreeing on what "next" is. An
episode after it that has not aired is not next, since nothing can play it;
the core names it as `upcoming`, and the title page opens on it with its date.

"Watched" is a latch at ninety per cent, or where the ending the file names
starts, whichever comes first: an anime ending and its preview begin before
ninety. It does not come off by itself: starting an episode again from the beginning is a rewatch, not an unwatching.
The client can clear it explicitly. Finishing (ninety per cent, the ending,
the credits skipped, a mark by hand) leaves no position, so a position on a watched entry
is a rewatch under way: it resumes, shows its own bar and is what Continue
watching opens. Under five per cent it is not one: a watched episode opened by
mistake and closed stays finished.

A title taken out of Continue watching keeps every entry and is marked
hidden on each of them; the next write to any entry clears its mark, so the
title comes back on its next play without the client saying so. The marks sit
on the entries rather than in a table of hidden titles with a time, because a
play in the same second as the hiding would compare equal and stay hidden.

Marking a series watched up to an episode (`watched-through`) marks every
aired story episode up to and including it, in one transaction, and leaves the
specials alone. An episode already watched keeps its day in the history; the
one named is marked again whatever it was, so that it is the latest entry and
the series goes on after it. Entries marked in one moment tie on their time,
and of those the one furthest on is where watching stands.

## The library: My list and History, not a third tab for what is on disk

The first design had three places: My list, On disk and History. On disk went. A
title on disk already carries the mark on its poster wherever it is shown,
and Settings › Downloads lists every one of them with its size and a button
that frees it, which is the question somebody asking "what is on disk" has.
A third grid of the same posters would answer neither better. Files the user
had before Lumeo are a library of their own and belong on the home screen,
not here.

My list is a grid, like the search results: one list to look through, as long
as it is, in the order chosen (recently added, title without its article,
year, the viewer's score). The order is kept by this machine, not the core: it
is a way of looking at the list on one screen, as a remembered tab is. Over
the grid are its stages: All, To watch (nothing of it played), Watching and
Watched (a film watched, a series caught up with; one with a new episode out
is Watching again). To watch is the planned list, so a third place for one
would hold the same titles. A stage is what this evening is for and stays
with the page; films or series only is the Sort menu's second section and is
kept by this machine as the order is. Played is the core's to say (`seen.played`
on the list): a film left half way has nothing watched and is not To watch,
and one marked unwatched is again. The grid is a `GridView` with the places,
the shelves and the stages as its header, so a poster is made as it comes
into view, as on Home's shelves, and the arrows are the view's own. The first
progress on a title adds it: what someone started is what
they come back for, and the button is then mostly the way out. Only the first:
a title taken out stays out while it is being finished. Adding
a title again keeps the date it was first added, or "recently added" would
reshuffle on every click. Under each poster is what the poster cannot say:
how far the viewer is ("3 of 10 seen", "watched") and their score; the kind
only when there is neither. The viewer's score is a star and a number, and
the catalogue's rating is only ever a bare number, so the star is what says
whose it is. It is an icon, not a character: the type is subset to Latin and
Cyrillic and a ★ in the text is an empty box.

New episodes are a shelf above the list, and ours rather than a calendar from
a service that wants an account: the series the viewer follows whose next
episode for them, the first after the furthest watched, came out in the last
fortnight. A series with older episodes still to watch is behind, not new:
a season airing while the viewer is in the one before is not news to them,
and Continue watching already has it. Following is having the
series on the list or having watched any of it — the series somebody is in
the middle of are exactly the ones whose next episode they wait for, and
asking them to add each one to a list first leaves the shelf empty for
everyone who never did. Specials are left out, as they are of what is next.
One poster per series, on that next episode, with how many are out from it;
it opens the title on that episode. The design's NEW badge on each poster is
not there: the shelf is called New episodes.

Coming up is the shelf under it: of every followed series, the soonest
episode with a date still ahead, the soonest series first, dated the way a
person says it (Tomorrow, the weekday within the week, the date beyond). It
is a calendar, so it does not ask how far the viewer is: a season announced
is worth knowing about while still in the one before. Specials are left out
here too. Opening a series from Coming up leaves it where watching goes on,
not on the unaired episode. A followed film is on it until its date, among the episodes by
that date and captioned with it alone. The date is Cinemeta's `released`, a
film's first release, mostly in cinemas: its `dvdRelease`, when a copy can
be had, was empty for every film looked at.

History is a query over watch progress, not a log of its own: an entry that
is watched or stopped part way, the latest first, fifty at a time, grouped
under the day it was watched rather than dating every line. Taking a line out
forgets where it was left, position included, because that is what the line
is; so the line waits five seconds for Undo before the core is told, where it
used to forget at once with no way back. The page has no heading: the lit tab
names it. It is also where the viewer scores what they watched — an
episode for a series, the film otherwise; the title itself is scored on its
page, beside My list. Its still follows the spoiler rule of the season strip.

A score is a claim to have seen what was scored. A film or an episode scored
before it was played here is marked watched, so it is in History, and a title
with no progress at all joins My list, as starting it would. A series scored
as a whole says nothing about which episodes were seen, so it only joins the
list; something half watched stays half watched.

Ratings are 1 to 10, IMDb's and Trakt's scale, so a score given here means the
same thing there; a row of ten numbers rather than five stars, because half a
star has to be aimed at. Together with the IMDb ids, the list and the watched
entries they are what an import from Trakt, or an export to it, would need,
and they live in the core with progress for the same reason progress does.
The design's "Connect Trakt" is that import, and waits for it.
