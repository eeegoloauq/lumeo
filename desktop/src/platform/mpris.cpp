#include "mpris.h"

// D-Bus adaptors and property publication adapted from Legato.
#include "mpvitem.h"
#include "pins.h"
#include "playback.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QSaveFile>
#include <QUrl>
#include <QPointer>
#include <QThreadPool>
#include <algorithm>
#include <cmath>

namespace {
constexpr auto objectPath = "/org/mpris/MediaPlayer2";
constexpr auto playerInterface = "org.mpris.MediaPlayer2.Player";
constexpr auto serviceName = "org.mpris.MediaPlayer2.lumeo";
constexpr double microsPerSecond = 1000000;
constexpr int artworkPx = 512;
constexpr qint64 maxArtworkBytes = 20 << 20;
quint64 trackSequence = 0;

// Linux media widgets expect square JPEG/PNG art over file: or https:. Writing
// a cropped local JPEG avoids HTTP-only core URLs, pinned TLS errors, WebP gaps
// in Electron consumers, and stretched vertical posters.
QString saveSquareArtwork(const QByteArray &bytes, const QString &dirPath) {
  if (bytes.isEmpty() || bytes.size() > maxArtworkBytes || dirPath.isEmpty())
    return {};
  QBuffer buffer;
  buffer.setData(bytes);
  QImageReader reader(&buffer);
  reader.setAutoTransform(true);
  QImage image = reader.read();
  if (image.isNull() || image.width() <= 0 || image.height() <= 0)
    return {};

  const int side = std::min(image.width(), image.height());
  QImage square = image.copy((image.width() - side) / 2, (image.height() - side) / 2, side, side);
  if (side > artworkPx)
    square = square.scaled(artworkPx, artworkPx, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  if (square.hasAlphaChannel()) {
    QImage opaque(square.size(), QImage::Format_RGB32);
    opaque.fill(Qt::black);
    QPainter painter(&opaque);
    painter.drawImage(0, 0, square);
    square = opaque;
  }

  const QString digest = QString::fromLatin1(
      QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex().left(16));
  const QString path = QDir(dirPath).filePath(QString("artwork-%1.jpg").arg(digest));
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly) || !square.save(&file, "JPEG", 88) || !file.commit())
    return {};
  return path;
}
} // namespace

MprisRoot::MprisRoot(QObject *parent) : QDBusAbstractAdaptor(parent) {}

QString MprisRoot::identity() const {
  return QGuiApplication::applicationDisplayName();
}

QString MprisRoot::desktopEntry() const {
  return QGuiApplication::desktopFileName();
}

Mpris::Mpris(Playback *playback)
    : QDBusAbstractAdaptor(new QObject(playback)), m_playback(playback), m_object(parent()),
      m_artworkDir(QDir::tempPath() + "/lumeo-mpris-XXXXXX") {
  new MprisRoot(m_object);
  auto *mpv = playback->mpv();
  connect(playback, &Playback::changed, this, &Mpris::schedule);
  connect(playback, &Playback::closed, this, [this] { unregisterService(); });
  connect(playback->next(), &::Next::changed, this, &Mpris::schedule);
  for (auto signal : {&MpvItem::pausedChanged, &MpvItem::durationChanged, &MpvItem::volumeChanged,
                      &MpvItem::speedChanged, &MpvItem::seekableChanged, &MpvItem::hasPictureChanged,
                      &MpvItem::endedChanged})
    connect(mpv, signal, this, &Mpris::schedule);
  connect(mpv, &MpvItem::seekFinished, this, [this](double seconds) {
    if (!m_service.isEmpty() && active())
      emit Seeked(qlonglong(seconds * microsPerSecond));
  });
}

Mpris::~Mpris() {
  unregisterService(false);
}

bool Mpris::active() const {
  return m_playback->mediaActive();
}

QString Mpris::playbackStatus() const {
  if (!active())
    return "Stopped";
  const auto *mpv = m_playback->mpv();
  return mpv->paused() || mpv->ended() ? "Paused" : "Playing";
}

