#pragma once

#include "UpdateManager.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QVersionNumber>
#include <QStandardPaths>
#include <QCoreApplication>
#include <QProcess>
#include <QDir>
#include "Constants.h"

UpdateManager::UpdateManager(QObject* parent)
    : QObject(parent), network_manager(new QNetworkAccessManager(this)) {}

void UpdateManager::checkForUpdates() {
    QNetworkRequest request{ QUrl(AppConfig::GITHUB_LATEST_RELEASE_URL) }; // dhmioyrgeitai ena http request
    request.setHeader(QNetworkRequest::UserAgentHeader, "ThrustStandGUI-Updater");

    /*
       TO HTTP REQUEST ΘΑ ΠΕΡΙΕΧΕΙ ΤΑ ΠΑΡΑΚΑΤΩ:
    GET /repos/username/repository/releases/latest HTTP/1.1
    Host: api.github.com
    User-Agent: ThrustStandGUI-Updater
    ΤΟ USER AGENT ΕΙΝΑΙ ΑΠΑΙΤΗΣΗ ΤΟΥ GITHUB API ΓΙΑ ΤΑ HTTP REQUESTS
    */

    QNetworkReply* reply = network_manager->get(request); // edw ginetai to get request -> to shma to lambanei o reply

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        // arxika elegxw an exw errors
        if (reply->error() != QNetworkReply::NoError) {

            emit errorOccurred(reply->errorString()); // h error string brisketai sto QIODevice ths QT
            reply->deleteLater(); // safety delete molis teleiwsei to event loop gia apofygh memory leak
            return;
        }

        // egw twra prepei na diabasw to reply poy phra me get request

        QJsonObject json = QJsonDocument::fromJson(reply->readAll()).object(); // to json exei eite object eite array opote egw thelw object - phra to neotero version
        QString latestTag = json["tag_name"].toString();
        latestTag.remove('v'); // γιατι στην αρχη του version βαζω και το v που με ενοχλει στη συγκριση

        if (QVersionNumber::fromString(latestTag) > QVersionNumber::fromString(AppConfig::VERSION)) { // exw update gt eimai se pio palio version

            QJsonArray assets = json["assets"].toArray(); // to github moy dinei mazi ola ta arxeia
            for (const QJsonValue& value : assets) { // bazw & wste na kanw mono read oxi copy
                // ti kanw afoy parw kathe arxeio?
                QJsonObject asset = value.toObject();
                if (asset["name"] == "ThrustStandGUI.exe") {  // brhka to neo executable
                    emit updateAvailable(latestTag, asset["browser_download_url"].toString());
                    break;
                }
            }

        }

        reply->deleteLater();
        }

    );
}

void UpdateManager::downloadAndInstall(const QString& downloadUrl) {


}

void UpdateManager::applyUpdateAndRestart(const QString& downloadedExePath) {


}