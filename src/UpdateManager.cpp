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

        QVersionNumber latest = QVersionNumber::fromString(latestTag);
        QVersionNumber current = QVersionNumber::fromString(AppConfig::VERSION);

        if (latest>current) { // exw update gt eimai se pio palio version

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

    QString tempPath = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/ThrustStandGUI_new.exe";
    tempFile.setFileName(tempPath);
    if (!tempFile.open(QIODevice::WriteOnly)) {
        emit errorOccurred("Could not write temporary update file.");
        return;
    }

    QNetworkRequest request{ QUrl(downloadUrl) }; // Φτιάχνει το αίτημα (request) με το link του νέου .exe που βρήκες από το GitHub.
    request.setHeader(QNetworkRequest::UserAgentHeader, "ThrustStandGUI-Updater"); 
    QNetworkReply* reply = network_manager->get(request); // φτιαχνω get request για το νεο exe

    connect(reply, &QNetworkReply::readyRead, this, [this, reply]() {
        tempFile.write(reply->readAll());
    }); // Κάθε φορά που έρχεται ένα μικρό «κομμάτι» δεδομένων από το ίντερνετ, το γράφει αμέσως στο προσωρινό αρχείο tempFile στον δίσκο (ώστε να μη γεμίζει η RAM).

    connect(reply, &QNetworkReply::downloadProgress, this, &UpdateManager::downloadProgress);

    connect(reply, &QNetworkReply::finished, this, [this, reply, tempPath]() {
        tempFile.close();
        if (reply->error() != QNetworkReply::NoError) { // pali elegxw an brethike error
            emit errorOccurred(reply->errorString());
            reply->deleteLater();
            return;
        }
        reply->deleteLater(); // memory release otan einai h wra 
        applyUpdateAndRestart(tempPath);
    });
}

void UpdateManager::applyUpdateAndRestart(const QString& downloadedExePath) {

    QString currentExe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    QString newExe = QDir::toNativeSeparators(downloadedExePath);
    QString batPath = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/update_thruststand.bat";
    // Το batPath είναι απλά η πλήρης διαδρομή (path) όπου θα αποθηκευτεί το προσωρινό .bat script των Windows που κάνει την αντικατάσταση του .exe.
    QFile batFile(batPath);
    if (batFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QString script = QString(
            "@echo off\n"
            "timeout /t 2 /nobreak > nul\n"
            "move /y \"%1\" \"%2\"\n"
            "start \"\" \"%2\"\n"
            "del \"%~f0\"\n").arg(newExe, currentExe);
        
        batFile.write(script.toUtf8());
        batFile.close();

        QProcess::startDetached("cmd.exe", { "/c", batPath });
        QCoreApplication::quit();
    }

}