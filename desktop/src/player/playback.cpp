#include "playback.h"

#include "core.h"
#include "downloads.h"
#include "mpvfacts.h"
#include "mpvitem.h"
#include "preferences.h"
#include "settings.h"
#include "tracks.h"
#ifdef Q_OS_LINUX
#include "mpris.h"
#elif defined(Q_OS_WIN)
#include "smtc.h"
#endif

#include <QJsonArray>
#include <QJsonObject>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

Playback::Playback(QObject *parent) : QObject(parent) {
  m_poll.setSingleShot(true);
  connect(&m_poll, &QTimer::timeout, this, &Playback::refresh);
  // While it plays, so a crash or a pulled plug loses seconds, not the film.
  m_progress.setInterval(5000);
  connect(&m_progress, &QTimer::timeout, this, [this] {
    if (m_mpv && !m_mpv->paused())
      report();
  });
  m_finishLimit.setSingleShot(true);
  m_finishLimit.setInterval(3000);
  connect(&m_finishLimit, &QTimer::timeout, this, &Playback::finished, Qt::QueuedConnection);
}

void Playback::componentComplete() {
  QQmlEngine *engine = qmlEngine(this);
  m_core = engine->singletonInstance<Core *>("Lumeo", "Core");
  m_preferences = engine->singletonInstance<Preferences *>("Lumeo", "Preferences");
  m_settings = engine->singletonInstance<LocalSettings *>("Lumeo", "LocalSettings");
  connect(m_preferences, &Preferences::currentChanged, this, &Playback::defineBindings);
  if (m_mpv) {
    m_mpv->set("volume", m_settings->volume());
    defineBindings();
    m_tracks = new Tracks(m_mpv, m_core, m_preferences, this);
    connect(m_tracks, &Tracks::subtitleFailed, this, [this] { emit notice("subtitle", {}); });
    m_next = new Next(m_mpv, m_core, m_preferences,
                      engine->singletonInstance<Downloads *>("Lumeo", "Downloads"), this);
    connect(m_next, &Next::watched, this, [this] { report(true); });
#ifdef Q_OS_LINUX
    new Mpris(this);
#elif defined(Q_OS_WIN)
    new Smtc(this);
#endif
    emit tracksChanged();
    applyScreenshots();
    applyAudio();
    connect(m_settings, &LocalSettings::changed, this, &Playback::applyAudio);
  }
  refresh();
}

void Playback::setMpv(MpvItem *mpv) {
  if (mpv == m_mpv)
    return;
  m_mpv = mpv;
  connect(mpv, &MpvItem::loadFailed, this, &Playback::onLoadFailed);
  connect(mpv, &MpvItem::logged, this, &Playback::onLogged);
  connect(mpv, &MpvItem::hasPictureChanged, this, &Playback::onPicture);
  connect(mpv, &MpvItem::durationChanged, this, &Playback::resume);
  // `keep-open` holds a trailer's last frame; the next one follows it.
  connect(mpv, &MpvItem::endedChanged, this, [this] {
    if (m_mpv->ended() && m_trailer >= 0)
      playTrailer(m_trailer + 1);
  });
  connect(mpv, &MpvItem::hasPictureChanged, this, &Playback::stayAwake);
  connect(mpv, &MpvItem::pausedChanged, this, [this] {
    stayAwake();
    if (!m_mpv->paused())
      m_progress.start();
    else if (m_opened)
      report();
  });
  // Changed by a key as much as by the bar: what is kept is what mpv ended at.
  connect(mpv, &MpvItem::volumeChanged, this, [this] {
    if (m_settings)
      m_settings->setVolume(m_mpv->volume());
  });
  connect(mpv, &MpvItem::fitChanged, this, &Playback::rememberPicture);
  connect(mpv, &MpvItem::anime4kChanged, this, &Playback::rememberPicture);
  connect(mpv, &MpvItem::decodingChanged, this, &Playback::rememberPicture);
  // A binding to `quit` ends mpv; the film goes with it rather than leaving
  // a dead picture.
  connect(mpv, &MpvItem::shutdown, this, &Playback::close);
  // For Settings › About, which has no film to ask.
  connect(mpv, &MpvItem::hwdecChanged, this, [this] {
    if (!m_mpv->hwdec().isEmpty())
      MpvFacts::instance()->setHardware(m_mpv->hwdec());
  });
  emit mpvChanged();
}

