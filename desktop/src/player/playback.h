#pragma once

#include "awake.h"
#include "next.h"
#include "previews.h"
#include "tracks.h"

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QQmlParserStatus>
#include <QTimer>
#include <QVariant>
#include <QtQml/qqmlregistration.h>
#include <optional>

class Core;
class LocalSettings;
class MpvItem;
class Preferences;

// One download played in an MpvItem: waited for until the core says the
// front of its file is on disk, opened again while a stream that dropped
// may still come, resumed where it was left and reported back as it plays
// (decisions/player.md). The screen lays it out; everything it decides is
// here.
class Playback : public QObject, public QQmlParserStatus {
  Q_OBJECT
  QML_ELEMENT
  Q_INTERFACES(QQmlParserStatus)
  Q_PROPERTY(MpvItem *mpv READ mpv WRITE setMpv NOTIFY mpvChanged)
  Q_PROPERTY(QString downloadId MEMBER m_downloadId NOTIFY changed)
  // Links from outside the core, trailers, in place of a download: played
  // in order as they are, and nothing about them is asked of the core or kept.
  Q_PROPERTY(QStringList urls MEMBER m_urls NOTIFY changed)
  // Seconds into the first of them: it goes on from where the banner was.
  Q_PROPERTY(double start MEMBER m_start)
  // The urls still to choose from: one that would not play is dropped and
  // the next plays in its place, so only all of them failing is a failure.
  Q_PROPERTY(QStringList trailers READ trailers NOTIFY changed)
  // Which of trailers plays; -1 before one does.
  Q_PROPERTY(int trailer READ trailer NOTIFY changed)
  // Every trailer that failed was one YouTube would not show here, such as
  // one kept to some countries: no newer yt-dlp would play it.
  Q_PROPERTY(bool refused READ refused NOTIFY changed)
  // What the page that started it called it; the title once the core names a
  // file that came without one.
  Q_PROPERTY(QString name MEMBER m_name NOTIFY changed)
  Q_PROPERTY(QString title READ title NOTIFY changed)
  // The episode's own title, empty for a film or until the catalogue says.
  Q_PROPERTY(QString episodeTitle READ episodeTitle NOTIFY changed)
  Q_PROPERTY(QString trailerPoster MEMBER m_trailerPoster)
  Q_PROPERTY(bool systemMediaKeys READ systemMediaKeys NOTIFY systemMediaKeysChanged)
  // The download as the core last described it; empty until it answers.
  Q_PROPERTY(QVariantMap download READ download NOTIFY changed)
  // What an active download is doing: "findingPeers", "fetchingMetadata"
  // (asking the peers what the torrent holds) or "arriving".
  Q_PROPERTY(QString stage READ stage NOTIFY changed)
  // mpv has been handed the file.
  Q_PROPERTY(bool opened READ opened NOTIFY changed)
  Q_PROPERTY(Tracks *tracks READ tracks NOTIFY tracksChanged)
  Q_PROPERTY(Next *next READ next NOTIFY tracksChanged)
  // The seek bar's frames, made again with each open; null when they are off.
  Q_PROPERTY(Previews *previews READ previews NOTIFY changed)
  // The title's episodes, for the episodes panel; empty for a film.
  Q_PROPERTY(QVariantList episodes READ episodes NOTIFY itemChanged)
  // How long an episode runs, as the catalogue says; empty when it does not.
  Q_PROPERTY(QString runtime READ runtime NOTIFY itemChanged)
  // The title's watching, {entries}, as last asked.
  Q_PROPERTY(QVariantMap watching READ watching NOTIFY watchingChanged)
  // close() has been called: what mpv says now is about no film.
  Q_PROPERTY(bool closing READ closing NOTIFY changed)
  // Why nothing plays, once that is the answer.
  Q_PROPERTY(Failure failure READ failure NOTIFY changed)
  // The codec the failure names, when mpv named one.
  Q_PROPERTY(QString codec READ codec NOTIFY changed)
  // The keyboard page's lines, read from this mpv, ours included: [{keys,
  // what}]; empty until readShortcuts() has an answer.
  Q_PROPERTY(QVariantList shortcuts READ shortcuts NOTIFY changed)
  Q_PROPERTY(bool shortcutsRead READ shortcutsRead NOTIFY changed)
  // The download has found no peers for noPeersPatience with the network up:
  // another copy is worth offering. Offline, no copy would do better.
  Q_PROPERTY(bool findingNoPeers READ findingNoPeers NOTIFY changed)
  // The waits below, which tests shorten.
  Q_PROPERTY(int noPeersPatience MEMBER noPeersPatience)
  Q_PROPERTY(int openPatience MEMBER openPatience)
  Q_PROPERTY(int pollInterval MEMBER pollInterval)
  Q_PROPERTY(int reopenStep MEMBER reopenStep)

public:
  enum Failure { None, CoreStopped, WouldNotStart };
  Q_ENUM(Failure)

