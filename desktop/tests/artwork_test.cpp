#include "artwork.h"
#include "fakecore.h"

#include <QBuffer>
#include <QNetworkAccessManager>
#include <QPainter>
#include <QQuickTextureFactory>
#include <QSignalSpy>
#include <QtTest>

namespace {

QByteArray png(const QSize &size, const QColor &color, const char *format = "PNG") {
  QImage image(size, QImage::Format_ARGB32);
  image.fill(color);
  QBuffer buffer;
  buffer.open(QIODevice::WriteOnly);
  image.save(&buffer, format);
  return buffer.data();
}

struct Fetched {
  QImage image;
  QString error;
};

// Half black, half white: what a blur shows at the edge between them.
QByteArray halves(const QSize &size) {
  QImage image(size, QImage::Format_RGB32);
  image.fill(Qt::black);
  QPainter(&image).fillRect(size.width() / 2, 0, size.width() / 2, size.height(), Qt::white);
  QBuffer buffer;
  buffer.open(QIODevice::WriteOnly);
  image.save(&buffer, "PNG");
  return buffer.data();
}

Fetched fetch(Artwork &provider, const QUrl &url, const QSize &size = {}, const QString &as = {}) {
  std::unique_ptr<QQuickImageResponse> response(
      provider.requestImageResponse(as + QUrl::toPercentEncoding(url.toString()), size));
  QSignalSpy finished(response.get(), &QQuickImageResponse::finished);
  // The app sets no time limit on a request, so a slow runner fails this only
  // past one a person would notice. Seen 2026-11-01 on Windows CI: the first
  // request of a cold process took longer than 5 s.
  if (!finished.wait(25000))
    return {QImage(), "no answer"};
  std::unique_ptr<QQuickTextureFactory> texture(response->textureFactory());
  return {texture ? texture->image() : QImage(), response->errorString()};
}

} // namespace

class ArtworkTest : public QObject {
  Q_OBJECT

  std::unique_ptr<FakeCore> fake;

  QUrl at(const QString &path) const { return fake->address().resolved(QUrl(path)); }

private slots:
  void init() {
    Artwork::clearCache();
    fake = std::make_unique<FakeCore>();
    QVERIFY(fake->listen());
    Artwork::retryDelays = {20, 20, 20};
    Artwork::againEvery = 20;
  }

  void cachedArtworkServesFromMemoryWithoutRefetching() {
    fake->file("/art/cached", png({120, 180}, Qt::blue, "JPEG"), "image/jpeg");
    Artwork provider(false, true);
    QCOMPARE(fetch(provider, at("/art/cached"), {120, 0}).image.size(), QSize(120, 180));
    QCOMPARE(fake->requests().size(), 1);
    QCOMPARE(fetch(provider, at("/art/cached"), {120, 0}).image.size(), QSize(120, 180));
    QCOMPARE(fake->requests().size(), 1);
  }

  // Posters arrive about 660 px wide and are drawn at 160; at full size a
  // page of shelves holds hundreds of megabytes.
  void artworkIsDecodedAtTheSizeItIsDrawn() {
    // As the core serves most of it.
    fake->file("/art/poster", png({300, 450}, Qt::red, "JPEG"), "image/jpeg");
    Artwork provider(false, true);
    QCOMPARE(fetch(provider, at("/art/poster"), {176, 0}).image.size(), QSize(176, 264));
    QCOMPARE(fetch(provider, at("/art/poster"), {}).image.size(), QSize(300, 450));
    QCOMPARE(fetch(provider, at("/art/poster"), {600, 0}).image.size(), QSize(300, 450));
  }

  // Seen 2026-10-25: posters in WebP stayed blank cards where Qt had no
  // plugin for it.
  void artworkInWebPIsDecoded() {
    fake->file("/art/webp", png({30, 45}, Qt::red, "WEBP"), "image/webp");
    Artwork provider(false, true);
    QCOMPARE(fetch(provider, at("/art/webp")).image.size(), QSize(30, 45));
  }

  void anImageTheCoreCouldNotFetchIsAskedForAgain() {
    fake->answer("GET", "/art/slow", 503);
    // Once the first request has had its 503.
    connect(fake.get(), &FakeCore::requested, this, [this] {
      QTimer::singleShot(0, this, [this] {
        fake->file("/art/slow", png({30, 45}, Qt::red), "image/png");
      });
    });
    Artwork provider(false, true);
    const Fetched fetched = fetch(provider, at("/art/slow"));
    QCOMPARE(fetched.image.size(), QSize(30, 45));
    QCOMPARE(fake->requests().size(), 2);
  }

  void aMissingImageIsFinal() {
    fake->answer("GET", "/art/missing", 404);
    Artwork provider(false, true);
    QVERIFY(!fetch(provider, at("/art/missing")).error.isEmpty());
    QTest::qWait(60);
    QCOMPARE(fake->requests().size(), 1);
  }

