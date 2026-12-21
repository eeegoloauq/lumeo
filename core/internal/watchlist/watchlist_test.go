package watchlist

import (
	"context"
	"reflect"
	"sort"
	"testing"
	"time"

	"github.com/eeegoloauq/lumeo/core/internal/catalog"
	"github.com/eeegoloauq/lumeo/core/internal/progress"
	"github.com/eeegoloauq/lumeo/core/internal/ratings"
)

type memory struct {
	list     []Entry
	progress []progress.Entry
	items    map[string]catalog.MediaItem
	ratings  map[string][]ratings.Rating
}

func (m *memory) AddToList(_ context.Context, id string, at time.Time) (Entry, error) {
	for _, e := range m.list {
		if e.ItemID == id {
			return e, nil
		}
	}
	e := Entry{ItemID: id, AddedAt: at}
	m.list = append([]Entry{e}, m.list...)
	return e, nil
}
func (m *memory) RemoveFromList(context.Context, string) error { panic("not used") }
func (m *memory) ListEntry(context.Context, string) (Entry, bool, error) {
	panic("not used")
}
func (m *memory) ListEntries(context.Context) ([]Entry, error) { return m.list, nil }

func (m *memory) Known(_ context.Context, id string) (bool, error) {
	_, ok := m.items[id]
	return ok, nil
}
func (m *memory) Cached(_ context.Context, ids []string) ([]catalog.MediaItem, error) {
	var out []catalog.MediaItem
	for _, id := range ids {
		if item, ok := m.items[id]; ok {
			out = append(out, item)
		}
	}
	return out, nil
}
func (m *memory) AllProgress(context.Context) ([]progress.Entry, error) { return m.progress, nil }
func (m *memory) For(context.Context, []string) (map[string][]ratings.Rating, error) {
	return m.ratings, nil
}

var now = time.Date(2026, 9, 24, 18, 0, 0, 0, time.UTC)

func day(offset int) time.Time {
	return time.Date(2026, 9, 24, 0, 0, 0, 0, time.UTC).AddDate(0, 0, offset)
}

func service(m *memory) *Service {
	s := New(m, m, m, m)
	s.now = func() time.Time { return now }
	return s
}

func TestListCountsWhatIsOutAndWatched(t *testing.T) {
	m := &memory{
		items: map[string]catalog.MediaItem{
			"series": {ID: "series", Kind: catalog.KindSeries, Episodes: []catalog.Episode{
				{Season: 0, Number: 1, Released: day(-400)}, // a special: counts for neither
				{Season: 1, Number: 1, Released: day(-30)},
				{Season: 1, Number: 2, Released: day(-23)},
				{Season: 1, Number: 3},                   // no date: out
				{Season: 1, Number: 4, Released: day(0)}, // out today
				{Season: 1, Number: 5, Released: day(7)}, // not out
			}},
			"film":      {ID: "film", Kind: catalog.KindMovie},
			"bare":      {ID: "bare", Kind: catalog.KindSeries},
			"other":     {ID: "other", Kind: catalog.KindMovie},
			"unwatched": {ID: "unwatched", Kind: catalog.KindMovie},
		},
		list: []Entry{{ItemID: "series"}, {ItemID: "film"}, {ItemID: "bare"}, {ItemID: "unwatched"}, {ItemID: "gone"}},
		progress: []progress.Entry{
			{ItemID: "series", Season: 0, Episode: 1, Watched: true},
			{ItemID: "series", Season: 1, Episode: 1, Watched: true},
			{ItemID: "series", Season: 1, Episode: 2, Position: 100},
			{ItemID: "film", Watched: true},
			{ItemID: "other", Watched: true},
			{ItemID: "unwatched"}, // marked unwatched: kept at 0, not played
		},
		ratings: map[string][]ratings.Rating{"film": {{Score: 9}}, "series": {{Season: 1, Episode: 1, Score: 4}}},
	}
	got, err := service(m).List(context.Background())
	if err != nil {
		t.Fatalf("list: %v", err)
	}
	if len(got) != 4 {
		t.Fatalf("list = %+v, want the four titles the catalogue knows", got)
	}
	if s := got[0].Seen; s != (Seen{Watched: 1, Released: 4, Played: true}) || got[0].Rating != 0 || got[0].Item.Episodes != nil {
		t.Errorf("series = %+v", got[0])
	}
	if s := got[1].Seen; s != (Seen{Watched: 1, Released: 1, Played: true}) || got[1].Rating != 9 {
		t.Errorf("film = %+v", got[1])
	}
	if s := got[2].Seen; s != (Seen{}) {
		t.Errorf("series with no episodes fetched = %+v, want nothing said", got[2])
	}
	if s := got[3].Seen; s != (Seen{Released: 1}) {
		t.Errorf("film marked unwatched = %+v, want it not played", got[3])
	}
}

