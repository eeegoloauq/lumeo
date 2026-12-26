#include "coreconnection.h"

#include "folders.h"
#include "pins.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSslConfiguration>
#include <memory>

namespace {
bool validToken(const QString &token) {
  static const QRegularExpression syntax("^[A-Za-z0-9_-]{20,128}$");
  return syntax.match(token).hasMatch();
}
} // namespace

CoreConnection::CoreConnection(const QString &path, QObject *parent)
    : QObject(parent), m_path(path), m_started(read(path)), m_saved(m_started) {}

CoreConnection *CoreConnection::create(QQmlEngine *, QJSEngine *) {
  return new CoreConnection(file());
}

QString CoreConnection::file() { return Folders::config() + "/core.json"; }

QUrl CoreConnection::origin(const QString &address) {
  QUrl url(address.trimmed(), QUrl::StrictMode);
  if (!url.isValid() || url.scheme() != "https" || url.host().isEmpty() ||
      !url.userInfo().isEmpty() || (!url.path().isEmpty() && url.path() != "/") ||
      url.hasQuery() || url.hasFragment())
    return {};
  url.setPath({});
  return url;
}

QJsonObject CoreConnection::read(const QString &path) {
  QFile source(path);
  if (!source.open(QIODevice::ReadOnly))
    return {};
  return valid(QJsonDocument::fromJson(source.readAll()).object());
}

QJsonObject CoreConnection::valid(QJsonObject file) {
  // One server, as kept before several were: used when it was enabled.
  if (!file.contains("servers") && file.contains("address")) {
    QJsonObject one = file;
    one.remove("enabled");
    file = {{"servers", QJsonArray{one}},
            {"use", file.value("enabled").toBool() ? file.value("address").toString() : QString()}};
  }
  QJsonArray servers;
  QStringList seen;
  for (const QJsonValue &value : file.value("servers").toArray()) {
    QJsonObject server = value.toObject();
    const QString address = origin(server.value("address").toString()).toString();
    if (address.isEmpty() || seen.contains(address) || !validToken(server.value("token").toString()))
      continue;
    if (server.contains("certificate") && QSslCertificate(server.value("certificate").toString().toLatin1()).isNull())
      continue;
    server["address"] = address;
    seen << address;
    servers.append(server);
  }
  if (servers.isEmpty())
    return {};
  QJsonObject saved{{"servers", servers}};
  const QString use = origin(file.value("use").toString()).toString();
  if (seen.contains(use))
    saved["use"] = use;
  return saved;
}

QJsonObject CoreConnection::inUse(const QJsonObject &saved) {
  const QString use = saved.value("use").toString();
  for (const QJsonValue &server : saved.value("servers").toArray()) {
    if (!use.isEmpty() && server["address"].toString() == use)
      return server.toObject();
  }
  return {};
}

QVariantList CoreConnection::servers() const {
  QVariantList list;
  for (const QJsonValue &server : m_saved.value("servers").toArray())
    list << QVariantMap{{"address", server["address"].toString()}};
  return list;
}

QString CoreConnection::selected() const { return m_saved.value("use").toString(); }

bool CoreConnection::restartNeeded() const { return inUse(m_started) != inUse(m_saved); }

bool CoreConnection::isSaved(const QString &address) const {
  for (const QJsonValue &server : m_saved.value("servers").toArray()) {
    if (server["address"].toString() == address)
      return true;
  }
  return false;
}

void CoreConnection::save(const QJsonObject &connection) {
  if (!QDir().mkpath(QFileInfo(m_path).absolutePath())) {
    m_error = qtTrId("connectionSaveFailed");
    emit changed();
    return;
  }
  const QJsonObject kept = valid(connection);
  QSaveFile destination(m_path);
  const QByteArray bytes = QJsonDocument(kept).toJson(QJsonDocument::Compact);
  if (!destination.open(QIODevice::WriteOnly) ||
      !destination.setPermissions(QFile::ReadOwner | QFile::WriteOwner) ||
      destination.write(bytes) != bytes.size() || !destination.commit()) {
    m_error = qtTrId("connectionSaveFailed");
  } else {
    m_saved = kept;
    m_error.clear();
  }
  emit changed();
}

