package api

import (
	"context"
	"fmt"
	"io"
	"log/slog"
	"net/http"
	"net/http/httptest"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"github.com/eeegoloauq/lumeo/core/internal/catalog"
	"github.com/eeegoloauq/lumeo/core/internal/progress"
	"github.com/eeegoloauq/lumeo/core/internal/store"
)

func BenchmarkPerfCatalogCached100(b *testing.B) {
	db, err := store.Open(filepath.Join(b.TempDir(), "bench.db"), "bench")
	if err != nil {
		b.Fatal(err)
	}
	defer db.Close()
	ctx := context.Background()
	items := make([]catalog.MediaItem, 100)
	for i := range items {
		items[i] = catalog.MediaItem{
			Kind:       catalog.KindSeries,
			Title:      fmt.Sprintf("Show %d", i),
			Year:       2020,
			Poster:     fmt.Sprintf("https://images.example.com/poster-%d.jpg", i),
			Background: fmt.Sprintf("https://images.example.com/bg-%d.jpg", i),
			ExternalIDs: map[string]string{
				catalog.NamespaceIMDb: fmt.Sprintf("tt%07d", i+1),
			},
		}
	}
	stored, err := db.UpsertItems(ctx, catalog.NamespaceIMDb, items, true)
	if err != nil {
		b.Fatal(err)
	}
	ids := make([]string, len(stored))
	for i, it := range stored {
		ids[i] = it.ID
	}
	svc := catalog.NewService(catalog.Fixed(), db, slog.New(slog.NewTextHandler(io.Discard, nil)))
	defer svc.Close()

	b.ResetTimer()
	for range b.N {
		got, err := svc.Cached(ctx, ids)
		if err != nil || len(got) != 100 {
			b.Fatalf("cached = %d, %v", len(got), err)
		}
	}
}

func BenchmarkPerfRegisterArtwork100(b *testing.B) {
	db, err := store.Open(filepath.Join(b.TempDir(), "bench.db"), "bench")
	if err != nil {
		b.Fatal(err)
	}
	defer db.Close()
	s := New(Deps{Artwork: db, Token: "tok"}, slog.New(slog.NewTextHandler(io.Discard, nil)))
	defer s.Close()
	items := make([]catalog.MediaItem, 100)
	for i := range items {
		items[i] = catalog.MediaItem{
			ID:         fmt.Sprintf("id-%d", i),
			Poster:     fmt.Sprintf("https://images.example.com/poster-%d.jpg", i),
			Background: fmt.Sprintf("https://images.example.com/bg-%d.jpg", i),
		}
	}
	req := httptest.NewRequest(http.MethodGet, "http://127.0.0.1:7666/api/v1/list", nil)
	warm := append([]catalog.MediaItem(nil), items...)
	if err := s.rewriteItems(req, warm); err != nil {
		b.Fatal(err)
	}

	b.ResetTimer()
	for range b.N {
		copyItems := append([]catalog.MediaItem(nil), items...)
		if err := s.rewriteItems(req, copyItems); err != nil {
			b.Fatal(err)
		}
	}
}

func BenchmarkPerfPutProgress(b *testing.B) {
	db, err := store.Open(filepath.Join(b.TempDir(), "bench.db"), "bench")
	if err != nil {
		b.Fatal(err)
	}
	defer db.Close()
	ctx := context.Background()
	eps := make([]catalog.Episode, 200)
	for i := range eps {
		eps[i] = catalog.Episode{Season: i/20 + 1, Number: i%20 + 1, Title: fmt.Sprintf("Ep %d", i+1), Released: time.Date(2020, 1, 1, 0, 0, 0, 0, time.UTC)}
	}
	stored, err := db.UpsertItems(ctx, catalog.NamespaceIMDb, []catalog.MediaItem{{
		Kind:        catalog.KindSeries,
		Title:       "Long Show",
		Episodes:    eps,
		ExternalIDs: map[string]string{catalog.NamespaceIMDb: "tt9999999"},
	}}, true)
	if err != nil {
		b.Fatal(err)
	}
	cat := catalog.NewService(catalog.Fixed(), db, slog.New(slog.NewTextHandler(io.Discard, nil)))
	defer cat.Close()
	prog := progress.New(db, cat)
	s := New(Deps{Catalog: cat, Progress: prog}, slog.New(slog.NewTextHandler(io.Discard, nil)))
	defer s.Close()
	h := s.Handler()
	url := "/api/v1/progress/" + stored[0].ID

	b.ResetTimer()
	for i := range b.N {
		body := fmt.Sprintf(`{"season":1,"episode":1,"position":%d,"duration":1500}`, i%1000)
		req := httptest.NewRequest(http.MethodPut, url, strings.NewReader(body))
		req.Header.Set("Content-Type", "application/json")
		w := httptest.NewRecorder()
		h.ServeHTTP(w, req)
		if w.Code != http.StatusOK {
			b.Fatalf("status = %d: %s", w.Code, w.Body)
		}
	}
}