QString Playback::title() const {
  static const QRegularExpression episode(" · S\\d+E\\d+$");
  return QString(m_named.isEmpty() ? m_name : m_named).remove(episode);
}

void Playback::setSystemMediaKeys(bool enabled) {
  if (m_systemMediaKeys == enabled)
    return;
  m_systemMediaKeys = enabled;
  emit systemMediaKeysChanged();
}

bool Playback::mediaActive() const {
  return m_mpv && m_mpv->hasPicture() && !m_closing && m_failure != WouldNotStart;
}

bool Playback::mediaCanSeek() const {
  return mediaActive() && m_mpv->seekable() && m_mpv->duration() > 0;
}

bool Playback::mediaHasNext() const {
  return mediaActive() && m_next->canAdvance();
}

bool Playback::mediaHasPrevious() const {
  return mediaActive() && !m_next->advancing() && !m_previousEpisode.isEmpty();
}

QString Playback::mediaArtwork() const {
  const QUrl address(m_trailer >= 0 ? m_trailerPoster : m_poster);
  if ((address.scheme() == "http" || address.scheme() == "https") && address.isValid() &&
      address.path().startsWith("/api/v1/artwork/") && address.userInfo().isEmpty())
    return address.toString(QUrl::FullyEncoded);
  return {};
}

void Playback::mediaSetPaused(bool paused) {
  if (mediaActive()) {
    emit mediaPauseRequested();
    m_mpv->set("pause", paused);
  }
}

void Playback::mediaTogglePause() {
  if (mediaActive()) {
    emit mediaPauseRequested();
    m_mpv->command({"cycle", "pause"});
  }
}

void Playback::mediaSeek(double seconds) {
  if (mediaCanSeek() && seconds >= 0 && seconds <= m_mpv->duration())
    m_mpv->command({"seek", QString::number(seconds, 'f', 6), "absolute+exact"});
}

void Playback::mediaNext() {
  if (mediaHasNext())
    m_next->advance();
}

void Playback::mediaPrevious() {
  if (mediaHasPrevious())
    m_next->play(m_previousEpisode);
}

void Playback::findPreviousEpisode() {
  m_previousEpisode.clear();
  const auto current = std::pair{m_download.value("season").toInt(),
                                 m_download.value("episode").toInt()};
  if (current.second <= 0)
    return;
  std::pair<int, int> previousNumber{};
  for (const QVariant &value : m_episodes) {
    const QVariantMap episode = value.toMap();
    const auto number = std::pair{episode.value("season").toInt(), episode.value("number").toInt()};
    if (number.second > 0 && number < current &&
        (m_previousEpisode.isEmpty() || number > previousNumber)) {
      m_previousEpisode = episode;
      previousNumber = number;
    }
  }
}

QString Playback::stage() const {
  const QVariantMap progress = m_download.value("progress").toMap();
  if (progress.value("peers").toInt() == 0)
    return "findingPeers";
  return m_download.value("resolved").toBool() ? "arriving" : "fetchingMetadata";
}

bool Playback::findingNoPeers() const {
  const QDateTime since = QDateTime::fromString(m_download.value("waitingSince").toString(), Qt::ISODate);
  return m_download.value("state") == "active" && stage() == "findingPeers" &&
         !m_download.value("offline").toBool() && since.isValid() &&
         since.msecsTo(QDateTime::currentDateTime()) >= noPeersPatience;
}

int Playback::playingCopy(const QVariantList &sources) const {
  const QString name = m_download.value("name").toString();
  for (int i = 0; i < sources.size(); ++i) {
    const QVariantMap source = sources[i].toMap();
    if (source.value("rawName") == name || source.value("filename") == name)
      return i;
  }
  return -1;
}

int Playback::nextCopy(const QVariantList &sources) const {
  const int next = playingCopy(sources) + 1;
  return next < sources.size() ? next : -1;
}

QString Playback::decoderCodec(const QString &line) {
  static const QRegularExpression codec("decoder for codec '([^']+)'");
  return codec.match(line).captured(1);
}

// "ERROR: [youtube] <id>: Video unavailable. This video is not available in
// your country", or private, or removed.
bool Playback::refusal(const QString &line) {
  static const QRegularExpression refused(
      R"(ERROR: \[youtube\].*(unavailable|available in your country|private video|been removed))",
      QRegularExpression::CaseInsensitiveOption);
  return refused.match(line).hasMatch();
}

