#include "next.h"

#include "core.h"
#include "downloads.h"
#include "mpvitem.h"
#include "preferences.h"
#include "title.h"

#include <QJsonObject>
#include <QRegularExpression>
#include <cmath>

namespace {

// Word boundaries, or "Operation Mindcrime" would be an opening.
QRegularExpression named(const QStringList &names) {
  return QRegularExpression("\\b(?:" + names.join('|') + ")\\b",
                            QRegularExpression::CaseInsensitiveOption);
}

const QRegularExpression opening = named({"OP", "Opening", "NCOP"});
// "Intro" can name a cold open: an opening only without a stronger name.
const QRegularExpression intro = named({"Intro"});
const QRegularExpression ending = named({"ED", "Ending", "Credits", "Preview", "NCED"});

QString titleOf(const QVariantList &chapters, int i) {
  return chapters[i].toMap().value("title").toString();
}

double timeOf(const QVariantList &chapters, int i) {
  return chapters[i].toMap().value("time").toDouble();
}

int firstNamed(const QVariantList &chapters, const QRegularExpression &names) {
  for (int i = 0; i < chapters.size(); ++i)
    if (names.match(titleOf(chapters, i)).hasMatch())
      return i;
  return -1;
}

bool isEnding(const QString &title) {
  return ending.match(title).hasMatch() && !opening.match(title).hasMatch() &&
         !intro.match(title).hasMatch();
}

Next::Moment span(const QString &action, double start, double end, double position,
                  bool includeEnd, bool credits = true) {
  if (end - start <= 0 || position < start || (!includeEnd && position >= end))
    return {};
  return {action, start, end, std::clamp((position - start) / (end - start), 0.0, 1.0), credits};
}

bool upcoming(const QVariantMap &episode) {
  const QDateTime released =
      QDateTime::fromString(episode.value("released").toString(), Qt::ISODate);
  return released.isValid() && released > QDateTime::currentDateTimeUtc();
}

} // namespace

int Next::openingChapter(const QVariantList &chapters) {
  const int named = firstNamed(chapters, opening);
  return named >= 0 ? named : firstNamed(chapters, intro);
}

// The opening and the first chapter are never the ending; consecutive ending
// and preview chapters are one.
int Next::endingChapter(const QVariantList &chapters) {
  const int opened = openingChapter(chapters);
  const int floor = opened < 0 ? 1 : opened + 1;
  int start = -1;
  for (int i = int(chapters.size()) - 1; i >= floor; --i) {
    if (isEnding(titleOf(chapters, i)))
      start = i;
    else if (start >= 0)
      break;
  }
  return start;
}

int Next::afterEnding(const QVariantList &chapters, int start) {
  for (int i = start; i < chapters.size(); ++i)
    if (!isEnding(titleOf(chapters, i)))
      return i;
  return -1;
}

bool Next::inCredits(const QVariantList &chapters, double position) {
  const int at = endingChapter(chapters);
  return at >= 0 && position >= timeOf(chapters, at);
}

Next::Marks Next::marks(const QVariantList &chapters) {
  Marks marks;
  const int opened = openingChapter(chapters);
  if (opened >= 0) {
    marks.opening = timeOf(chapters, opened);
    if (opened + 1 < chapters.size())
      marks.openingEnd = timeOf(chapters, opened + 1);
  }
  const int ended = endingChapter(chapters);
  if (ended >= 0) {
    marks.ending = timeOf(chapters, ended);
    const int after = afterEnding(chapters, ended);
    if (after >= 0)
      marks.afterEnding = timeOf(chapters, after);
  }
  return marks;
}

