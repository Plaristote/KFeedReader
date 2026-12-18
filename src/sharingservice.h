#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QStringList>

class FeedArticle;
class SyncService;

// Sends articles to the shared spaces of the synchronization server
class SharingService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QStringList feedNames READ feedNames NOTIFY feedsChanged)
    Q_PROPERTY(bool enabled READ isEnabled NOTIFY feedsChanged)
    Q_PROPERTY(bool inProgress READ isInProgress NOTIFY inProgressChanged)
public:
    SharingService(SyncService &sync, QObject *parent = nullptr);

    bool isEnabled() const;
    bool isInProgress() const
    {
        return m_inProgress;
    }
    QStringList feedNames() const;

public Q_SLOTS:
    void share(const QStringList &feedNames, FeedArticle *);

Q_SIGNALS:
    void feedsChanged();
    void shared(FeedArticle *);
    void failedToShare(FeedArticle *);
    void inProgressChanged();

private:
    SyncService &m_sync;
    QNetworkAccessManager m_network;
    bool m_inProgress = false;
};