// One at a time rather than as mpv's playlist, which would skip one that
// fails but keep offering it.
void Playback::playTrailer(int index) {
  if (!m_mpv || m_closing || index < 0 || index >= m_trailers.size())
    return;
  // Only the first goes on from the banner. Set before each open, as mpv
  // reads it when the file loads.
  m_mpv->set("start", m_trailer < 0 && m_start > 0 ? QString::number(m_start) : "none");
  m_trailer = index;
  m_opened = true;
  m_refused = false;
  m_mpv->open(m_trailers[index]);
  emit changed();
}

// Each answer schedules the next ask, so polls never overlap.
void Playback::refresh() {
  if (!m_urls.isEmpty()) {
    if (m_mpv && !m_opened && !m_closing) {
      m_mpv->set("ytdl-format", MpvFacts::trailerFormat(0));
      m_trailers = m_urls;
      playTrailer(0);
    }
    return;
  }
  m_poll.stop();
  const QString path = "/api/v1/downloads/" + Core::segment(m_downloadId);
  m_core->get(path, {}, this, [this](const Core::Reply &reply) {
    m_poll.start(pollInterval);
    if (!reply.ok()) {
      // Shown only while nothing plays: a film on screen goes on regardless.
      if (m_failure == None)
        m_failure = CoreStopped;
      emit changed();
      return;
    }
    // Only what moved, since every binding on the player reads these; no
    // peers is also a matter of time.
    const QVariantMap download = reply.json().toObject().toVariantMap();
    bool moved = m_failure == CoreStopped || download != m_download;
    if (m_failure == CoreStopped)
      m_failure = None;
    m_download = download;
    if (findingNoPeers() != m_findingNoPeers) {
      m_findingNoPeers = !m_findingNoPeers;
      moved = true;
    }
    const QString itemId = m_download.value("itemId").toString();
    if (m_openedUnnamed < 0)
      m_openedUnnamed = itemId.isEmpty();
    if (!m_itemAsked && !itemId.isEmpty()) {
      m_itemAsked = true;
      loadItem();
    }
    if (moved)
      emit changed();
    resume();
    if (m_next)
      m_next->update(m_download);
    if (!m_opened && !m_opening && m_failure == None && m_download.value("ready").toBool() &&
        dueToOpen())
      open();
  });
}

// Only once the core says ready: before that mpv blocks on its first read and
// reports a copy that will not play (decisions/player.md).
void Playback::open() {
  if (!m_mpv || !m_tracks)
    return;
  m_opening = true;
  m_tracks->prepare(m_download.value("itemId").toString(), m_downloadId, [this] {
    m_opening = false;
    if (m_closing || !m_mpv)
      return;
    m_opened = true;
    m_reopenPending = false;
    m_lastError.clear();
    const QString path = "/api/v1/downloads/" + Core::segment(m_downloadId) + "/stream";
    // A dropped connection to the core resumes rather than ending the film;
    // a trailer's HLS segments would wait out every reconnect delay.
    m_mpv->set("stream-lavf-o", "reconnect=1,reconnect_streamed=1,reconnect_delay_max=30");
    applyPicture();
    m_mpv->open(m_core->url(path).toString(), m_core->headers());
    m_tracks->opened();
    m_next->opened();
    // A fresh one per open: a stream that failed failed for it too. Off in
    // the settings, the second mpv never starts.
    delete m_previews;
    m_previews = m_settings->timelinePreviews()
                     ? new Previews(m_core->url(path).toString(), m_core->headers(), this)
                     : nullptr;
    emit changed();
    resume();
  });
}

void Playback::loadItem() {
  const QString itemId = m_download.value("itemId").toString();
  const int season = m_download.value("season").toInt();
  const int episode = m_download.value("episode").toInt();
  m_core->get("/api/v1/items/" + Core::segment(itemId), {}, this,
              [this, season, episode](const Core::Reply &reply) {
                if (!reply.ok())
                  return;
                const QJsonObject item = reply.json().toObject();
                m_poster = item["poster"].toString();
                m_episodes = item["episodes"].toArray().toVariantList();
                findPreviousEpisode();
                m_runtime = item["runtime"].toString();
                for (const QJsonValue &e : item["episodes"].toArray())
                  if (e["season"].toInt() == season && e["number"].toInt() == episode)
                    m_episodeTitle = e["title"].toString();
                if (m_openedUnnamed == 1) {
                  m_named = item["title"].toString();
                  applyScreenshots();
                }
                emit changed();
                emit itemChanged();
              });
  if (episode > 0)
    loadProgress();
}