Next::Moment Next::moment(const Marks &marks, double position, double duration, bool hasNext,
                          double notice) {
  if (marks.opening >= 0) {
    // mpv lists starts only: the next start, or the file's end, ends it. At
    // the next chapter a skip would seek to the frame on screen.
    const double end = marks.openingEnd >= 0 ? marks.openingEnd : duration;
    const Moment skip = span("intro", marks.opening, end, position, false);
    if (!skip.action.isEmpty())
      return skip;
  }
  if (marks.afterEnding >= 0) {
    // A scene after the credits belongs to the episode: skipped to, as the
    // opening is, whether or not an episode follows.
    const Moment skip = span("ending", marks.ending, marks.afterEnding, position, false);
    if (!skip.action.isEmpty())
      return skip;
  }
  if (!hasNext)
    return {};
  if (marks.ending < 0 || marks.afterEnding >= 0) {
    // Past half a short file, "before the end" would be all of it: it is
    // offered its successor once it ends.
    if (notice <= 0 || duration < notice * 2)
      return {};
    return span("next", duration - notice, duration, position, true, false);
  }
  // Over the credits and the previews after them; mpv can hold the last
  // frame at exactly the file's length.
  return span("next", marks.ending, duration, position, true);
}

Next::Next(MpvItem *mpv, Core *core, Preferences *preferences, Downloads *downloads,
           QObject *parent)
    : QObject(parent), m_mpv(mpv), m_core(core), m_preferences(preferences),
      m_downloads(downloads) {
  m_marks = marks(mpv->chapters());
  readPreferences();
  connect(preferences, &Preferences::currentChanged, this, &Next::readPreferences);
  connect(mpv, &MpvItem::positionChanged, this, &Next::recompute);
  connect(mpv, &MpvItem::chaptersChanged, this, [this] {
    m_marks = marks(m_mpv->chapters());
    recompute();
  });
  connect(mpv, &MpvItem::hasPictureChanged, this, &Next::recompute);
  // `keep-open` holds the last frame, and eof-reached says so; a seek back
  // clears it. Seeking forward while paused also clears eof-reached in mpv
  // without ever re-setting it, so a paused clear waits for seekFinished to
  // tell whether the seek actually moved back.
  connect(mpv, &MpvItem::endedChanged, this, [this] {
    if (m_mpv->ended()) {
      onEnded();
      return;
    }
    if (!m_mpv->paused())
      leaveEnd();
  });
  connect(mpv, &MpvItem::pausedChanged, this, [this] {
    if (m_fileEnded && !m_mpv->paused() && !m_mpv->ended())
      leaveEnd();
  });
  connect(mpv, &MpvItem::seekFinished, this, &Next::onSeekFinished);
  connect(downloads, &Downloads::listChanged, this, &Next::changed);
  m_countdown.setInterval(100);
  connect(&m_countdown, &QTimer::timeout, this, [this] {
    recompute();
    if (m_fill >= 1) {
      m_countdown.stop();
      advance();
    }
  });
}

QVariantMap Next::download() const {
  if (m_episode.isEmpty())
    return {};
  return m_downloads->of(m_playing.value("itemId").toString(), m_episode.value("season").toInt(),
                         m_episode.value("number").toInt());
}

void Next::readPreferences() {
  const QVariantMap current = m_preferences->current();
  m_countdownSeconds = current.value("nextCountdown", 2.5).toDouble();
  m_noticeSeconds = current.value("nextNotice", 0).toDouble();
  if (m_endedAt.isValid()) {
    if (grace() > 0 && hasNext())
      m_countdown.start();
    else
      m_countdown.stop();
  }
  recompute();
}

bool Next::hasNext() const {
  return !m_episode.isEmpty() && !upcoming(m_episode);
}

int Next::countdownMs() const {
  if (!m_endedAt.isValid() || !hasNext())
    return 0;
  const double countdown = grace();
  if (countdown <= 0)
    return 0;
  const double since = m_endedAt.msecsTo(QDateTime::currentDateTime()) / 1000.0;
  return std::max(0, int(std::round((countdown - since) * 1000.0)));
}

void Next::leaveEnd() {
  if (!m_fileEnded && !m_endedAt.isValid())
    return;
  m_fileEnded = false;
  m_endedAt = {};
  m_countdown.stop();
  recompute();
}

void Next::onSeekFinished(double position) {
  if (!m_mpv || m_mpv->ended())
    return;
  const double duration = m_mpv->duration();
  if (m_fileEnded) {
    // A forward seek from the held last frame lands on the last video frame
    // (which can sit a few seconds before a longer audio track ends); a seek
    // back leaves the end.
    if (!m_mpv->paused() || (duration > 0 && position < std::min(duration, m_endedPosition) - 3.0))
      leaveEnd();
    return;
  }
  // Seeking past the end while paused clamps to the last frame with
  // eof-reached=false; treat reaching the end as EOF so auto-advance still runs.
  if (m_mpv->paused() && duration > 0 && position >= duration - 0.5)
    onEnded();
}