func TestFinishedIsWhatWasSeenToTheEnd(t *testing.T) {
	m := &memory{
		items: map[string]catalog.MediaItem{
			"caught up": {ID: "caught up", Kind: catalog.KindSeries, Episodes: []catalog.Episode{
				{Season: 0, Number: 1, Released: day(-400)}, // a special, unwatched: still caught up
				{Season: 1, Number: 1, Released: day(-30)},
				{Season: 1, Number: 2, Released: day(7)}, // not out
			}},
			"part way": {ID: "part way", Kind: catalog.KindSeries, Episodes: []catalog.Episode{
				{Season: 1, Number: 1, Released: day(-30)},
				{Season: 1, Number: 2, Released: day(-23)},
			}},
			"film":    {ID: "film", Kind: catalog.KindMovie},
			"started": {ID: "started", Kind: catalog.KindMovie},
			"bare":    {ID: "bare", Kind: catalog.KindSeries},
		},
		progress: []progress.Entry{
			{ItemID: "caught up", Season: 1, Episode: 1, Watched: true},
			{ItemID: "part way", Season: 1, Episode: 1, Watched: true},
			{ItemID: "film", Watched: true, Position: 300}, // seen, and played again
			{ItemID: "started", Position: 300},
			{ItemID: "bare", Season: 1, Episode: 1, Watched: true},
			{ItemID: "gone", Watched: true},
		},
	}
	got, err := service(m).Finished(context.Background())
	if err != nil {
		t.Fatalf("finished: %v", err)
	}
	sort.Strings(got)
	if want := []string{"caught up", "film"}; !reflect.DeepEqual(got, want) {
		t.Fatalf("finished = %q, want %q", got, want)
	}
}

func TestAddRefusesWhatTheCatalogueDoesNotKnow(t *testing.T) {
	m := &memory{items: map[string]catalog.MediaItem{"film": {ID: "film"}}}
	s := service(m)
	if _, err := s.Add(context.Background(), "nobody"); err != ErrUnknown {
		t.Fatalf("add unknown: %v", err)
	}
	e, err := s.Add(context.Background(), "film")
	if err != nil || !e.AddedAt.Equal(now) {
		t.Fatalf("add = %+v, %v", e, err)
	}
}

func TestNewEpisodesOfFollowedSeries(t *testing.T) {
	m := &memory{
		items: map[string]catalog.MediaItem{
			// On the list, never watched, just begun: two out, the first shown.
			"listed": {ID: "listed", Kind: catalog.KindSeries, Episodes: []catalog.Episode{
				{Season: 1, Number: 1, Released: day(-6)},
				{Season: 1, Number: 2, Released: day(0)}, // out today
				{Season: 1, Number: 3, Released: day(7)}, // not out
			}},
			// Being watched, not on the list: followed all the same.
			"watching": {ID: "watching", Kind: catalog.KindSeries, Episodes: []catalog.Episode{
				{Season: 1, Number: 8, Released: day(-8)},
				{Season: 1, Number: 9, Released: day(-1)},
				{Season: 0, Number: 1, Released: day(-1)}, // a special
			}},
			// Missed two weekly releases of the airing season: still new while
			// its latest episode is inside the fortnight, opening on the first.
			"missed": {ID: "missed", Kind: catalog.KindSeries, Episodes: []catalog.Episode{
				{Season: 6, Number: 3, Released: day(-25)},
				{Season: 6, Number: 4, Released: day(-18)},
				{Season: 6, Number: 5, Released: day(-11)},
				{Season: 6, Number: 6, Released: day(-4)},
			}},
			// In season 1 while season 2 airs: behind, not new.
			"behind": {ID: "behind", Kind: catalog.KindSeries, Episodes: []catalog.Episode{
				{Season: 1, Number: 4, Released: day(-90)},
				{Season: 1, Number: 5, Released: day(-83)},
				{Season: 2, Number: 1, Released: day(-6)},
				{Season: 2, Number: 2, Released: day(-1)},
			}},
			// E13 unwatched behind the watched E14: skipped or seen
			// elsewhere, not new (seen 2026-09-30).
			"skipped": {ID: "skipped", Kind: catalog.KindSeries, Episodes: []catalog.Episode{
				{Season: 1, Number: 13, Released: day(-10)},
				{Season: 1, Number: 14, Released: day(-3)},
			}},
			// Caught up: nothing new.
			"caught": {ID: "caught", Kind: catalog.KindSeries, Episodes: []catalog.Episode{
				{Season: 1, Number: 1, Released: day(-2)},
			}},
			// Not followed at all.
			"stranger": {ID: "stranger", Kind: catalog.KindSeries, Episodes: []catalog.Episode{
				{Season: 1, Number: 1, Released: day(-1)},
			}},
			"film": {ID: "film", Kind: catalog.KindMovie},
		},
		list: []Entry{{ItemID: "listed"}, {ItemID: "film"}},
		progress: []progress.Entry{
			{ItemID: "watching", Season: 1, Episode: 8, Watched: true},
			{ItemID: "missed", Season: 6, Episode: 3, Watched: true},
			{ItemID: "behind", Season: 1, Episode: 4, Watched: true},
			{ItemID: "caught", Season: 1, Episode: 1, Watched: true},
			{ItemID: "skipped", Season: 1, Episode: 14, Watched: true},
		},
	}
	got, err := service(m).NewEpisodes(context.Background())
	if err != nil {
		t.Fatalf("new episodes: %v", err)
	}
	if len(got) != 3 {
		t.Fatalf("new episodes = %+v", got)
	}
	if got[0].Item.ID != "watching" || got[0].Episode.Number != 9 || got[0].Count != 1 {
		t.Errorf("first = %+v, want the watched series at E9", got[0])
	}
	if got[1].Item.ID != "listed" || got[1].Episode.Number != 1 || got[1].Count != 2 || got[1].Item.Episodes != nil {
		t.Errorf("second = %+v, want the listed series at E1, two out", got[1])
	}
	if got[2].Item.ID != "missed" || got[2].Episode.Season != 6 || got[2].Episode.Number != 4 || got[2].Count != 3 {
		t.Errorf("third = %+v, want the missed series at S6E4, three out", got[2])
	}
}

