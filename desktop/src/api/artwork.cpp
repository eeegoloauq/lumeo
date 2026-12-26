#include "artwork.h"
#include "folders.h"
#include "pins.h"

#include <QBasicTimer>
#include <QBuffer>
#include <QCache>
#include <QCoreApplication>
#include <QFile>
#include <QImageReader>
#include <QJSEngine>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QNetworkDiskCache>
#include <QNetworkReply>
#include <QPainter>
#include <QQmlEngine>
#include <QThreadPool>
#include <QTimerEvent>

#include <algorithm>
#include <vector>

QList<int> Artwork::retryDelays{2000, 6000, 20000};
int Artwork::againEvery = 60000;

namespace {

// Bounded in-memory cache of decoded artwork (48 MiB), keyed by
// (ink, blur, requestedSize, url) so switching tabs/pages serves posters
// instantly without HTTP round-trips or CPU JPEG/WebP re-decoding.
QMutex &imageCacheMutex() {
  static QMutex mutex;
  return mutex;
}

QCache<QString, QImage> &imageCache() {
  static QCache<QString, QImage> cache(48 * 1024 * 1024);
  return cache;
}

QString cacheKey(bool ink, bool blur, const QSize &requested, const QUrl &url) {
  return QStringLiteral("%1:%2:%3x%4:%5")
      .arg(ink ? 1 : 0)
      .arg(blur ? 1 : 0)
      .arg(requested.width())
      .arg(requested.height())
      .arg(url.toString());
}

QNetworkAccessManager *sharedArtworkNetwork() {
  static QPointer<QNetworkAccessManager> s_network;
  if (!s_network) {
    s_network = new QNetworkAccessManager(QCoreApplication::instance());
    const QString dir = Folders::cache();
    if (!dir.isEmpty()) {
      auto *disk = new QNetworkDiskCache(s_network);
      disk->setCacheDirectory(dir + "/artwork-http");
      disk->setMaximumCacheSize(128LL * 1024 * 1024);
      s_network->setCache(disk);
    }
  }
  return s_network;
}

// The largest size within [requested] that keeps [original]'s shape, a side
// left out following the other, and never larger than the original.
QSize fitted(const QSize &original, const QSize &requested) {
  if (!original.isValid() || (requested.width() <= 0 && requested.height() <= 0))
    return original;
  const int unbounded = 1 << 20;
  const QSize bound(requested.width() > 0 ? requested.width() : unbounded,
                    requested.height() > 0 ? requested.height() : unbounded);
  const QSize size = original.scaled(bound, Qt::KeepAspectRatio);
  return size.width() < original.width() ? size : original;
}

// One pass of a box blur along [count] pixels [step] apart, the edge
// pixels standing in for those past them. Premultiplied, so a soft edge
// averages without darkening.
void boxPass(QRgb *first, int count, qsizetype step, int radius, std::vector<QRgb> &line) {
  line.resize(count);
  for (int i = 0; i < count; ++i)
    line[i] = first[i * step];
  const auto at = [&line, count](int i) { return line[std::clamp(i, 0, count - 1)]; };
  int a = 0, r = 0, g = 0, b = 0;
  for (int i = -radius; i <= radius; ++i) {
    const QRgb pixel = at(i);
    a += qAlpha(pixel), r += qRed(pixel), g += qGreen(pixel), b += qBlue(pixel);
  }
  const int width = 2 * radius + 1;
  const auto mean = [width](int sum) { return (sum + width / 2) / width; };
  for (int i = 0; i < count; ++i) {
    first[i * step] = qRgba(mean(r), mean(g), mean(b), mean(a));
    const QRgb out = at(i - radius), in = at(i + radius + 1);
    a += qAlpha(in) - qAlpha(out), r += qRed(in) - qRed(out);
    g += qGreen(in) - qGreen(out), b += qBlue(in) - qBlue(out);
  }
}

// Three box passes each way, close to a Gaussian, with a radius in
// proportion to the width: the same blur at every size a still is drawn.
QImage blurred(const QImage &source) {
  QImage image = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
  const int radius = std::max(1, image.width() / 40);
  auto *pixels = reinterpret_cast<QRgb *>(image.bits());
  const qsizetype stride = image.bytesPerLine() / sizeof(QRgb);
  std::vector<QRgb> line;
  for (int pass = 0; pass < 3; ++pass) {
    for (int y = 0; y < image.height(); ++y)
      boxPass(pixels + y * stride, image.width(), 1, radius, line);
    for (int x = 0; x < image.width(); ++x)
      boxPass(pixels + x, image.height(), stride, radius, line);
  }
  return image;
}

struct Decoded {
  QImage image;
  double tone = -1.0;
};

Decoded decode(const QByteArray &bytes, const QSize &requested, bool ink, bool blur, bool measure) {
  QBuffer buffer;
  buffer.setData(bytes);
  QImageReader reader(&buffer);
  reader.setAutoTransform(true);
  reader.setScaledSize(fitted(reader.size(), requested));
  QImage image = reader.read();
  if (blur && !image.isNull())
    return {blurred(image), -1.0};
  if (ink && !image.isNull() && Artwork::needsInk(image)) {
    // The shape is the design; only the ink changes.
    image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&image);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(image.rect(), Qt::white);
    return {image, -1.0};
  }
  const double tone = measure && !image.isNull() && image.width() >= 480
                          ? Artwork::copyLuminance(image)
                          : -1.0;
  return {image, tone};
}

