#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSslCertificate>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

// Connection credentials belong to this device, separately from preferences
// and client.json. Every server paired with stays saved, so going back to one
// needs no new pairing code. Changing cores takes effect on restart so an old
// request or a player's final progress report cannot reach the new core.
class CoreConnection : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  // Every saved server, as {address}.
  Q_PROPERTY(QVariantList servers READ servers NOTIFY changed)
  // The server the app uses from its next start; empty for this machine's core.
  Q_PROPERTY(QString selected READ selected NOTIFY changed)
  Q_PROPERTY(bool busy READ busy NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(bool restartNeeded READ restartNeeded NOTIFY changed)
  Q_PROPERTY(bool overridden READ overridden CONSTANT)

public:
  explicit CoreConnection(const QString &path, QObject *parent = nullptr);
  // Not default-constructible: QML would take a default constructor over this.
  static CoreConnection *create(QQmlEngine *, QJSEngine *);
  static QString file();
  // core.json with what is not valid left out; a file from before several
  // servers were saved reads as a list of its one.
  static QJsonObject read(const QString &path);
  // [file] with what is not valid left out.
  static QJsonObject valid(QJsonObject file);
  // The server [saved] uses, empty for this machine's core.
  static QJsonObject inUse(const QJsonObject &saved);
  static QUrl origin(const QString &address);

  QVariantList servers() const;
  QString selected() const;
  bool busy() const { return m_busy; }
  QString error() const { return m_error; }
  bool restartNeeded() const;
  bool overridden() const { return !qEnvironmentVariableIsEmpty("LUMEO_CORE"); }
  Q_INVOKABLE void pair(const QString &address, const QString &code, const QString &name);
  // Uses a saved server from the next start; empty for this machine's core.
  Q_INVOKABLE void use(const QString &address);
  // Forgets a saved server; the server keeps the device until revoked.
  Q_INVOKABLE void forget(const QString &address);

signals:
  void changed();
  // Pairing ended with a connection to use after a restart.
  void paired();

private:
  void save(const QJsonObject &connection);
  bool isSaved(const QString &address) const;
  void sendPair(const QUrl &base, QJsonObject body, const QString &code, const QSslCertificate &shown);
  QString m_path;
  QJsonObject m_started;
  QJsonObject m_saved;
  QNetworkAccessManager m_network;
  bool m_busy = false;
  QString m_error;
};
