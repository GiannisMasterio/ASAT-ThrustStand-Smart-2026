#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QFile>
#include "UpdateManager.h"
class UpdateManager : public QObject {
    Q_OBJECT
public:
    explicit UpdateManager(QObject* parent = nullptr);
    void checkForUpdates();
    void downloadAndInstall(const QString& downloadUrl);

signals:
    void updateAvailable(const QString& newVersion, const QString& downloadUrl);
    void downloadProgress(qint64 bytesReceived, qint64 bytesTotal);
    void errorOccurred(const QString& errorMsg);

private:
    QNetworkAccessManager* network_manager;
    QFile tempFile;
    void applyUpdateAndRestart(const QString& downloadedExePath);
};