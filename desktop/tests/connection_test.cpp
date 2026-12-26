#include "core.h"
#include "coreconnection.h"
#include "fakecore.h"
#include "folders.h"
#include "pins.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QHttpServer>
#include <QHttpServerResponse>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslServer>
#include <QTemporaryDir>
#include <QtTest>

class ConnectionTest : public QObject {
  Q_OBJECT

  QTemporaryDir temporary;

  void write(const QString &path, const QJsonObject &object) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write(QJsonDocument(object).toJson()) > 0);
  }

  static QJsonObject server(const QString &address = "https://lumeo.example.com",
                            const QString &token = "ABCDEFGHIJKLMNOPQRSTUVW234") {
    return {{"address", address}, {"token", token}, {"deviceId", "laptop"}};
  }

  // One full server, in use.
  static QJsonObject saved() {
    return {{"servers", QJsonArray{server()}}, {"use", "https://lumeo.example.com"}};
  }

  // Longer than the request's own transfer timeout, so a slow runner's
  // handshake fails the test only when it would fail the app too.
  static constexpr int answered = 25000;

  QSslConfiguration original = QSslConfiguration::defaultConfiguration();
  QSslCertificate certificate;
  QSslKey key;

  // Serves [server] over TLS with the test's certificate, which this process
  // does not trust until trust(); its address, by number: Windows resolves
  // localhost to ::1 first and takes seconds to give up on a port nobody
  // listens to there.
  QString serveTLS(QHttpServer &server) { return serveTLS(server, certificate, key); }
  QString serveTLS(QHttpServer &server, const QSslCertificate &identity, const QSslKey &secret) {
    QSslConfiguration serverTLS = original;
    serverTLS.setLocalCertificate(identity);
    serverTLS.setPrivateKey(secret);
    serverTLS.setPeerVerifyMode(QSslSocket::VerifyNone);
    auto *listener = new QSslServer(&server);
    listener->setSslConfiguration(serverTLS);
    if (!listener->listen(QHostAddress::LocalHost) || !server.bind(listener))
      return {};
    return QString("https://127.0.0.1:%1").arg(listener->serverPort());
  }

  void trust() {
    QSslConfiguration trusted = original;
    trusted.addCaCertificate(certificate);
    QSslConfiguration::setDefaultConfiguration(trusted);
  }

  // A paired device as a server answers it, with [proof] of the code when
  // the device sent one.
  static QHttpServerResponse pairedAnswer(const QString &proof = {}) {
    QJsonObject answer{{"token", "ABCDEFGHIJKLMNOPQRSTUVW234"}, {"device", QJsonObject{{"id", "laptop"}}}};
    if (!proof.isEmpty())
      answer["proof"] = proof;
    return QHttpServerResponse(answer, QHttpServerResponse::StatusCode::Created);
  }

  // The proofs of pairingCode over the test's certificate, as the core
  // works them out (core/internal/api/proof.go): the same numbers on
  // both sides, or no device pairs with a core's own certificate.
  static constexpr const char *pairingCode = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
  static constexpr const char *deviceProof = "5a8a166afdc7fd54a903320fb4362c6015731eecbad674e1ce72b148433fbce1";
  static constexpr const char *serverProof = "3ab5f6be8cff376ec7cfe5eb563db0dfbfd558f5ccfb135c3be9e6798996adf5";

  // A core with its own certificate, the test's: it pairs a device that
  // proves the code over it, answering with its own proof, and keeps what it
  // was sent in [received].
  QString ownCertificateCore(QHttpServer &server, QJsonObject &received) {
    server.route("/api/v1/pair", QHttpServerRequest::Method::Post, [&received](const QHttpServerRequest &request) {
      received = QJsonDocument::fromJson(request.body()).object();
      if (received.value("proof").toString() != deviceProof)
        return QHttpServerResponse(QHttpServerResponse::StatusCode::Unauthorized);
      return pairedAnswer(serverProof);
    });
    server.route("/healthz", [] { return QHttpServerResponse(QHttpServerResponse::StatusCode::Unauthorized); });
    return serveTLS(server);
  }