double Next::grace() const { return m_countdownSeconds * second / 1000; }

double Next::notice() const { return m_noticeSeconds * second / 1000; }

void Next::update(const QVariantMap &download) {
  m_playing = download;
  lookUp();
  prefetch();
}

// The episode after this one, not the progress's own `next`: near the end
// that already names the one after it.
void Next::lookUp() {
  const QString itemId = m_playing.value("itemId").toString();
  const int season = m_playing.value("season").toInt();
  const int number = m_playing.value("episode").toInt();
  if (m_asked || itemId.isEmpty() || (season <= 0 && number <= 0))
    return;
  m_asked = true;
  m_core->get("/api/v1/items/" + Core::segment(itemId) + "/after",
              QUrlQuery{{"season", QString::number(season)}, {"episode", QString::number(number)}},
              this, [this](const Core::Reply &reply) {
                // The core not answering is worth another ask; its answer,
                // even a refusal, stands for this episode.
                if (reply.status == 0) {
                  m_asked = false;
                  return;
                }
                m_episode = reply.json()["next"].toObject().toVariantMap();
                emit changed();
                recompute();
                prefetch();
                // An end that came before the answer.
                if (m_fileEnded && !m_episode.isEmpty()) {
                  m_fileEnded = false;
                  onEnded();
                }
              });
}

// Once this episode is on disk, the next one starts downloading: the copy
// Play would start for it. The core refuses one that does not fit inside the
// disk limit, and that refusal is the answer, not a failure.
void Next::prefetch() {
  if (m_prefetchAsked || m_playing.value("state") != "done" || m_episode.isEmpty() ||
      upcoming(m_episode))
    return;
  if (m_prefetchAgainAt.isValid() && QDateTime::currentDateTime() < m_prefetchAgainAt)
    return;
  m_prefetchAsked = true;
  if (!m_preferences->current().value("prefetch", true).toBool()) {
    m_fetch = Off;
    emit changed();
    return;
  }
  const QVariantMap existing = download();
  if (!existing.isEmpty() && existing.value("state") != "failed")
    return;
  fetchNext(true);
}

void Next::fetchNext(bool prefetch) {
  if (m_episode.isEmpty() || m_fetching)
    return;
  m_fetching = new SourceChoice(m_core, m_downloads, this);
  m_fetching->setItemId(m_playing.value("itemId").toString());
  m_fetching->setSeason(m_episode.value("season").toInt());
  m_fetching->setEpisode(m_episode.value("number").toInt());
  auto settle = [this, prefetch](Fetch outcome) {
    m_fetching->deleteLater();
    m_fetching = nullptr;
    // A failure is the network or a provider, not an answer: the prefetch
    // asks again, while a refusal for room or an empty list stands.
    if (prefetch && outcome == Failed) {
      m_prefetchAgainAt = QDateTime::currentDateTime().addMSecs(prefetchRetry);
      m_prefetchAsked = false;
    }
    m_fetch = outcome;
    m_downloads->refresh();
    emit changed();
  };
  connect(m_fetching, &SourceChoice::changed, this, [this, prefetch, settle] {
    if (!m_fetching->listed() && m_fetching->errorStatus() < 0)
      return;
    if (m_fetching->errorStatus() >= 0 || m_fetching->picked() < 0) {
      settle(m_fetching->errorStatus() >= 0 || !m_fetching->failed().isEmpty() ? Failed : NoCopy);
      return;
    }
    const QJsonObject source =
        QJsonObject::fromVariantMap(m_fetching->sources().at(m_fetching->picked()).toMap());
    QObject::disconnect(m_fetching, &SourceChoice::changed, this, nullptr);
    m_downloads->start(m_playing.value("itemId").toString(), source,
                       m_episode.value("season").toInt(), m_episode.value("number").toInt(),
                       prefetch, this, [settle](const QJsonObject &, int status) {
                         settle(status >= 200 && status < 300 ? Waiting
                                : status == 507             ? NoRoom
                                                            : Failed);
                       });
  });
  m_fetching->load();
}