QDBusObjectPath Mpris::trackId() const {
  return QDBusObjectPath(QString("/dev/lumeo/lumeo/track/%1").arg(m_track));
}

QVariantMap Mpris::metadata() const {
  if (!active())
    return {};
  const QString title = m_playback->title();
  const QString episode = m_playback->episodeTitle();
  const bool namedEpisode = !episode.isEmpty() && !title.isEmpty();
  QVariantMap values{{"mpris:trackid", QVariant::fromValue(trackId())},
                     {"xesam:title", episode.isEmpty() ? title : episode}};
  // Music-oriented widgets show title + artist (and hide album), so put the
  // series name in xesam:artist and leave album empty to avoid repeating it.
  if (namedEpisode)
    values.insert("xesam:artist", QStringList{title});
  const double duration = m_playback->mpv()->duration();
  if (duration > 0)
    values.insert("mpris:length", qlonglong(duration * microsPerSecond));
  if (!m_artworkFile.isEmpty())
    values.insert("mpris:artUrl", m_artworkFile);
  return values;
}

double Mpris::rate() const {
  return active() ? m_playback->mpv()->speed() : 1.0;
}

void Mpris::setRate(double rate) {
  if (rate == 0)
    Pause();
  else if (active() && rate >= minimumRate() && rate <= maximumRate())
    m_playback->mpv()->set("speed", rate);
}

double Mpris::volume() const {
  return active() ? m_playback->mpv()->volume() / 100 : 0;
}

void Mpris::setVolume(double volume) {
  if (active() && std::isfinite(volume))
    m_playback->mpv()->set("volume", std::clamp(volume, 0.0, 1.0) * 100);
}

qlonglong Mpris::position() const {
  return active() ? qlonglong(m_playback->mpv()->position() * microsPerSecond) : 0;
}

bool Mpris::canGoNext() const {
  return m_playback->mediaHasNext();
}

bool Mpris::canGoPrevious() const {
  return m_playback->mediaHasPrevious();
}

bool Mpris::canSeek() const {
  return m_playback->mediaCanSeek();
}

void Mpris::Next() {
  m_playback->mediaNext();
}

void Mpris::Previous() {
  m_playback->mediaPrevious();
}

void Mpris::Pause() {
  m_playback->mediaSetPaused(true);
}

void Mpris::PlayPause() {
  m_playback->mediaTogglePause();
}

void Mpris::Stop() {
  if (active())
    m_playback->close();
}

void Mpris::Play() {
  m_playback->mediaSetPaused(false);
}

void Mpris::Seek(qlonglong offset) {
  if (!canSeek())
    return;
  const double target = m_playback->mpv()->position() + offset / microsPerSecond;
  if (target > m_playback->mpv()->duration() && canGoNext())
    Next();
  else
    m_playback->mediaSeek(std::clamp(target, 0.0, m_playback->mpv()->duration()));
}

void Mpris::SetPosition(const QDBusObjectPath &track, qlonglong position) {
  if (track == trackId())
    m_playback->mediaSeek(position / microsPerSecond);
}

void Mpris::schedule() {
  if (m_queued)
    return;
  m_queued = true;
  QMetaObject::invokeMethod(this, &Mpris::refresh, Qt::QueuedConnection);
}

void Mpris::updateArtwork(const QString &sourceUrl) {
  if (sourceUrl == m_artworkSource)
    return;
  clearArtwork();
  m_artworkSource = sourceUrl;
  if (sourceUrl.isEmpty() || !m_artworkDir.isValid())
    return;
  const QUrl url(sourceUrl);
  if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https"))
    return;
  m_artworkReply = m_network.get(QNetworkRequest(url));
  Pins::guard(m_artworkReply);
  connect(m_artworkReply, &QNetworkReply::finished, this, &Mpris::artworkFetched);
}

