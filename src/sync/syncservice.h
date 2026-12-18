#pragma once

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <fluxkap/protocol/change_queue.hpp>
#include <fluxkap/protocol/sync.hpp>

class Feed;
class FeedArticle;
class FeedFolder;
class MenuItem;
class QNetworkReply;

class SyncService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QUrl url READ url NOTIFY settingsChanged)
    Q_PROPERTY(QByteArray authToken READ authToken NOTIFY settingsChanged)
    Q_PROPERTY(bool configured READ isConfigured NOTIFY settingsChanged)
    Q_PROPERTY(bool inProgress READ isInProgress NOTIFY statusChanged)
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)
    Q_PROPERTY(QDateTime lastSync READ lastSync NOTIFY statusChanged)
    Q_PROPERTY(int commentRevision READ commentRevision NOTIFY commentsChanged)
public:
    struct Space {
        quint32 feed;
        QString title;
    };

    SyncService(FeedFolder *root, const QString &directory, QObject *parent = nullptr);
    ~SyncService();

    QUrl url() const
    {
        return m_url;
    }
    QByteArray authToken() const
    {
        return m_token;
    }
    bool isConfigured() const;
    bool isInProgress() const
    {
        return m_reply;
    }
    QString error() const
    {
        return m_error;
    }
    QDateTime lastSync() const
    {
        return m_lastSync;
    }
    int commentRevision() const
    {
        return m_commentRevision;
    }
    QList<Space> spaces() const;
    QUrl endpoint(const char *path) const;

    Q_INVOKABLE int commentCount(FeedArticle *article) const;

public Q_SLOTS:
    void setSettings(const QUrl &url, const QByteArray &token);
    void start(); // once the feeds are loaded
    void syncNow();
    void forgetProgress();

Q_SIGNALS:
    void settingsChanged();
    void statusChanged();
    void spacesChanged();
    void commentsChanged();
    void saveRequested(); // the feeds must be on disk before the state which describes them

private:
    struct Subscription {
        quint32 number = 0; // none until the server answered
        QString url;
        QStringList folder;
        bool rejected = false;
    };
    struct Mark {
        bool read;
        qint64 at;
    };
    struct Tree {
        QHash<QString, Feed *> feeds; // by uuid
        QList<QStringList> folders;
        QHash<QString, QStringList> orders; // by folder
    };

    Tree readTree() const;
    void watch(MenuItem *item);
    void schedule();
    void onArticlesChanged(Feed *feed);
    void onReadChanged();
    void flushMarks();
    void collectChanges(bool initial);
    void absorbTree();
    void onFinished(QNetworkReply *reply, int generation, bool initial);
    bool isUnknownAccount(const FluxKap::Protocol::SyncResponse &response) const;
    void removeSpaceFeeds();
    void apply(const FluxKap::Protocol::Change &change, bool initial);
    void applySubscription(const FluxKap::Protocol::Change &change, bool initial);
    void applyMarks(const FluxKap::Protocol::Change &change);
    void numbered(const QString &uuid, quint32 number, bool initial);
    FeedFolder *folderAt(const QStringList &path, bool create) const;
    QList<Feed *> feedsNumbered(quint32 number) const;
    void loadState();
    void saveState();
    void setError(const QString &error);

    FeedFolder *const m_root;
    const QString m_directory;
    QUrl m_url;
    QByteArray m_token;
    QNetworkAccessManager m_network;
    QNetworkReply *m_reply = nullptr;
    QString m_error;
    QDateTime m_lastSync;
    QTimer m_delayed, m_periodic, m_marksTimer, m_stateTimer;
    int m_generation = 0; // of the account: late answers of another one are ignored
    int m_commentRevision = 0;
    bool m_started = false;
    bool m_applying = false;
    bool m_treeDirty = false; // the state describes feeds or articles which may not be saved yet

    quint64 m_cursor = 0;
    FluxKap::Protocol::ChangeQueue m_queue;
    QHash<QString, Subscription> m_subscriptions; // by feed uuid
    QList<QStringList> m_folders;
    QHash<QString, QStringList> m_orders;
    QSet<QString> m_staleOrders; // folders whose order has to be sent again
    QHash<quint32, QString> m_spaces; // number, title
    QHash<quint32, QHash<QString, int>> m_comments;
    QHash<quint32, QHash<QString, Mark>> m_waiting; // marks of articles not fetched yet
    QHash<quint32, QHash<QString, Mark>> m_fresh; // marks not queued yet
};
