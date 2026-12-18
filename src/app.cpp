#include "app.h"
#include "feed.h"
#include "feedfetch.h"
#include "feedfolder.h"
#include "javascriptplugins.h"
#include "offline/offlinelibrary.h"
#include <KSharedConfig>
#include <KWindowConfig>
#include <QDate>
#include <QDateTime>
#include <QDebug>
#include <QDomDocument>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickWindow>
#include <QSaveFile>
#include <QStandardPaths>

void importOpmlDocumentIn(FeedFolder *folder, QDomDocument &document);
void exportAsOpmlDocument(const FeedFolder *folder, QDomDocument &document);

App::App(QObject *parent)
    : QObject(parent)
{
    m_javaScriptPlugins = new JavaScriptPlugins();
    m_rootFolder = new FeedFolder();
    m_syncService = new SyncService(m_rootFolder, QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/sync"), this);
    connect(m_syncService, &SyncService::saveRequested, this, &App::save);
    m_sharingService = new SharingService(*m_syncService);
    m_offlineLibrary = new OfflineLibrary(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/offline"), this);
    m_offlineLibrary->setFeeds(m_rootFolder);
    m_autosaveTimer.setInterval(1000 * 60 * 90); // 1.5h but I couldnt get chrono literals to work
    m_autosaveTimer.start();
    connect(&m_autosaveTimer, &QTimer::timeout, this, &App::save);
}

App::~App()
{
    save();
    delete m_sharingService;
    delete m_syncService; // before the feeds it watches
    m_javaScriptPlugins->deleteLater();
    m_rootFolder->deleteLater();
}

void App::restoreWindowGeometry(QQuickWindow *window, const QString &group) const
{
    KConfig dataResource(QStringLiteral("data"), KConfig::SimpleConfig, QStandardPaths::AppDataLocation);
    KConfigGroup windowGroup(&dataResource, QStringLiteral("Window-") + group);
    KWindowConfig::restoreWindowSize(window, windowGroup);
    KWindowConfig::restoreWindowPosition(window, windowGroup);
}

void App::saveWindowGeometry(QQuickWindow *window, const QString &group) const
{
    KConfig dataResource(QStringLiteral("data"), KConfig::SimpleConfig, QStandardPaths::AppDataLocation);
    KConfigGroup windowGroup(&dataResource, QStringLiteral("Window-") + group);
    KWindowConfig::saveWindowPosition(window, windowGroup);
    KWindowConfig::saveWindowSize(window, windowGroup);
    dataResource.sync();
}

QString App::storagePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/feeds.json");
}

QString App::backupStoragePath()
{
    return storagePath() + QStringLiteral(".") + QDate::currentDate().toString();
}

void App::load()
{
    m_offlineLibrary->load(); // independent from the feeds

    QFile file(storagePath());
    bool loaded = false;

    if (file.exists()) {
        if (file.open(QIODevice::ReadOnly)) {
            QJsonParseError error;
            QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);

            if (error.error == QJsonParseError::NoError && document.isObject()) {
                m_rootFolder->loadFromJson(document.object());
                loaded = true;
                QFile::copy(storagePath(), backupStoragePath());
            } else {
                const QString aside = storagePath() + QStringLiteral(".corrupted");

                m_canSave = QFile::copy(storagePath(), aside);
                qWarning() << "App::load: cannot parse" << storagePath() << error.errorString() << "- copy:" << aside << m_canSave;
            }
        } else {
            qWarning() << "App::load: failed to open" << storagePath() << "- saving is disabled";
            m_canSave = false;
        }
    }
    // without the feeds it describes, the synchronization would take them all for removed
    if (!loaded)
        m_syncService->forgetProgress();
    m_syncService->start();
}

void App::save()
{
    if (m_canSave) {
        QJsonObject root;
        QSaveFile file(storagePath());

        m_rootFolder->triggerBeforeSave();
        m_rootFolder->saveToJson(root);
        if (file.open(QIODevice::WriteOnly)) {
            file.write(QJsonDocument(root).toJson());
            if (!file.commit())
                qWarning() << "App::save: failed to write" << storagePath() << file.errorString();
        } else
            qWarning() << "App::save: failed to open" << storagePath();
    }
}

void App::importOpml(const QUrl &filepath)
{
    QFile file(filepath.isLocalFile() ? filepath.toLocalFile() : filepath.toString());

    if (file.open(QIODevice::ReadOnly)) {
        QDomDocument document;
        QDomElement base;

        document.setContent(file.readAll());
        importOpmlDocumentIn(m_rootFolder, document);
    }
}

void App::exportOpml(const QUrl &filepath)
{
    QFile file(filepath.isLocalFile() ? filepath.toLocalFile() : filepath.toString());

    if (file.open(QIODevice::WriteOnly)) {
        QDomDocument document;

        exportAsOpmlDocument(m_rootFolder, document);
        file.write(QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n").toUtf8());
        file.write(document.toString().toUtf8());
    }
}

void App::stopFetching()
{
    FeedFetcher::interrupt();
}

#include "moc_app.cpp"