// Fetched on the GUI thread, where the network lives, and decoded off it.
class Response : public QQuickImageResponse {
public:
  Response(QNetworkAccessManager *network, const QUrl &url, const QSize &requested, bool ink,
           bool patient, bool blur)
      : m_network(network), m_url(url), m_requested(requested), m_ink(ink), m_patient(patient),
        m_blur(blur) {}

  void fetch() {
    const QString key = cacheKey(m_ink, m_blur, m_requested, m_url);
    {
      QMutexLocker lock(&imageCacheMutex());
      if (const QImage *hit = imageCache().object(key)) {
        m_image = *hit;
        emit finished();
        return;
      }
    }
    if (m_url.isLocalFile()) {
      QPointer<Response> self(this);
      const QString path = m_url.toLocalFile();
      QThreadPool::globalInstance()->start([self, path] {
        QFile file(path);
        const QByteArray bytes = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        if (self)
          QMetaObject::invokeMethod(self, [self, bytes] {
            if (self)
              self->decodeAndFinish(bytes);
          }, Qt::QueuedConnection);
      });
      return;
    }
    if (!m_network) {
      fail("no network");
      return;
    }
    m_reply = m_network->get(QNetworkRequest(m_url));
    Pins::guard(m_reply);
    connect(m_reply, &QNetworkReply::finished, this, &Response::fetched);
  }

  QQuickTextureFactory *textureFactory() const override {
    return QQuickTextureFactory::textureFactoryForImage(m_image);
  }
  QString errorString() const override { return m_error; }

  // Qt deletes a response only once it has emitted finished, cancelled or
  // not, so every way out of a cancel ends in finished.
  void cancel() override {
    QMetaObject::invokeMethod(this, [this] {
      m_cancelled = true;
      if (m_reply) {
        m_reply->abort(); // fetched() finishes
      } else if (m_pause.isActive()) {
        m_pause.stop();
        fail("cancelled");
      }
      // Otherwise it is decoding, and finishes when that is done, or it has
      // finished already.
    }, Qt::QueuedConnection);
  }

protected:
  void timerEvent(QTimerEvent *event) override {
    if (event->id() != m_pause.id())
      return QQuickImageResponse::timerEvent(event);
    m_pause.stop();
    fetch();
  }

private:
  void fetched() {
    // Cleared now, not when it is deleted: cancel() tells a request in
    // flight by it.
    QNetworkReply *reply = m_reply;
    m_reply = nullptr;
    reply->deleteLater();
    if (m_cancelled) {
      fail("cancelled");
      return;
    }
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 200) {
      decodeAndFinish(reply->readAll());
      return;
    }
    const bool again = status == 0 || status >= 500;
    const bool retried = m_attempt == Artwork::retryDelays.size();
    if (!again || (retried && !m_patient)) {
      fail(status ? QString("HTTP %1").arg(status) : reply->errorString());
      return;
    }
    // Cancelled when no Image wants it any more, which ends this.
    const int pause = retried ? Artwork::againEvery : Artwork::retryDelays.at(m_attempt++);
    m_pause.start(std::chrono::milliseconds(pause), this);
  }

  void decodeAndFinish(const QByteArray &bytes) {
    // Continued here only while this response is alive, which a test
    // holding one of its own may end first.
    const bool measure = !m_ink && !m_blur && m_patient;
    const QString url = m_url.toString();
    QPointer<Response> self(this);
    const QSize requested = m_requested;
    const bool ink = m_ink, blur = m_blur;
    QThreadPool::globalInstance()->start([self, bytes, requested, ink, blur, measure, url] {
      const Decoded decoded = decode(bytes, requested, ink, blur, measure);
      if (self)
        QMetaObject::invokeMethod(self, [self, url, decoded] {
          if (!self)
            return;
          if (decoded.image.isNull()) {
            self->fail("not an image");
            return;
          }
          if (decoded.tone >= 0.0)
            ArtworkTone::record(url, decoded.tone);
          {
            const qsizetype bytes = std::max<qsizetype>(1, decoded.image.sizeInBytes());
            QMutexLocker lock(&imageCacheMutex());
            if (bytes <= imageCache().maxCost())
              imageCache().insert(cacheKey(self->m_ink, self->m_blur, self->m_requested, self->m_url),
                                  new QImage(decoded.image), int(bytes));
          }
          self->m_image = decoded.image;
          emit self->finished();
        }, Qt::QueuedConnection);
    });
  }

  void fail(const QString &why) {
    m_error = why;
    emit finished();
  }

  QPointer<QNetworkAccessManager> m_network;
  QUrl m_url;
  QSize m_requested;
  bool m_ink;
  bool m_patient;
  bool m_blur;
  QPointer<QNetworkReply> m_reply;
  QBasicTimer m_pause;
  int m_attempt = 0;
  bool m_cancelled = false;
  QImage m_image;
  QString m_error;
};

} // namespace