void Playback::loadProgress() {
  const QString itemId = m_download.value("itemId").toString();
  if (itemId.isEmpty())
    return;
  m_core->get("/api/v1/progress/" + Core::segment(itemId), {}, this,
              [this](const Core::Reply &reply) {
                if (!reply.ok())
                  return;
                const QVariantMap watching = reply.json().toObject().toVariantMap();
                if (watching == m_watching)
                  return;
                m_watching = watching;
                emit watchingChanged();
              });
}

// Where it was left, unless that was the first seconds or the credits.
void Playback::resume() {
  const QString itemId = m_download.value("itemId").toString();
  if (m_resumeAsked || !m_opened || !m_mpv || m_mpv->duration() <= 0 || itemId.isEmpty())
    return;
  m_resumeAsked = true;
  const int season = m_download.value("season").toInt();
  const int episode = m_download.value("episode").toInt();
  m_core->get("/api/v1/progress/" + Core::segment(itemId), {}, this,
              [this, season, episode](const Core::Reply &reply) {
                if (!reply.ok() || !m_mpv)
                  return;
                double delay = 0;
                for (const QJsonValue &entry : reply.json()["entries"].toArray()) {
                  if (entry["season"].toInt() != season || entry["episode"].toInt() != episode)
                    continue;
                  const double position = entry["position"].toDouble();
                  if (position > 10 && position < m_mpv->duration() * 0.95)
                    m_mpv->command({"seek", QString::number(position, 'f', 3), "absolute+exact"});
                  delay = entry["subtitleDelay"].toDouble();
                }
                // A delay is a fact about this copy: it comes back with the
                // episode, not with the next one.
                m_tracks->restoreDelay(delay);
              });
}

// Our section over mpv's; a section of the same name replaces the old one.
void Playback::defineBindings() {
  if (!m_mpv || !m_preferences)
    return;
  const QVariantMap current = m_preferences->current();
  const int step = current.value("seekStep", 5).toInt();
  const bool advanced = current.value("advancedKeys", false).toBool();
  if (m_bindingsDefined && step == m_seekStep && advanced == m_advancedKeys)
    return;
  m_bindingsDefined = true;
  m_seekStep = step;
  m_advancedKeys = advanced;
  const QStringList bindings = MpvFacts::ownBindings(step, MpvFacts::canStayOnTop(), advanced);
  m_mpv->command({"define-section", "lumeo", bindings.join('\n'), "default"});
  m_mpv->command({"enable-section", "lumeo"});
  m_mpv->get("input-bindings", this, [this](const QVariant &value) {
    if (!m_mpv)
      return;
    m_mpv->bound.clear();
    for (const QVariant &binding : value.toList())
      m_mpv->bound.insert(binding.toMap().value("key").toString());
  });
}

// The title's picture as it was last left on this machine, set before the
// file loads so that the decoder starts as it stays, and else the machine's
// decoding. Nothing for a title left at the defaults: an mpv profile's own
// settings stand.
void Playback::applyPicture() {
  const QVariantMap picture = m_settings->picture(m_download.value("itemId").toString());
  if (picture.contains("fit"))
    m_mpv->setFit(picture.value("fit").toInt());
  if (picture.contains("anime4k"))
    m_mpv->setAnime4k(picture.value("anime4k").toString());
  if (picture.contains("hwdec"))
    m_mpv->set("hwdec", picture.value("hwdec").toString());
  else if (!m_settings->hardwareDecoding())
    m_mpv->set("hwdec", "no");
}

// Changed by the menu or a key: kept for the title, as mpv has it now.
void Playback::rememberPicture() {
  const QString itemId = m_download.value("itemId").toString();
  if (!m_opened || m_closing || !m_mpv || itemId.isEmpty())
    return;
  QVariantMap picture;
  if (m_mpv->fit() != 0)
    picture["fit"] = m_mpv->fit();
  // "other" is shaders of the viewer's own, which a profile sets anyway.
  if (!m_mpv->anime4k().isEmpty() && m_mpv->anime4k() != "other")
    picture["anime4k"] = m_mpv->anime4k();
  // Against the machine's decoding: a title kept on the graphics where the
  // machine's are off is as much its own as one kept off them.
  const bool software = m_mpv->decoding() == "no";
  if (software != !m_settings->hardwareDecoding())
    picture["hwdec"] = software ? "no" : "auto-safe";
  m_settings->setPicture(itemId, picture);
}