// The end of the file. A named ending goes on at once; an unnamed end holds
// its last frame and counts down, or waits for a press when the countdown
// is off.
void Next::onEnded() {
  if (m_advancing || m_endedAt.isValid() || !m_opened || !m_mpv)
    return;
  m_endedPosition = m_mpv->position();
  m_fileEnded = true;
  if (!hasNext())
    return;
  const Moment showing = moment(m_marks, m_mpv->position(), m_mpv->duration(), true, notice());
  m_offerStart = showing.action == "next" ? showing.start : m_endedPosition;
  if (showing.action == "next" && showing.credits && grace() > 0) {
    advance();
    return;
  }
  m_endedAt = QDateTime::currentDateTime();
  recompute();
  if (grace() > 0)
    m_countdown.start();
}

void Next::recompute() {
  QString offer;
  bool counting = false;
  double fill = 0;
  int secondsLeft = -1;
  const bool nextAvailable = hasNext();
  if (m_mpv && m_mpv->hasPicture() && !m_advancing) {
    const double countdown = grace();
    if (m_endedAt.isValid() && nextAvailable) {
      offer = "next";
      if (countdown > 0) {
        counting = true;
        const double since = m_endedAt.msecsTo(QDateTime::currentDateTime()) / 1000.0;
        const double played = m_endedPosition - m_offerStart;
        fill = std::clamp((played + since) / (played + countdown), 0.0, 1.0);
        secondsLeft = std::max(0, int(std::ceil(countdown - since)));
      }
    } else {
      const Moment now =
          moment(m_marks, m_mpv->position(), m_mpv->duration(), nextAvailable, notice());
      offer = now.action;
      fill = now.fill;
      m_target = now.end;
      if (offer == "next") {
        // Only credits count down to the next episode; the notice before an
        // unnamed end offers it, and the held last frame counts.
        const double length = now.end - now.start + (now.credits ? 0 : countdown);
        fill = length > 0 ? std::clamp((m_mpv->position() - now.start) / length, 0.0, 1.0) : 0;
        if (countdown > 0 && now.credits)
          secondsLeft = std::max(0, int(std::ceil(now.end - m_mpv->position())));
      }
    }
  }
  const bool offerMoved = offer != m_offer || counting != m_counting;
  const bool fillMoved = fill != m_fill;
  const bool secondsMoved = secondsLeft != m_secondsLeft;
  m_offer = offer;
  m_counting = counting;
  m_fill = fill;
  m_secondsLeft = secondsLeft;
  if (offerMoved)
    emit offerChanged();
  if (fillMoved)
    emit fillChanged();
  if (secondsMoved)
    emit secondsLeftChanged();
}

void Next::skip() {
  if (m_mpv && (m_offer == "intro" || m_offer == "ending"))
    m_mpv->command({"seek", QString::number(m_target, 'f', 3), "absolute+exact"});
}

bool Next::canAdvance() const {
  return !m_advancing && !m_episode.isEmpty() && !upcoming(m_episode);
}

void Next::advance() {
  if (!canAdvance())
    return;
  m_countdown.stop();
  // Credits skipped count as watched before the core's 90%.
  emit watched();
  play(m_episode);
}

// One episode at a time: a second pick while one is starting would start a
// second download.
void Next::play(const QVariantMap &episode) {
  if (upcoming(episode) || (m_choice && m_choice->pending()))
    return;
  m_advancing = true;
  m_starting = episode;
  if (m_mpv && !m_mpv->paused())
    m_mpv->set("pause", true);
  if (m_choice)
    m_choice->deleteLater();
  m_choice = new SourceChoice(m_core, m_downloads, this);
  m_choice->setItemId(m_playing.value("itemId").toString());
  m_choice->setSeason(episode.value("season").toInt());
  m_choice->setEpisode(episode.value("number").toInt());
  m_choice->setProperty("startWhenReady", true);
  connect(m_choice, &SourceChoice::started, this, &Next::next);
  emit changed();
  recompute();
  m_choice->load();
}

void Next::retry() {
  if (!m_choice)
    return;
  if (m_choice->picked() >= 0) {
    m_choice->start();
    return;
  }
  m_choice->setProperty("startWhenReady", true);
  m_choice->load();
}