void Mpris::clearArtwork() {
  if (m_artworkReply) {
    QNetworkReply *reply = m_artworkReply;
    m_artworkReply = nullptr;
    disconnect(reply, nullptr, this, nullptr);
    reply->abort();
    reply->deleteLater();
  }
  if (!m_artworkPath.isEmpty()) {
    QFile::remove(m_artworkPath);
    m_artworkPath.clear();
  }
  m_artworkFile.clear();
}

void Mpris::artworkFetched() {
  QNetworkReply *reply = m_artworkReply;
  m_artworkReply = nullptr;
  if (!reply)
    return;
  reply->deleteLater();
  if (reply->error() != QNetworkReply::NoError ||
      reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200 || !active())
    return;
  const QByteArray bytes = reply->readAll();
  if (bytes.isEmpty() || bytes.size() > maxArtworkBytes)
    return;
  const QString expectedSource = m_artworkSource;
  const QString dirPath = m_artworkDir.path();
  QPointer<Mpris> self(this);
  QThreadPool::globalInstance()->start([self, bytes, dirPath, expectedSource] {
    const QString path = saveSquareArtwork(bytes, dirPath);
    if (path.isEmpty())
      return;
    if (!self) {
      QFile::remove(path);
      return;
    }
    QMetaObject::invokeMethod(self, [self, expectedSource, path] {
      if (!self || expectedSource != self->m_artworkSource || !self->active()) {
        QFile::remove(path);
        return;
      }
      if (!self->m_artworkPath.isEmpty() && self->m_artworkPath != path)
        QFile::remove(self->m_artworkPath);
      self->m_artworkPath = path;
      self->m_artworkFile = QUrl::fromLocalFile(path).toString();
      self->schedule();
    }, Qt::QueuedConnection);
  });
}

void Mpris::refresh() {
  m_queued = false;
  if (!active()) {
    unregisterService();
    return;
  }
  if (m_service.isEmpty() || m_trailer != m_playback->trailer()) {
    m_track = ++trackSequence;
    m_trailer = m_playback->trailer();
  }
  if (m_service.isEmpty() && !registerService())
    return;

  updateArtwork(m_playback->mediaArtwork());

  // Position is read on demand. Only discontinuities emit Seeked.
  const QVariantMap properties{{"PlaybackStatus", playbackStatus()}, {"Metadata", metadata()},
                               {"Rate", rate()}, {"Volume", volume()}, {"CanGoNext", canGoNext()},
                               {"CanGoPrevious", canGoPrevious()}, {"CanSeek", canSeek()}};
  QVariantMap changed;
  for (auto it = properties.cbegin(); it != properties.cend(); ++it)
    if (m_published.value(it.key()) != it.value())
      changed.insert(it.key(), it.value());
  m_published = properties;
  if (!changed.isEmpty()) {
    auto signal = QDBusMessage::createSignal(objectPath, "org.freedesktop.DBus.Properties",
                                             "PropertiesChanged");
    signal << QString(playerInterface) << changed << QStringList();
    QDBusConnection::sessionBus().send(signal);
  }
}

bool Mpris::registerService() {
  auto bus = QDBusConnection::sessionBus();
  if (!bus.isConnected() || !bus.registerObject(objectPath, m_object))
    return false;
  const QString instance = QString("%1.instance%2").arg(serviceName).arg(QCoreApplication::applicationPid());
  for (const auto &name : {QString(serviceName), instance}) {
    if (bus.registerService(name)) {
      m_service = name;
      m_playback->setSystemMediaKeys(true);
      return true;
    }
  }
  bus.unregisterObject(objectPath);
  return false;
}

void Mpris::unregisterService(bool updatePlayback) {
  clearArtwork();
  m_artworkSource.clear();
  if (m_service.isEmpty())
    return;
  auto bus = QDBusConnection::sessionBus();
  bus.unregisterObject(objectPath);
  bus.unregisterService(m_service);
  m_service.clear();
  m_published.clear();
  if (updatePlayback)
    m_playback->setSystemMediaKeys(false);
}