void Playback::stayAwake() {
  m_awake.hold(m_mpv && m_mpv->hasPicture() && !m_mpv->paused() && !m_closing);
}

// This machine's sound: ffmpeg's dynaudnorm with a short window, so a shout
// is brought down within the scene, and the surround codecs a receiver
// decodes passed through as they are. Each is set only when its switch moves:
// mpv builds its audio again on either, a break in the sound, and the settings
// change with every volume step.
void Playback::applyAudio() {
  const QString af = m_settings->reduceLoud() ? "lavfi=[dynaudnorm=f=75:g=25:p=0.55]" : "";
  if (m_af != af) {
    m_af = af;
    m_mpv->set("af", af);
  }
  const QString spdif = m_settings->passthrough() ? "ac3,eac3,dts,dts-hd,truehd" : "";
  if (m_spdif != spdif) {
    m_spdif = spdif;
    m_mpv->set("audio-spdif", spdif);
  }
}

// mpv's own folder is the process's working directory, often `/` for an app
// started from the menu, where a screenshot fails: the one chosen in the
// settings, else Pictures/Lumeo, and the film's name on each.
void Playback::applyScreenshots() {
  const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
  const QString chosen = m_settings->screenshotsDir();
  const QString folder = !chosen.isEmpty() ? chosen : pictures.isEmpty() ? QString() : pictures + "/Lumeo";
  if (!folder.isEmpty())
    m_mpv->set("screenshot-dir", folder);
  // `%` is mpv's; what a file name cannot hold becomes a dash.
#ifdef Q_OS_WIN
  static const QRegularExpression unsafe(R"([\\/:*?"<>|])");
#else
  static const QRegularExpression unsafe("/");
#endif
  QString name = title().replace('%', "%%").replace(unsafe, "-").trimmed();
  if (name.isEmpty())
    name = "Lumeo";
  // Frames grabbed while paused share a time; `%n` keeps them apart.
  m_mpv->set("screenshot-template", name + " %P %#01n");
}

bool Playback::dueToOpen() const {
  return !m_reopenAt.isValid() || QDateTime::currentDateTime() >= m_reopenAt;
}

// mpv gave up on the file. Before the first picture that may be a stream
// dropped while it was opened, so it is opened again until openPatience runs
// out; a missing picture decoder is already a verdict.
void Playback::onLoadFailed() {
  if (m_failure == WouldNotStart || m_reopenPending || !m_mpv)
    return;
  // A trailer has no bytes on their way: its failure is the answer, and the
  // next one, or the one before the last, plays in its place.
  if (!m_urls.isEmpty() && m_trailer >= 0) {
    const QString url = m_trailers.takeAt(m_trailer);
    ++m_failedTrailers;
    if (m_refused)
      ++m_refusals;
    emit trailerFailed(url);
    if (!m_trailers.isEmpty()) {
      playTrailer(qMin(m_trailer, int(m_trailers.size()) - 1));
      return;
    }
    m_trailer = -1;
  }
  const QDateTime now = QDateTime::currentDateTime();
  if (m_urls.isEmpty() && !m_mpv->hasPicture() &&
      (!m_firstFailure.isValid() || m_firstFailure.msecsTo(now) < openPatience)) {
    ++m_attempts;
    if (!m_firstFailure.isValid())
      m_firstFailure = now;
    m_reopenPending = true;
    // Spaced, since each attempt opens a new reader on the core.
    m_reopenAt = now.addMSecs((m_attempts < 5 ? m_attempts : 5) * reopenStep);
    m_mpv->command({"stop"});
    m_opened = false;
    m_tracks->reopened();
    emit changed();
    return;
  }
  m_failure = WouldNotStart;
  m_codec = decoderCodec(m_lastError);
  emit changed();
  if (m_mpv->hasPicture())
    emit notice(m_codec.isEmpty() ? "failed" : "picture", m_codec);
}