  // A line down for longer than the first retries left a poster blank for
  // as long as its page stayed made, Home all session.
  void anImageIsAskedForUntilTheCoreHasIt() {
    fake->answer("GET", "/art/down", 502);
    const int failing = 3 + Artwork::retryDelays.size();
    connect(fake.get(), &FakeCore::requested, this, [this, failing] {
      if (fake->requests().size() == failing)
        QTimer::singleShot(0, this, [this] {
          fake->file("/art/down", png({30, 45}, Qt::red), "image/png");
        });
    });
    Artwork provider(false, true);
    QCOMPARE(fetch(provider, at("/art/down")).image.size(), QSize(30, 45));
    QCOMPARE(fake->requests().size(), failing + 1);
  }

  void anImageNoLongerWantedIsNotAskedForAgain() {
    fake->answer("GET", "/art/gone", 502);
    Artwork provider(false, true);
    std::unique_ptr<QQuickImageResponse> response(provider.requestImageResponse(
        QUrl::toPercentEncoding(at("/art/gone").toString()), {}));
    QTRY_VERIFY(fake->requests().size() > 1 + Artwork::retryDelays.size());
    response->cancel();
    QTest::qWait(2 * Artwork::againEvery);
    const qsizetype asked = fake->requests().size();
    QTest::qWait(2 * Artwork::againEvery);
    QCOMPARE(fake->requests().size(), asked);
  }

  // Qt deletes a response only after its finished, cancelled or not; a
  // cancel that never finished kept every poster scrolled past mid-request.
  void aCancelDuringTheRequestFinishes() {
    fake->hold("GET", "/art/held");
    Artwork provider(false, true);
    std::unique_ptr<QQuickImageResponse> response(provider.requestImageResponse(
        QUrl::toPercentEncoding(at("/art/held").toString()), {}));
    QSignalSpy finished(response.get(), &QQuickImageResponse::finished);
    QTRY_COMPARE(fake->requests().size(), 1);
    response->cancel();
    QVERIFY(finished.wait());
    QVERIFY(!response->errorString().isEmpty());
    QTest::qWait(2 * Artwork::retryDelays.first());
    QCOMPARE(fake->requests().size(), 1);
  }

  void aCancelDuringThePauseFinishes() {
    fake->answer("GET", "/art/down", 502);
    // Long enough that the cancel lands in it; cancelled, never waited out.
    Artwork::retryDelays = {60000};
    Artwork provider(false, true);
    std::unique_ptr<QQuickImageResponse> response(provider.requestImageResponse(
        QUrl::toPercentEncoding(at("/art/down").toString()), {}));
    QSignalSpy finished(response.get(), &QQuickImageResponse::finished);
    // The provider's manager is a child of the application; its finished
    // comes just before the response sees the 502 and starts the pause.
    bool answered = false;
    QObject guard;
    for (auto *network : qApp->findChildren<QNetworkAccessManager *>())
      connect(network, &QNetworkAccessManager::finished, &guard, [&answered] { answered = true; });
    QTRY_VERIFY(answered);
    response->cancel();
    QVERIFY(finished.wait());
    QVERIFY(!response->errorString().isEmpty());
    QCOMPARE(fake->requests().size(), 1);
  }

  // A still with a frame of the file to stand in gives up instead.
  void aStillsRetriesStop() {
    fake->answer("GET", "/art/down", 502);
    Artwork provider(false, false);
    QVERIFY(!fetch(provider, at("/art/down")).error.isEmpty());
    QCOMPARE(fake->requests().size(), 1 + Artwork::retryDelays.size());
  }

  // An unwatched episode's still is blurred as it is decoded, at the size
  // it is drawn, not by an effect on every frame it is shown.
  void aStillIsBlurredAsItIsDecoded() {
    fake->file("/art/still", halves({400, 100}), "image/png");
    Artwork provider(false, false);
    QCOMPARE(qGray(fetch(provider, at("/art/still"), {200, 0}).image.pixel(98, 25)), 0);
    const QImage blurred = fetch(provider, at("/art/still"), {200, 0}, "blur/").image;
    QCOMPARE(blurred.size(), QSize(200, 50));
    const int edge = qGray(blurred.pixel(98, 25));
    QVERIFY2(edge > 60 && edge < 128, qPrintable(QString::number(edge)));
    // Far from the edge, and at the picture's own edges, nothing fades.
    QCOMPARE(blurred.pixel(0, 0), qRgb(0, 0, 0));
    QCOMPARE(blurred.pixel(199, 49), qRgb(255, 255, 255));
  }

