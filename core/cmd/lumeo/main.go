// Command lumeo runs the core: the same binary backs the desktop app's local
// mode and a standalone home server.
package main

import (
	"context"
	"crypto/tls"
	"errors"
	"io"
	"log/slog"
	"net"
	"net/http"
	"os"
	"os/signal"
	"syscall"
	"time"

	"github.com/eeegoloauq/lumeo/core/internal/acquire"
	acquirelocal "github.com/eeegoloauq/lumeo/core/internal/acquire/local"
	acquiretorrent "github.com/eeegoloauq/lumeo/core/internal/acquire/torrent"
	"github.com/eeegoloauq/lumeo/core/internal/addons"
	"github.com/eeegoloauq/lumeo/core/internal/api"
	"github.com/eeegoloauq/lumeo/core/internal/catalog"
	"github.com/eeegoloauq/lumeo/core/internal/config"
	"github.com/eeegoloauq/lumeo/core/internal/library"
	"github.com/eeegoloauq/lumeo/core/internal/local"
	"github.com/eeegoloauq/lumeo/core/internal/personal"
	"github.com/eeegoloauq/lumeo/core/internal/preferences"
	"github.com/eeegoloauq/lumeo/core/internal/progress"
	"github.com/eeegoloauq/lumeo/core/internal/ratings"
	"github.com/eeegoloauq/lumeo/core/internal/remote"
	"github.com/eeegoloauq/lumeo/core/internal/searches"
	"github.com/eeegoloauq/lumeo/core/internal/selfsigned"
	"github.com/eeegoloauq/lumeo/core/internal/store"
	"github.com/eeegoloauq/lumeo/core/internal/subtitles"
	"github.com/eeegoloauq/lumeo/core/internal/token"
	"github.com/eeegoloauq/lumeo/core/internal/update"
	"github.com/eeegoloauq/lumeo/core/internal/watchlist"
)

// Set by packaging/build-dist.sh.
var version = "dev"

func main() {
	log := slog.New(slog.NewTextHandler(os.Stderr, &slog.HandlerOptions{Level: slog.LevelInfo}))
	if err := run(log); err != nil {
		log.Error("fatal", "err", err)
		os.Exit(1)
	}
}

func run(log *slog.Logger) error {
	cfg := config.FromEnv()
	if err := cfg.Validate(); err != nil {
		return err
	}
	if len(os.Args) > 1 {
		return administer(cfg, os.Args[1:], os.Stdout)
	}
	return serve(cfg, os.Stdin, log)
}

