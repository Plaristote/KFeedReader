#ifndef FEEDFETCH_H
#define FEEDFETCH_H

#include "pointerqueue.h"
#include <QTimer>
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
    void redirectTo(const QUrl &);
    Feed &feed();
    int requestCount() const
    {
        return m_requestCounter;
    }
    static void interrupt();

private:
    void readResponse(QNetworkReply *reply);
    void onStarted();
    void onFinished();
    void onEnded();
    bool delayFetch();
    static void runNextQuery();

    Feed &m_feed;
    int m_requestCounter = 0;
    QTimer m_speedBump;
    QNetworkReply *m_reply = nullptr;
    static QNetworkReply *g_pendingReply;
    static QPointerQueue<FeedFetcher> g_pendingFetchers;
};

#endif