  explicit Playback(QObject *parent = nullptr);

  void classBegin() override {}
  void componentComplete() override;

  MpvItem *mpv() const { return m_mpv; }
  void setMpv(MpvItem *mpv);
  QString title() const;
  QString episodeTitle() const { return m_episodeTitle; }
  bool systemMediaKeys() const { return m_systemMediaKeys; }
  void setSystemMediaKeys(bool enabled);
  bool mediaActive() const;
  bool mediaCanSeek() const;
  bool mediaHasNext() const;
  bool mediaHasPrevious() const;
  QString mediaArtwork() const;
  void mediaSetPaused(bool paused);
  void mediaTogglePause();
  void mediaSeek(double seconds);
  void mediaNext();
  void mediaPrevious();
  QVariantMap download() const { return m_download; }
  QString stage() const;
  bool opened() const { return m_opened; }
  Tracks *tracks() const { return m_tracks; }
  Next *next() const { return m_next; }
  Previews *previews() const { return m_previews; }
  QVariantList episodes() const { return m_episodes; }
  QString runtime() const { return m_runtime; }
  QVariantMap watching() const { return m_watching; }
  bool closing() const { return m_closing; }
  QStringList trailers() const { return m_trailers; }
  int trailer() const { return m_trailer; }
  bool refused() const { return m_failedTrailers > 0 && m_refusals == m_failedTrailers; }
  Failure failure() const { return m_failure; }
  QString codec() const { return m_codec; }
  QVariantList shortcuts() const { return m_shortcuts; }
  bool shortcutsRead() const { return m_shortcutsRead; }
  bool findingNoPeers() const;

  // Plays the one of trailers at [index].
  Q_INVOKABLE void playTrailer(int index);
  // Asks again at once rather than at the next poll.
  Q_INVOKABLE void retry();
  // Asks for the title's watching again, for the episodes panel.
  Q_INVOKABLE void loadProgress();
  // Asks mpv for its bindings once: they stay as they are during a film.
  Q_INVOKABLE void readShortcuts();
  // Leaves the film: the sound stops and closed() comes at once; finished()
  // once the position has reached the core, within three seconds whatever
  // happens, so that a window closing waits for it while the core answers.
  Q_INVOKABLE void close();

  // How long a film that failed to open is opened again, counted from the
  // first failure: a torrent may still be finding the bytes.
  int openPatience = 30000;
  // The download's poll.
  int pollInterval = 2000;
  // The wait before another attempt, times the attempts so far, up to five.
  int reopenStep = 2000;

  int noPeersPatience = 30000;

  // Which of a title's copies is the one playing, by its release name; -1
  // when none is.
  Q_INVOKABLE int playingCopy(const QVariantList &sources) const;
  // The copy to offer when this one finds no peers: the next in the core's
  // ranking after it.
  Q_INVOKABLE int nextCopy(const QVariantList &sources) const;