// serve runs the core until a signal, or until stdin closes when cfg says so.
func serve(cfg config.Config, stdin io.Reader, log *slog.Logger) error {
	if err := cfg.Validate(); err != nil {
		return err
	}
	ctx, stop := signal.NotifyContext(context.Background(), syscall.SIGINT, syscall.SIGTERM)
	defer stop()
	if cfg.ExitOnStdinEOF {
		// Nothing is ever sent on it: EOF, or a read error on a pipe whose
		// other end is gone, is the parent saying it has ended.
		go func() {
			_, _ = io.Copy(io.Discard, stdin)
			log.Info("stdin closed, stopping")
			stop()
		}()
	}

	// Taken first and deferred first, so it is let go only once everything
	// below has closed.
	lock, err := lockDataDir(ctx, cfg.DataDir, cfg.ExitOnStdinEOF, log)
	if err != nil {
		if ctx.Err() != nil {
			return nil // stopped while waiting for the lock
		}
		return err
	}
	defer lock.Close()

	// Written before the core listens: a client told 401 by this core finds
	// the token this core expects already in the file.
	secret, err := token.Load(cfg.DataDir)
	if err != nil {
		return err
	}

	// A server reached without a reverse proxy serves its own certificate,
	// made on first start; the app's own core on loopback serves none.
	var certificate *tls.Certificate
	if cfg.TLS != "" {
		cert, made, err := selfsigned.Load(cfg.TLSDir(), cfg.PublicHost())
		if err != nil {
			return err
		}
		if made {
			log.Warn("made a new TLS certificate; devices paired before pair again", "host", cfg.PublicHost())
		}
		log.Info("serving HTTPS with the core's own certificate", "sha256", selfsigned.Fingerprint(cert.Certificate[0]))
		certificate = &cert
	}

	// Listening comes before everything else the core opens, so the app that
	// started it can ask at once: a request that arrives early waits in the
	// backlog for the handler rather than being refused.
	listener, err := net.Listen("tcp", cfg.Addr)
	if err != nil {
		return err
	}
	defer listener.Close()

	db, err := store.Open(cfg.DBPath(), version)
	if err != nil {
		return err
	}
	defer db.Close()
	log.Info("store opened", "path", cfg.DBPath())

	// One list of addons, and what each is for is read from its manifest:
	// the same URL serves catalogs, streams or subtitles depending on what
	// it lists, and the list is edited over the API while the core runs.
	installed := addons.New(db, log)
	var seed []addons.Seed
	for _, a := range cfg.Addons {
		seed = append(seed, addons.Seed{ID: a.ID, Name: a.Name, URL: a.BaseURL})
	}
	if err := installed.Load(ctx, seed); err != nil {
		return err
	}
	for _, a := range installed.List() {
		log.Info("addon installed", "id", a.ID, "url", a.URL, "enabled", a.Enabled)
	}
	// Manifests are refreshed in the background: a core that waited on three
	// remote hosts before listening would not start on a train, and the
	// stored copies already say what each addon is for.
	refreshing := make(chan struct{})
	go func() {
		defer close(refreshing)
		installed.Run(ctx)
	}()
	// A refresh writes to the store, so it ends before the store closes.
	defer func() {
		stop()
		<-refreshing
	}()

	// A core linked to a server forwards to it what it owns, and takes it as
	// the one metadata provider: the titles here are the server's.
	link, linked, err := remote.Load(cfg.DataDir)
	if err != nil {
		return err
	}
	var server *remote.Server
	metadata := installed.Metadata
	if linked {
		server = remote.New(link, log)
		metadata = catalog.Fixed(server.Provider())
		log.Info("forwarding to a server", "url", link.URL)
	}
	if cfg.Mode == remote.ModeMedia {
		log.Info("media server: the personal data of paired devices stays on them")
	}
	cat := catalog.NewService(metadata, db, log)
	defer cat.Close()
	subs := subtitles.NewService(installed.Subtitles, cfg.SubtitleLanguages, log)

	prefs := preferences.New(db, preferences.Preferences{
		SubtitleLanguages: cfg.SubtitleLanguages,
		// Subtitles for a soundtrack the viewer does not follow, not over one
		// in their own language.
		SubtitleMode:        "foreign",
		SubtitleScale:       1,
		SubtitlePosition:    100,
		SubtitleBackground:  "none",
		SubtitleColor:       "white",
		SubtitleKeepStyling: true,
		EpisodeArtwork:      cfg.EpisodeArtwork,
		MaxQuality:          "screen",
		Accent:              "white",
		Keep:                "days",
		KeepDays:            30,
		Prefetch:            true,
		CheckUpdates:        true,
		BetaUpdates:         update.IsBeta(version),
		NextCountdown:       2.5,
		NextNotice:          0,
		SeekStep:            5,
		// The owner's ceiling on what devices of a media server keep, and a
		// device's own rules there: nothing a device holds stays forever.
		DeviceMaxKeepDays:       30,
		ServerKeepWatchedDays:   acquire.DefaultKeepWatchedDays,
		ServerKeepUnwatchedDays: acquire.DefaultKeepUnwatchedDays,
	})
	// Read before the torrent client starts, so a download resumed at boot is
	// held to the limits from its first block.
	current, err := prefs.Get(ctx)
	if err != nil {
		return err
	}
	downloadDir := func(p preferences.Preferences) string {
		if p.DownloadDir != "" {
			return p.DownloadDir
		}
		return cfg.DownloadDir()
	}
	torrents, err := acquiretorrent.New(acquiretorrent.Config{
		Port:          cfg.TorrentPort,
		UploadLimit:   current.UploadLimit,
		DownloadLimit: current.DownloadLimit,
		DataDir:       cfg.DataDir,
	})
	if err != nil {
		return err
	}
	downloads := acquire.NewManager(downloadDir(current), []acquire.Backend{torrents, acquirelocal.Backend{}}, db, log)
	lib := library.New(downloads, db, prefs, log)
	prefs.DeriveDiskLimit(lib.DefaultLimit)
	// The preferences only the core can apply follow every change of them.
	prefs.Subscribe(func(p preferences.Preferences) {
		torrents.SetLimits(p.UploadLimit, p.DownloadLimit)
		downloads.SetDir(downloadDir(p))
		lib.Kick()
	})
	localFiles := local.New(cat, downloads, log)
	defer func() {
		if err := downloads.Close(); err != nil {
			log.Warn("stopping downloads", "err", err)
		}
	}()
	// Deferred after the downloads' Close, so it runs first.
	defer localFiles.Close()
	// Whatever was running when the core stopped starts again here; nothing
	// else in the system is allowed to notice that it ever stopped.
	if err := downloads.Resume(ctx); err != nil {
		return err
	}
	// Ends before the downloads close: it restarts their tasks.
	watching, stopWatching := context.WithCancel(ctx)
	watched := make(chan struct{})
	go func() {
		defer close(watched)
		downloads.WatchNetwork(watching)
	}()
	defer func() {
		stopWatching()
		<-watched
	}()
	watchProgress := progress.New(db, cat)
	scores := ratings.New(db, cat)
	list := watchlist.New(db, cat, db, scores)
	cleaning, stopCleaning := context.WithCancel(ctx)
	cleaned := make(chan struct{})
	go func() {
		defer close(cleaned)
		lib.Run(cleaning)
	}()
	// Deferred after the downloads' Close, so it runs first: a pass removing
	// a download must not meet a closed manager.
	defer func() {
		stopCleaning()
		<-cleaned
	}()
	keeper := subtitles.NewKeeper(subs, downloads, cat, func(ctx context.Context, itemID string) []string {
		return api.SubtitleLanguages(ctx, watchProgress, prefs, itemID)
	}, log)
	keeping, stopKeeping := context.WithCancel(ctx)
	kept := make(chan struct{})
	go func() {
		defer close(kept)
		keeper.Run(keeping)
	}()
	// Deferred after the downloads' Close, so it runs first: it writes into
	// their directories.
	defer func() {
		stopKeeping()
		<-kept
	}()
	about := api.About{
		Version: version,
		Addr:    listener.Addr().String(),
		DataDir: cfg.DataDir,
		LogPath: logFile(os.Stderr),
	}

	handler := api.New(api.Deps{
		Sources:     installed.Sources,
		Catalog:     cat,
		Downloads:   downloads,
		Library:     lib,
		Local:       localFiles,
		Addr:        cfg.Addr,
		Subtitles:   subs,
		Preferences: prefs,
		Progress:    watchProgress,
		Watchlist:   list,
		Ratings:     scores,
		Addons:      installed,
		Searches:    searches.New(db),
		Personal:    personal.New(db, prefs),
		About:       about,
		Updates:     update.New(version),
		Token:       secret,
		PublicURL:   cfg.PublicURL,
		Certificate: leaf(certificate),
		Devices:     db,
		Artwork:     db,
		CacheDir:    cfg.CacheDir,
		DataDir:     cfg.DataDir,
		Remote:      server,
		Mode:        cfg.Mode,
	}, log)
	defer handler.Close()
	marking := make(chan struct{})
	go func() {
		defer close(marking)
		handler.KeepHolds(ctx)
	}()
	// It reads the progress, so it ends before the store closes.
	defer func() {
		stop()
		<-marking
	}()
	srv := &http.Server{
		Handler:           handler.Handler(),
		ReadHeaderTimeout: 10 * time.Second,
		// Deliberately no WriteTimeout: a response here is a film being
		// played, and a deadline on it would cut playback off mid-scene.
		// Readers are bounded by the request context instead.
		IdleTimeout: 2 * time.Minute,
	}

	errc := make(chan error, 1)
	go func() {
		log.Info("lumeo core listening", "addr", cfg.Addr, "version", version)
		serve := func() error { return srv.Serve(listener) }
		if certificate != nil {
			srv.TLSConfig = &tls.Config{Certificates: []tls.Certificate{*certificate}}
			serve = func() error { return srv.ServeTLS(listener, "", "") }
		}
		if err := serve(); err != nil && !errors.Is(err, http.ErrServerClosed) {
			errc <- err
		}
	}()

	select {
	case err := <-errc:
		return err
	case <-ctx.Done():
	}
	shutdown, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()
	return srv.Shutdown(shutdown)
}

// leaf is the DER of the certificate the core serves, nil for plain HTTP.
func leaf(cert *tls.Certificate) []byte {
	if cert == nil {
		return nil
	}
	return cert.Certificate[0]
}