private slots:
  void initTestCase() {
    QFile identity(LUMEO_TEST_TLS);
    QVERIFY(identity.open(QIODevice::ReadOnly));
    const QByteArray pem = identity.readAll();
    certificate = QSslCertificate(pem);
    key = QSslKey(pem, QSsl::Rsa);
    QVERIFY(!certificate.isNull());
    QVERIFY(!key.isNull());
  }

  void init() {
    qunsetenv("LUMEO_CORE");
  }

  void cleanup() { QSslConfiguration::setDefaultConfiguration(original); }

  void pairingRequiresAnHTTPSOriginBeforeSendingAnything() {
    CoreConnection connection(temporary.filePath("invalid.json"));
    for (const QString &address : {"http://example.com", "https://user:secret@example.com", "https://example.com/api", "https://example.com?query", "https://example.com#fragment"}) {
      connection.pair(address, "one-time-code", "Laptop");
      QVERIFY(!connection.error().isEmpty());
      QVERIFY(!connection.busy());
      QVERIFY(!connection.restartNeeded());
    }
    QCOMPARE(CoreConnection::origin(" https://lumeo.example.com/ "), QUrl("https://lumeo.example.com"));
  }

  // Every full server paired with stays saved with its own credential, and
  // choosing one changes only the next launch.
  void switchingKeepsCredentialsPrivateAndOnlyChangesTheNextLaunch() {
    const QString path = temporary.filePath("switch/core.json");
    const QString other = "https://other.example.com";
    QJsonObject two = saved();
    two["servers"] = QJsonArray{server(), server(other, "ZYXWVUTSRQPONMLKJIHGFEDCBA")};
    write(path, two);
    CoreConnection connection(path);
    QCOMPARE(connection.selected(), QString("https://lumeo.example.com"));
    QCOMPARE(connection.servers().size(), 2);
    QVERIFY(!connection.restartNeeded());
    connection.use(other);
    QCOMPARE(connection.selected(), other);
    QVERIFY(connection.restartNeeded());
    QCOMPARE(CoreConnection::inUse(CoreConnection::read(path)), server(other, "ZYXWVUTSRQPONMLKJIHGFEDCBA"));
#ifndef Q_OS_WIN
    const auto permissions = QFile::permissions(path);
    QVERIFY(!(permissions & (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther)));
#endif
    connection.use("https://lumeo.example.com");
    QVERIFY(!connection.restartNeeded());
    connection.forget(other);
    QCOMPARE(CoreConnection::read(path), saved());
    QVERIFY(!connection.restartNeeded());
    connection.forget("https://lumeo.example.com");
    QVERIFY(CoreConnection::read(path).isEmpty());
    QVERIFY(connection.selected().isEmpty());
    QVERIFY(connection.restartNeeded());
  }

  // core.json from before several servers were saved held one, used when
  // it was enabled.
  void aConnectionFromBeforeSeveralIsAListOfItsOne() {
    const QString path = temporary.filePath("one/core.json");
    QJsonObject one = server();
    one["enabled"] = true;
    write(path, one);
    QCOMPARE(CoreConnection::read(path), saved());
    one["enabled"] = false;
    write(path, one);
    QCOMPARE(CoreConnection::read(path), (QJsonObject{{"servers", QJsonArray{server()}}}));
  }

  void theSavedCredentialNeverFollowsAnEnvironmentOverride() {
    const QByteArray previous = qgetenv("XDG_CONFIG_HOME");
    qputenv("XDG_CONFIG_HOME", temporary.filePath("startup").toUtf8());
#ifdef Q_OS_WIN
    const QByteArray appData = qgetenv("APPDATA");
    qputenv("APPDATA", temporary.filePath("startup").toUtf8());
#endif
    write(CoreConnection::file(), saved());
    {
      Core core;
      QCOMPARE(core.address(), QUrl("https://lumeo.example.com"));
      QCOMPARE(core.headers(), QStringList{"Authorization: Bearer ABCDEFGHIJKLMNOPQRSTUVW234"});
    }
    qputenv("LUMEO_CORE", "https://another.example.com");
    {
      Core core;
      QCOMPARE(core.address(), QUrl("https://another.example.com"));
      QVERIFY(core.headers().isEmpty());
      CoreConnection connection(CoreConnection::file());
      QVERIFY(connection.overridden());
    }
    qunsetenv("LUMEO_CORE");
    qputenv("XDG_CONFIG_HOME", previous);
#ifdef Q_OS_WIN
    qputenv("APPDATA", appData);
#endif
  }

  void aFailedSaveKeepsThePreviousConnection() {
    const QString path = temporary.filePath("unwritable/core.json");
    QJsonObject two = saved();
    two["servers"] = QJsonArray{server(), server("https://other.example.com")};
    write(path, two);
    CoreConnection connection(path);
    QVERIFY(QFile::remove(path));
    QVERIFY(QDir().mkpath(path));
    connection.use("https://other.example.com");
    QVERIFY(!connection.error().isEmpty());
    QCOMPARE(connection.selected(), QString("https://lumeo.example.com"));
    QVERIFY(!connection.restartNeeded());
  }

  void pairingOverVerifiedTLSStoresOnlyTheIssuedDeviceCredential() {
    QHttpServer server;
    const QString address = serveTLS(server);
    QVERIFY(!address.isEmpty());
    bool redirect = false;
    bool stolen = false;
    QJsonObject received;
    server.route("/api/v1/pair", QHttpServerRequest::Method::Post,
                 [&](const QHttpServerRequest &request) {
      received = QJsonDocument::fromJson(request.body()).object();
      if (redirect) {
        QHttpServerResponse response(QHttpServerResponse::StatusCode::Found);
        auto headers = response.headers();
        headers.append("Location", "/stolen");
        response.setHeaders(headers);
        return response;
      }
      return pairedAnswer();
    });
    server.route("/stolen", [&] { stolen = true; return QHttpServerResponse("unexpected"); });
    CoreConnection untrusted(temporary.filePath("untrusted/core.json"));
    untrusted.pair(address, "one-time-code", "Laptop");
    QTRY_VERIFY_WITH_TIMEOUT(!untrusted.busy(), answered);
    // A certificate no authority vouches for gets a proof, never the code,
    // and a server that cannot prove the code back is not kept.
    QVERIFY(!untrusted.error().isEmpty());
    QVERIFY(!untrusted.restartNeeded());
    QVERIFY(!received.contains("code"));
    QVERIFY(received.contains("proof"));
    QVERIFY(CoreConnection::read(temporary.filePath("untrusted/core.json")).isEmpty());
    received = {};
    trust();
    const QString path = temporary.filePath("tls/core.json");
    CoreConnection connection(path);
    connection.pair(address, "one-time-code", "Laptop");
    QTRY_VERIFY_WITH_TIMEOUT(!connection.busy(), answered);
    QVERIFY2(connection.error().isEmpty(), qPrintable(connection.error()));
    QCOMPARE(received.value("code").toString(), QString("one-time-code"));
    QCOMPARE(received.value("name").toString(), QString("Laptop"));
    const auto stored = CoreConnection::read(path);
    QCOMPARE(CoreConnection::inUse(stored).value("token").toString(), QString("ABCDEFGHIJKLMNOPQRSTUVW234"));
    QVERIFY(!CoreConnection::inUse(stored).contains("code"));
    QCOMPARE(connection.selected(), address);
    QVERIFY(connection.restartNeeded());
    redirect = true;
    connection.pair(address, "another-code", "Laptop");
    QTRY_VERIFY_WITH_TIMEOUT(!connection.busy(), answered);
    QVERIFY(!connection.error().isEmpty());
    QVERIFY(!stolen);
    QCOMPARE(CoreConnection::read(path), stored);
  }

  // A core serving its own certificate is paired by proving the code over
  // that certificate, which is pinned: the code never leaves this machine,
  // and from then on the core is reached over that certificate alone.
  void pairingWithACoresOwnCertificatePinsIt() {
    QHttpServer server;
    QJsonObject received;
    const QString address = ownCertificateCore(server, received);
    QVERIFY(!address.isEmpty());
    server.route("/api/v1/catalogs", [] { return QHttpServerResponse(QJsonObject{}); });
    const QString path = temporary.filePath("own/core.json");
    CoreConnection connection(path);
    connection.pair(address, pairingCode, "Laptop");
    QTRY_VERIFY_WITH_TIMEOUT(!connection.busy(), answered);
    QVERIFY2(connection.error().isEmpty(), qPrintable(connection.error()));
    QCOMPARE(received, (QJsonObject{{"proof", deviceProof}, {"name", "Laptop"}}));
    const QJsonObject stored = CoreConnection::inUse(CoreConnection::read(path));
    QCOMPARE(QSslCertificate(stored.value("certificate").toString().toLatin1()), certificate);
    QCOMPARE(stored.value("token").toString(), QString("ABCDEFGHIJKLMNOPQRSTUVW234"));

    Core unpinned(QUrl(address), {});
    QObject context;
    std::optional<bool> reached;
    unpinned.get("/api/v1/catalogs", {}, &context, [&](const Core::Reply &reply) { reached = reply.ok(); });
    QTRY_VERIFY_WITH_TIMEOUT(reached.has_value(), answered);
    QVERIFY(!*reached);
    Pins::add(QUrl(address), certificate);
    Core pinned(QUrl(address), {});
    reached.reset();
    pinned.get("/api/v1/catalogs", {}, &context, [&](const Core::Reply &reply) { reached = reply.ok(); });
    QTRY_VERIFY_WITH_TIMEOUT(reached.has_value(), answered);
    QVERIFY(*reached);
  }

  // The player checks the certificate's name too, so one for another name is
  // turned down before anything is sent, with a reason.
  void pairingRefusesACertificateForAnotherAddress() {
    QFile identity(QFINDTESTDATA("fixtures/lumeo-lan.pem"));
    QVERIFY(identity.open(QIODevice::ReadOnly));
    const QByteArray pem = identity.readAll();
    QHttpServer server;
    int asked = 0;
    server.route("/<arg>", [&asked](const QString &) { ++asked; return QHttpServerResponse(QJsonObject{}); });
    const QString address = serveTLS(server, QSslCertificate(pem), QSslKey(pem, QSsl::Ec));
    QVERIFY(!address.isEmpty());
    CoreConnection connection(temporary.filePath("name/core.json"));
    connection.pair(address, pairingCode, "Laptop");
    QTRY_VERIFY_WITH_TIMEOUT(!connection.busy(), answered);
    QCOMPARE(connection.error(), qtTrId("connectionWrongAddress"));
    QCOMPARE(asked, 0);
  }
};

QTEST_GUILESS_MAIN(ConnectionTest)
#include "connection_test.moc"
