#ifndef FEEDFETCH_H
#define FEEDFETCH_H

#include "pointerqueue.h"
#include <QTimer>
#include <QUrl>
#include <qobject.h>

class Feed;
class QNetworkReply;

class FeedFetcher : public QObject
{
    Q_OBJECT
public:
    FeedFetcher(Feed &feed, int requestCount = 0);
    ~FeedFetcher();

    void fetch();
    void redirectTo(const QUrl &, bool permanent = true);
    Feed &feed();
    int requestCount() const
    {
        return m_requestCounter;
    }
    static void interrupt();
    // feeds served by the synchronization server are fetched with its token
    static void setServerCredentials(const QUrl &server, const QByteArray &token);

private:
    void readResponse(QNetworkReply *reply);
    void onStarted();
    void onFinished();
    void onEnded();
    bool delayFetch();
    static void runNextQuery();

    QUrl targetUrl() const;

    Feed &m_feed;
    QUrl m_temporaryUrl; // followed for this fetch only
    int m_requestCounter = 0;
    bool m_success = false;
    QTimer m_speedBump;
    QNetworkReply *m_reply = nullptr;
    static QNetworkReply *g_pendingReply;
    static QPointerQueue<FeedFetcher> g_pendingFetchers;
};

#endif