// A calendar of what is followed, however far the viewer is in it.
func TestComingUpIsTheSoonestDatedEpisodeOfEachFollowedSeries(t *testing.T) {
	m := &memory{
		items: map[string]catalog.MediaItem{
			// Behind, with a season announced: on it all the same.
			"behind": {ID: "behind", Kind: catalog.KindSeries, Episodes: []catalog.Episode{
				{Season: 1, Number: 5, Released: day(-90)},
				{Season: 2, Number: 2, Released: day(37)},
				{Season: 2, Number: 1, Released: day(30)},
			}},
			"listed": {ID: "listed", Kind: catalog.KindSeries, Episodes: []catalog.Episode{
				{Season: 1, Number: 1, Released: day(0)}, // out today
				{Season: 1, Number: 2, Released: day(7)},
				{Season: 0, Number: 1, Released: day(2)}, // a special
			}},
			// Nothing dated ahead.
			"ended": {ID: "ended", Kind: catalog.KindSeries, Episodes: []catalog.Episode{
				{Season: 1, Number: 1, Released: day(-400)},
				{Season: 2, Number: 1},
			}},
			"stranger": {ID: "stranger", Kind: catalog.KindSeries, Episodes: []catalog.Episode{
				{Season: 1, Number: 1, Released: day(3)},
			}},
			// A film on the list between the two by its own date; one out
			// already is not coming.
			"film": {ID: "film", Kind: catalog.KindMovie, Released: day(20)},
			"out":  {ID: "out", Kind: catalog.KindMovie, Released: day(-5)},
		},
		list:     []Entry{{ItemID: "listed"}, {ItemID: "ended"}, {ItemID: "film"}, {ItemID: "out"}},
		progress: []progress.Entry{{ItemID: "behind", Season: 1, Episode: 4, Watched: true}},
	}
	got, err := service(m).ComingUp(context.Background())
	if err != nil {
		t.Fatalf("coming up: %v", err)
	}
	if len(got) != 3 || got[0].Item.ID != "listed" || got[0].Episode.Number != 2 ||
		got[1].Item.ID != "film" || got[1].Episode != (catalog.Episode{}) ||
		got[2].Item.ID != "behind" || got[2].Episode.Season != 2 || got[2].Episode.Number != 1 ||
		got[0].Item.Episodes != nil {
		t.Fatalf("coming up = %+v, want listed S1E2, the film, then behind S2E1", got)
	}
}

func TestLaterBreaksSameDayReleasesByPlace(t *testing.T) {
	episodes := []catalog.Episode{
		{Season: 1, Number: 1, Released: day(-1)},
		{Season: 1, Number: 3, Released: day(-1)},
		{Season: 1, Number: 2, Released: day(-1)},
		{Season: 1, Number: 4, Released: day(0)},
	}
	sort.SliceStable(episodes, func(i, j int) bool { return later(episodes[i], episodes[j]) })
	for i, want := range []int{4, 3, 2, 1} {
		if episodes[i].Number != want {
			t.Fatalf("order = %+v", episodes)
		}
	}
}