  // The codec an mpv error says it had no decoder for, else empty.
  static QString decoderCodec(const QString &line);
  // A yt-dlp error saying YouTube will not show the video, rather than that
  // yt-dlp failed to get it.
  static bool refusal(const QString &line);

signals:
  void systemMediaKeysChanged();
  void mediaPauseRequested();
  void mpvChanged();
  void tracksChanged();
  void changed();
  // Apart from changed, which every poll can bring: the panel's rows bind to
  // these.
  void itemChanged();
  void watchingChanged();
  // Something to say over the picture: a sound or picture decoder that
  // failed ("sound" or "picture"), naming [codec]; a file that stopped
  // ("failed"); a subtitle that could not be fetched ("subtitle"); a codec
  // decoded here by a decoder known to break ("broken").
  void notice(const QString &kind, const QString &codec);
  void closed();
  void finished();
  // A trailer would not play, and was dropped from trailers.
  void trailerFailed(const QString &url);

private:
  void poll();
  void refresh();
  void open();
  void loadItem();
  void findPreviousEpisode();
  void resume();
  void defineBindings();
  void applyScreenshots();
  void applyAudio();
  void applyPicture();
  void rememberPicture();
  void stayAwake();
  void onLoadFailed();
  void onLogged(const QString &line);
  void onPicture();
  void checkDecoder();
  // [watched]: it counts as watched whatever the position.
  void report(bool watched = false);
  void reported();
  bool dueToOpen() const;

  QPointer<MpvItem> m_mpv;
  Tracks *m_tracks = nullptr;
  Next *m_next = nullptr;
  Previews *m_previews = nullptr;
  Core *m_core = nullptr;
  Preferences *m_preferences = nullptr;
  LocalSettings *m_settings = nullptr;
  // What the sound settings last set, nothing yet.
  std::optional<QString> m_af, m_spdif;
  Awake m_awake;
  QString m_downloadId;
  QStringList m_urls;
  double m_start = 0;
  QStringList m_trailers;
  int m_trailer = -1;
  int m_failedTrailers = 0;
  int m_refusals = 0;
  // yt-dlp said so for the trailer opened last.
  bool m_refused = false;
  QString m_name;
  QString m_named;
  QString m_episodeTitle;
  QString m_poster;
  QString m_trailerPoster;
  QVariantMap m_previousEpisode;
  bool m_systemMediaKeys = false;
  QVariantList m_episodes;
  // findingNoPeers as the last poll said it.
  bool m_findingNoPeers = false;
  QString m_runtime;
  QVariantMap m_watching;
  QVariantMap m_download;
  bool m_itemAsked = false;
  // Whether the download came without a title: a file opened with the app
  // plays at once and the core names it while it does.
  int m_openedUnnamed = -1;

  QTimer m_poll;
  bool m_opened = false;
  // Waiting for the tracks to be prepared before mpv is handed the file.
  bool m_opening = false;
  bool m_resumeAsked = false;
  Failure m_failure = None;
  QString m_codec;
  QVariantList m_shortcuts;
  bool m_shortcutsRead = false;
  bool m_decoderChecked = false;
  // mpv's last error line naming no codec, to explain a failure it reports
  // later: Windows without a working d3d11va logs one per hardware decoder
  // it tries before it decodes in software, and the film plays.
  QString m_lastError;
  int m_attempts = 0;
  QDateTime m_firstFailure;
  QDateTime m_reopenAt;
  bool m_reopenPending = false;

  QTimer m_progress;
  double m_lastReported = -1;
  double m_lastDelay = 0;
  bool m_reporting = false;
  bool m_reportAgain = false;
  bool m_watchedAgain = false;
  bool m_closing = false;
  // Where the film stood when it was closed: mpv stops at once.
  double m_closedAt = 0;
  double m_closedLength = 0;
  QTimer m_finishLimit;

  // The arrows' step and whether mpv's advanced keys are on, once our
  // section is defined with them.
  bool m_bindingsDefined = false;
  int m_seekStep = 0;
  bool m_advancedKeys = false;
};
