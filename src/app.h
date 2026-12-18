#pragma once

#include "sharingservice.h"
#include "sync/syncservice.h"
#include <QObject>
#include <QTimer>
#include <QUrl>

class QQuickWindow;
class FeedFolder;
class JavaScriptPlugins;
class OfflineLibrary;

class App : public QObject
{
    Q_OBJECT

    Q_PROPERTY(FeedFolder *rootFolder READ rootFolder CONSTANT)
    Q_PROPERTY(JavaScriptPlugins *javaScriptPlugins READ javaScriptPlugins CONSTANT)
    Q_PROPERTY(SharingService *sharingService READ sharingService CONSTANT)
    Q_PROPERTY(SyncService *syncService READ syncService CONSTANT)
    Q_PROPERTY(OfflineLibrary *offlineLibrary READ offlineLibrary CONSTANT)
public:
    App(QObject *parent = nullptr);
    ~App();

    // Restore current window geometry
    Q_INVOKABLE void restoreWindowGeometry(QQuickWindow *window, const QString &group = QStringLiteral("main")) const;
    // Save current window geometry
    Q_INVOKABLE void saveWindowGeometry(QQuickWindow *window, const QString &group = QStringLiteral("main")) const;

    FeedFolder *rootFolder() const
    {
        return m_rootFolder;
    }

    JavaScriptPlugins *javaScriptPlugins() const
    {
        return m_javaScriptPlugins;
    }

    SharingService *sharingService() const
    {
        return m_sharingService;
    }

    SyncService *syncService() const
    {
        return m_syncService;
    }

    OfflineLibrary *offlineLibrary() const
    {
        return m_offlineLibrary;
    }

    static QString storagePath();
    static QString backupStoragePath();

public Q_SLOTS:
    void load();
    void save();
    void stopFetching();
    void importOpml(const QUrl &filepath);
    void exportOpml(const QUrl &filepath);

private:
    FeedFolder *m_rootFolder;
    JavaScriptPlugins *m_javaScriptPlugins;
    SharingService *m_sharingService;
    SyncService *m_syncService;
    OfflineLibrary *m_offlineLibrary;
    QTimer m_autosaveTimer;
    bool m_canSave = true;
};