// A server whose certificate an authority vouches for is sent the code. One
// that serves its own certificate is sent a proof of the code over the
// certificate it showed, and pinned once it proves the code back
// (core/internal/api/proof.go). The probe that tells them apart sends
// nothing past a certificate it cannot verify.
void CoreConnection::pair(const QString &address, const QString &code, const QString &name) {
  if (m_busy || overridden())
    return;
  const QUrl base = origin(address);
  if (base.isEmpty() || code.trimmed().isEmpty() || name.trimmed().isEmpty()) {
    m_error = qtTrId("connectionInvalid");
    emit changed();
    return;
  }
  QNetworkRequest probe(base.resolved(QUrl("/healthz")));
  probe.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
  probe.setTransferTimeout(20000);
  m_busy = true;
  m_error.clear();
  emit changed();
  QNetworkReply *reply = m_network.get(probe);
  auto shown = std::make_shared<QSslCertificate>();
  auto refused = std::make_shared<QList<QSslError>>();
  connect(reply, &QNetworkReply::sslErrors, this, [reply, shown, refused](const QList<QSslError> &errors) {
    *shown = reply->sslConfiguration().peerCertificate();
    *refused = errors;
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply, base, shown, refused, code, name] {
    reply->deleteLater();
    const QJsonObject device{{"name", name.trimmed()}};
    if (refused->isEmpty()) {
      if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 0) {
        m_busy = false;
        m_error = qtTrId("connectionFailed");
        emit changed();
        return;
      }
      QJsonObject body = device;
      body["code"] = code.trimmed();
      sendPair(base, body, code.trimmed(), QSslCertificate());
      return;
    }
    // The player checks the name as well: a certificate for another one
    // would pair and then play nothing.
    if (!Pins::names(*shown, base.host())) {
      m_busy = false;
      m_error = qtTrId("connectionWrongAddress");
      emit changed();
      return;
    }
    // Only a certificate no authority vouches for; an expired one, or one
    // refused for anything else, is not a core's own.
    static const QList<QSslError::SslError> unvouched{
        QSslError::SelfSignedCertificate, QSslError::CertificateUntrusted,
        QSslError::UnableToGetLocalIssuerCertificate, QSslError::UnableToVerifyFirstCertificate};
    for (const QSslError &error : *refused) {
      if (!unvouched.contains(error.error())) {
        m_busy = false;
        m_error = qtTrId("connectionFailed");
        emit changed();
        return;
      }
    }
    QJsonObject body = device;
    body["proof"] = Pins::deviceProof(code.trimmed(), *shown);
    sendPair(base, body, code.trimmed(), *shown);
  });
}

void CoreConnection::sendPair(const QUrl &base, QJsonObject body, const QString &code, const QSslCertificate &shown) {
  QNetworkRequest request(base.resolved(QUrl("/api/v1/pair")));
  request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
  request.setTransferTimeout(20000);
  QNetworkReply *reply = m_network.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
  if (!shown.isNull())
    Pins::trust(reply, shown);
  connect(reply, &QNetworkReply::finished, this, [this, reply, base, code, shown] {
    reply->deleteLater();
    m_busy = false;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QJsonObject result = QJsonDocument::fromJson(reply->readAll()).object();
    const QString token = result.value("token").toString();
    const QString id = result.value("device").toObject().value("id").toString();
    // Only a holder of the code proves it: anything else did not issue it,
    // and its certificate is not kept.
    const bool proven = shown.isNull() || result.value("proof").toString() == Pins::serverProof(code, shown);
    if (reply->error() != QNetworkReply::NoError || status != 201 || !validToken(token) ||
        id.isEmpty() || !proven) {
      m_error = status == 401 ? qtTrId("connectionCodeExpired") : qtTrId("connectionFailed");
      emit changed();
      return;
    }
    const QString certificate = shown.isNull() ? QString() : QString::fromLatin1(shown.toPem());
    QJsonObject server{{"address", base.toString()}, {"token", token}, {"deviceId", id}};
    if (!certificate.isEmpty())
      server["certificate"] = certificate;
    // In place of an earlier credential for the same server.
    QJsonArray servers;
    for (const QJsonValue &kept : m_saved.value("servers").toArray()) {
      if (kept["address"].toString() != server["address"].toString())
        servers.append(kept);
    }
    servers.append(server);
    QJsonObject saved = m_saved;
    saved["servers"] = servers;
    saved["use"] = server["address"];
    save(saved);
    if (m_error.isEmpty())
      emit paired();
  });
}

void CoreConnection::use(const QString &address) {
  if (m_busy || overridden())
    return;
  QJsonObject saved = m_saved;
  if (address.isEmpty()) {
    saved.remove("use");
  } else if (isSaved(address)) {
    saved["use"] = address;
  } else {
    return;
  }
  save(saved);
}

void CoreConnection::forget(const QString &address) {
  if (m_busy || overridden())
    return;
  QJsonObject saved = m_saved;
  QJsonArray servers;
  for (const QJsonValue &kept : saved.value("servers").toArray()) {
    if (kept["address"].toString() != address)
      servers.append(kept);
  }
  saved["servers"] = servers;
  if (saved.value("use").toString() == address)
    saved.remove("use");
  save(saved);
}