// A decoder that failed for the soundtrack leaves the picture playing; one
// for the picture is the end of it.
void Playback::onLogged(const QString &line) {
  if (refusal(line))
    m_refused = true;
  const QString codec = decoderCodec(line);
  if (codec.isEmpty()) {
    m_lastError = line;
    return;
  }
  m_mpv->get("track-list", this, [this, codec](const QVariant &tracks) {
    QString type;
    for (const QVariant &track : tracks.toList())
      if (track.toMap().value("codec").toString().compare(codec, Qt::CaseInsensitive) == 0)
        type = track.toMap().value("type").toString();
    if (type == "audio") {
      emit notice("sound", codec);
      return;
    }
    m_failure = WouldNotStart;
    m_codec = codec;
    emit changed();
    if (m_mpv && m_mpv->hasPicture())
      emit notice("picture", codec);
  });
}

// A picture is the answer to every attempt so far: a later failure starts a
// fresh count.
void Playback::onPicture() {
  if (!m_mpv->hasPicture())
    return;
  m_attempts = 0;
  m_firstFailure = {};
  m_reopenAt = {};
  m_reopenPending = false;
  checkDecoder();
}

// Once there is a picture: a codec this machine plays with a decoder known to
// lose sync is said once, before the player gets blamed for it.
void Playback::checkDecoder() {
  if (m_decoderChecked)
    return;
  m_decoderChecked = true;
  m_mpv->get("video-format", this, [this](const QVariant &format) {
    const QString codec = format.toString();
    if (!MpvFacts::instance()->unreliable(codec).isEmpty())
      emit notice("broken", codec);
  });
}

void Playback::readShortcuts() {
  if (m_shortcutsRead || !m_mpv)
    return;
  m_mpv->get("input-bindings", this, [this](const QVariant &bindings) {
    m_shortcuts = MpvFacts::shortcuts(bindings.toList());
    m_shortcutsRead = true;
    emit changed();
  });
}

void Playback::retry() {
  if (m_tracks)
    m_tracks->reopened();
  m_failure = None;
  m_codec.clear();
  m_opened = false;
  m_attempts = 0;
  m_firstFailure = {};
  m_reopenAt = {};
  m_reopenPending = false;
  emit changed();
  refresh();
}

// One report at a time; one asked for meanwhile goes after it, with the
// position as it is by then.
void Playback::report(bool watched) {
  if (m_reporting) {
    m_reportAgain = true;
    m_watchedAgain = m_watchedAgain || watched;
    return;
  }
  const QString itemId = m_download.value("itemId").toString();
  const double position = m_closing ? m_closedAt : m_mpv ? m_mpv->position() : 0;
  const double duration = m_closing ? m_closedLength : m_mpv ? m_mpv->duration() : 0;
  const double delay = m_tracks ? m_tracks->delay() : 0;
  if (itemId.isEmpty() || duration <= 0 ||
      (!watched && position == m_lastReported && delay == m_lastDelay)) {
    reported();
    return;
  }
  m_reporting = true;
  m_lastReported = position;
  m_lastDelay = delay;
  QJsonObject body{
      {"season", m_download.value("season").toInt()},
      {"episode", m_download.value("episode").toInt()},
      {"position", position},
      {"duration", duration},
  };
  if (m_tracks && m_tracks->delayKnown())
    body["subtitleDelay"] = delay;
  // An episode is watched once its named ending starts, which in an anime
  // can be before the core's 90%.
  if (watched || (m_mpv && Next::inCredits(m_mpv->chapters(), position)))
    body["watched"] = true;
  m_core->send("PUT", "/api/v1/progress/" + Core::segment(itemId), {}, body, this,
               [this](const Core::Reply &reply) {
                 if (!reply.ok())
                   qWarning("progress not saved: %s", qPrintable(reply.message()));
                 m_reporting = false;
                 if (m_reportAgain) {
                   m_reportAgain = false;
                   report(std::exchange(m_watchedAgain, false));
                   return;
                 }
                 reported();
               });
}

void Playback::reported() {
  if (m_closing && !m_reporting && m_finishLimit.isActive()) {
    m_finishLimit.stop();
    // Queued: what answers it may destroy this.
    QMetaObject::invokeMethod(this, &Playback::finished, Qt::QueuedConnection);
  }
}

void Playback::close() {
  if (m_closing)
    return;
  m_closing = true;
  m_awake.hold(false);
  m_poll.stop();
  m_progress.stop();
  if (m_mpv) {
    m_closedAt = m_mpv->position();
    m_closedLength = m_mpv->duration();
    m_mpv->command({"stop"});
  }
  m_finishLimit.start();
  emit changed();
  emit closed();
  report();
}