Artwork::Artwork(bool ink, bool patient)
    : m_ink(ink), m_patient(patient), m_network(sharedArtworkNetwork()) {}

void Artwork::clearCache() {
  QMutexLocker lock(&imageCacheMutex());
  imageCache().clear();
}

void Artwork::install(QQmlEngine *engine) {
  engine->addImageProvider("artwork", new Artwork(false, true));
  engine->addImageProvider("logo", new Artwork(true, true));
  engine->addImageProvider("still", new Artwork(false, false));
}

QQuickImageResponse *Artwork::requestImageResponse(const QString &id, const QSize &requestedSize) {
  // The address is percent-encoded, so a "/" before it is ours.
  const bool blur = id.startsWith("blur/");
  const QString address = blur ? id.mid(5) : id;
  auto *response = new Response(m_network, QUrl(QUrl::fromPercentEncoding(address.toUtf8())),
                                requestedSize, m_ink, m_patient, blur);
  // Qt may ask from its image thread; the request is made on the GUI's.
  response->moveToThread(QCoreApplication::instance()->thread());
  QMetaObject::invokeMethod(response, [response] { response->fetch(); }, Qt::QueuedConnection);
  return response;
}

// Measured against real Cinemeta artwork: a black mark lands near 0.02, a
// dark but coloured one (Masters of the Universe) at 0.28, which must keep
// its colours, and ordinary white lettering above 0.6.
bool Artwork::needsInk(const QImage &logo) {
  // Straight alpha: premultiplied, every softened edge reads darker than it
  // is and drags the mean down.
  const QImage image = logo.convertToFormat(QImage::Format_ARGB32);
  double sum = 0;
  qint64 counted = 0;
  for (int y = 0; y < image.height(); ++y) {
    const auto *row = reinterpret_cast<const QRgb *>(image.constScanLine(y));
    // Every eighth pixel is plenty to tell white lettering from black.
    for (int x = y % 8; x < image.width(); x += 8) {
      if (qAlpha(row[x]) < 128)
        continue;
      sum += 0.2126 * qRed(row[x]) + 0.7152 * qGreen(row[x]) + 0.0722 * qBlue(row[x]);
      ++counted;
    }
  }
  return counted > 0 && sum / counted / 255 < 0.18;
}

double Artwork::copyLuminance(const QImage &image) {
  if (image.isNull())
    return 0.0;
  constexpr int cols = 24;
  constexpr int rows = 16;
  const int w = image.width();
  const int h = image.height();
  std::vector<double> samples;
  samples.reserve(cols * rows);
  for (int row = 0; row < rows; ++row) {
    const double fy = 0.30 + (0.88 - 0.30) * (row + 0.5) / rows;
    const int y = std::clamp(int(fy * h), 0, h - 1);
    for (int col = 0; col < cols; ++col) {
      const double fx = 0.02 + (0.44 - 0.02) * (col + 0.5) / cols;
      const int x = std::clamp(int(fx * w), 0, w - 1);
      const QColor c = image.pixelColor(x, y);
      samples.push_back(0.2126 * c.redF() + 0.7152 * c.greenF() + 0.0722 * c.blueF());
    }
  }
  const size_t idx = size_t(0.80 * (samples.size() - 1));
  std::nth_element(samples.begin(), samples.begin() + ptrdiff_t(idx), samples.end());
  return samples[idx];
}

ArtworkTone::ArtworkTone(QObject *parent) : QObject(parent) {}

ArtworkTone *ArtworkTone::instance() {
  static QPointer<ArtworkTone> s_instance;
  if (!s_instance)
    s_instance = new ArtworkTone(QCoreApplication::instance());
  return s_instance;
}

ArtworkTone *ArtworkTone::create(QQmlEngine *, QJSEngine *jsEngine) {
  ArtworkTone *tone = instance();
  QJSEngine::setObjectOwnership(tone, QJSEngine::CppOwnership);
  return tone;
}

double ArtworkTone::luminance(const QString &url) const {
  return m_tones.value(url, 0.0);
}

void ArtworkTone::record(const QString &url, double luminance) {
  if (url.isEmpty())
    return;
  ArtworkTone *tone = instance();
  const auto existing = tone->m_tones.constFind(url);
  if (existing != tone->m_tones.constEnd()) {
    if (qFuzzyCompare(existing.value() + 1.0, luminance + 1.0))
      return;
    tone->m_tones[url] = luminance;
    emit tone->measured(url, luminance);
    return;
  }
  while (tone->m_order.size() >= maxEntries)
    tone->m_tones.remove(tone->m_order.takeFirst());
  tone->m_order.append(url);
  tone->m_tones.insert(url, luminance);
  emit tone->measured(url, luminance);
}

void ArtworkTone::clear() {
  ArtworkTone *tone = instance();
  tone->m_tones.clear();
  tone->m_order.clear();
}