  // A frame of the file on disk stands in for a still, blurred the same.
  void aFrameOnDiskIsBlurredToo() {
    QTemporaryDir folder;
    QFile frame(folder.filePath("frame.png"));
    QVERIFY(frame.open(QIODevice::WriteOnly));
    frame.write(halves({200, 50}));
    frame.close();
    Artwork provider(false, false);
    const QImage blurred = fetch(provider, QUrl::fromLocalFile(frame.fileName()), {}, "blur/").image;
    QCOMPARE(blurred.size(), QSize(200, 50));
    QVERIFY(qGray(blurred.pixel(98, 25)) > 60);
    QCOMPARE(fake->requests().size(), 0);
  }

  // Some titles ship a card drawn dark for a light poster, which disappears
  // on our ground; the shape is the design, only the ink changes.
  void aBlackTitleCardComesBackWhite() {
    fake->file("/art/logo", png({40, 20}, Qt::black), "image/png");
    Artwork provider(true, true);
    const QImage logo = fetch(provider, at("/art/logo")).image;
    QCOMPARE(logo.pixelColor(10, 10), QColor(Qt::white));
  }

  void whiteLetteringAndADarkButColouredMarkKeepTheirColours() {
    QImage image({40, 20}, QImage::Format_ARGB32);
    image.fill(Qt::white);
    QVERIFY(!Artwork::needsInk(image));
    // Masters of the Universe's card measures 0.28.
    image.fill(QColor(110, 60, 20));
    QVERIFY(!Artwork::needsInk(image));
    image.fill(QColor(20, 20, 20));
    QVERIFY(Artwork::needsInk(image));
  }

  void transparentPixelsAreNotPartOfTheMark() {
    QImage image({40, 20}, QImage::Format_ARGB32);
    image.fill(QColor(0, 0, 0, 0));
    for (int x = 0; x < 40; ++x)
      image.setPixelColor(x, 10, Qt::white);
    QVERIFY(!Artwork::needsInk(image));
  }

  void copyLuminanceMeasuresOnlyTheLeftCopyZone() {
    QImage image({640, 360}, QImage::Format_RGB32);
    image.fill(Qt::black);
    QCOMPARE(Artwork::copyLuminance(image), 0.0);
    image.fill(Qt::white);
    QCOMPARE(Artwork::copyLuminance(image), 1.0);

    // Bright right half does not raise a dark copy zone.
    image.fill(Qt::black);
    for (int y = 0; y < image.height(); ++y)
      for (int x = image.width() / 2; x < image.width(); ++x)
        image.setPixelColor(x, y, Qt::white);
    QVERIFY(Artwork::copyLuminance(image) < 0.05);

    // White left copy zone reads bright even with a small dark silhouette.
    image.fill(Qt::black);
    for (int y = 0; y < image.height(); ++y)
      for (int x = 0; x < image.width() / 2; ++x)
        image.setPixelColor(x, y, Qt::white);
    for (int y = int(0.75 * image.height()); y < image.height(); ++y)
      for (int x = 0; x < int(0.15 * image.width()); ++x)
        image.setPixelColor(x, y, Qt::black);
    QVERIFY(Artwork::copyLuminance(image) > 0.95);
  }

  void bannerToneIsRecordedOnlyForLargeUnblurredArtwork() {
    ArtworkTone::clear();
    fake->file("/art/banner", png({640, 360}, Qt::white), "image/png");
    fake->file("/art/poster", png({200, 300}, Qt::white), "image/png");
    fake->file("/art/still", png({640, 360}, Qt::white), "image/png");
    fake->file("/art/logo", png({640, 360}, Qt::white), "image/png");

    Artwork art(false, true);
    Artwork still(false, false);
    Artwork logo(true, true);

    QSignalSpy spy(ArtworkTone::instance(), &ArtworkTone::measured);
    const QUrl bannerUrl = at("/art/banner");
    QVERIFY(!fetch(art, bannerUrl).image.isNull());
    QVERIFY(ArtworkTone::instance()->luminance(bannerUrl.toString()) > 0.95);
    QCOMPARE(spy.count(), 1);

    // Small posters, blurred banners, stills, and logos do not record tone.
    QVERIFY(!fetch(art, at("/art/poster")).image.isNull());
    QVERIFY(!fetch(art, at("/art/banner"), {}, "blur/").image.isNull());
    QVERIFY(!fetch(still, at("/art/still")).image.isNull());
    QVERIFY(!fetch(logo, at("/art/logo")).image.isNull());
    QCOMPARE(spy.count(), 1);
    QCOMPARE(ArtworkTone::instance()->luminance(at("/art/poster").toString()), 0.0);
    QCOMPARE(ArtworkTone::instance()->luminance(at("/art/still").toString()), 0.0);
    QCOMPARE(ArtworkTone::instance()->luminance(at("/art/logo").toString()), 0.0);
  }
};

QTEST_MAIN(ArtworkTest)
#include "artwork_test.moc"
