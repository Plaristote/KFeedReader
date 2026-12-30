#include "feedfetch.h"
#include "feed.h"
#include "reader-atom.h"
#include "reader-json.h"
#include "reader-rdf.h"
#include "reader-rss.h"
#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QRegularExpression>

void probeHtmlForFeedAndRefetch(const QByteArray &body, const QUrl &pageUrl, FeedFetcher &);

extern const QMap<const char *, std::function<QNetworkRequest(QUrl)>> customRequestCreators;

static QMap<QString, std::chrono::time_point<std::chrono::system_clock>> g_speedBumps;

static int msBumpForUrl(const QUrl &url)
{
    QString host = url.host();
    auto it = g_speedBumps.find(host);

    qDebug() << "looking up speed bump for" << host;
    if (it != g_speedBumps.end()) {
        std::chrono::time_point<std::chrono::system_clock> now = std::chrono::system_clock::now();
        std::chrono::time_point<std::chrono::system_clock> end = it.value();

        if (end > now)
            return std::chrono::duration_cast<std::chrono::milliseconds>(end - now).count();
    }
    return 0;
}

static void setMsBumpForUrl(const QUrl &url)
{
    QString host = url.host();
    int interval = QRandomGenerator::global()->bounded(1000, 5000);
    g_speedBumps[host] = std::chrono::system_clock::now() + std::chrono::milliseconds(interval);
    qDebug() << host << "won't be queried again for" << interval << "ms ->" << msBumpForUrl(url);
}

QNetworkReply *FeedFetcher::g_pendingReply = nullptr;
QPointerQueue<FeedFetcher> FeedFetcher::g_pendingFetchers;

static Feed::FeedType inferFeedType(QNetworkReply &reply, const QByteArray &body)
{
    QString contentType = reply.header(QNetworkRequest::ContentTypeHeader).toString();

    if (contentType.contains(QStringLiteral("atom+xml")))
        return Feed::AtomFeed;
    else if (contentType.contains(QStringLiteral("rss+xml")))
        return Feed::RSSFeed;
    else if (contentType.contains(QStringLiteral("application/rdf+xml")))
        return Feed::RDFFeed;
    else if (contentType.contains(QStringLiteral("application/feed+json")) || contentType.contains(QStringLiteral("application/json")))
        return Feed::JSONFeed;
    else if (contentType.contains(QStringLiteral("text/html")) || contentType.contains(QStringLiteral("application/xhtml+xml")))
        return Feed::HTMLView;
    // Starting from there, we guesstimate:
    else if (body.indexOf(QStringLiteral("<feed").toUtf8()) >= 0)
        return Feed::AtomFeed;
    else if (body.indexOf(QStringLiteral("<rdf:RDF").toUtf8()) >= 0)
        return Feed::RDFFeed;
    return Feed::RSSFeed;
}

FeedFetcher::FeedFetcher(Feed &feed, int requestCount)
    : QObject(&feed)
    , m_feed(feed)
    , m_requestCounter(requestCount)
{
    m_speedBump.setSingleShot(true);
    connect(&m_speedBump, &QTimer::timeout, this, &FeedFetcher::fetch);
}

FeedFetcher::~FeedFetcher()
{
    // The feed may be in the middle of being destroyed: don't touch m_feed here.
    if (m_reply) {
        disconnect(m_reply, nullptr, this, nullptr);
        m_reply->abort();
        m_reply->deleteLater();
        if (g_pendingReply == m_reply)
            g_pendingReply = nullptr;
    }
    // Deferred, so that sibling fetchers of a dying feed are gone first
    if (!g_pendingReply && QCoreApplication::instance())
        QTimer::singleShot(0, QCoreApplication::instance(), &FeedFetcher::runNextQuery);
}

void FeedFetcher::interrupt()
{
    while (g_pendingFetchers.size()) {
        FeedFetcher *fetcher = g_pendingFetchers.takeFirst();
        if (fetcher) {
            fetcher->onEnded();
        }
    }
}

void FeedFetcher::runNextQuery()
{
    // entries are null when their feed was removed while they were queued
    while (!g_pendingReply && g_pendingFetchers.size() > 0) {
        qDebug() << "Queued queries: " << g_pendingFetchers.size();
        FeedFetcher *fetcher = g_pendingFetchers.takeFirst();
        if (fetcher) {
            fetcher->fetch();
            break;
        }
    }
}

Feed &FeedFetcher::feed()
{
    return m_feed;
}

static QUrl g_server;
static QByteArray g_serverToken;

void FeedFetcher::setServerCredentials(const QUrl &server, const QByteArray &token)
{
    g_server = server;
    g_serverToken = token;
}

static QNetworkRequest createRequest(QUrl url)
{
    if (!g_serverToken.isEmpty() && url.scheme() == g_server.scheme() && url.host() == g_server.host() && url.port() == g_server.port()) {
        QNetworkRequest request(url);

        request.setRawHeader("X-AppToken", g_serverToken);
        return request;
    }

    QString host = url.host();

    qDebug() << "createRequest for host" << host;
    for (auto it = customRequestCreators.begin(); it != customRequestCreators.end(); ++it) {
        QByteArray pattern = QByteArray("(.*\\.)?") + QByteArray(it.key()).replace(".", "\\.");
        QRegularExpression matcher(QString::fromUtf8(pattern));

        if (host.contains(matcher)) {
            qDebug() << "createRequest:" << it.key() << "detected";
            return it.value()(url);
        }
    }
    qDebug() << "createRequest: nothing of note";
    return QNetworkRequest(url);
}

QUrl FeedFetcher::targetUrl() const
{
    return m_temporaryUrl.isEmpty() ? m_feed.m_xmlUrl : m_temporaryUrl;
}

bool FeedFetcher::delayFetch()
{
    int msBump = msBumpForUrl(targetUrl());

    if (msBump > 0) {
        qDebug() << "FeedFetcher::delayFetch: " << m_feed.m_xmlUrl << "delayed by" << msBump << "ms";
        m_speedBump.start(msBump);
        return true;
    }
    qDebug() << "FeedFetcher::delayFetch: no delay needed for " << m_feed.m_xmlUrl;
    setMsBumpForUrl(targetUrl());
    return false;
}

void FeedFetcher::fetch()
{
    if (g_pendingReply) {
        g_pendingFetchers << this;
        onStarted();
    } else if (m_requestCounter < 5) {
        if (delayFetch())
            return;
        QNetworkRequest request = createRequest(targetUrl());
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        request.setRawHeader("Accept", "application/rss+xml, application/atom+xml, application/feed+json, text/xml, text/html");
        request.setTransferTimeout(30000);
        QNetworkReply *reply = m_feed.m_network->get(request);

        m_reply = reply;
        g_pendingReply = reply;
        connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 bytesRead, qint64 totalBytes) {
            m_feed.m_progress = static_cast<double>(bytesRead) / totalBytes;
            Q_EMIT m_feed.progressChanged();
        });
        connect(reply, &QNetworkReply::finished, this, [this]() {
            g_pendingReply = nullptr;
            m_reply = nullptr;
        });
        connect(reply, &QNetworkReply::finished, this, std::bind(&FeedFetcher::readResponse, this, reply));
        onStarted();
    } else {
        qDebug() << "/!\\ Won't fetch feed" << m_feed.m_xmlUrl << ": passed max request count";
        onFinished();
    }
}

void FeedFetcher::readResponse(QNetworkReply *reply)
{
    unsigned int status = reply->attribute(QNetworkRequest::Attribute::HttpStatusCodeAttribute).toUInt();

    if (reply->error() == QNetworkReply::NoError && status >= 200 && status < 300) {
        auto body = reply->readAll();

        m_success = true;
        switch (inferFeedType(*reply, body)) {
        case Feed::RDFFeed:
            RdfFeedReader(m_feed).loadBytes(body);
            break;
        case Feed::RSSFeed:
            RssFeedReader(m_feed).loadBytes(body);
            break;
        case Feed::AtomFeed:
            AtomFeedReader(m_feed).loadBytes(body);
            break;
        case Feed::JSONFeed:
            JsonFeedReader(m_feed).loadBytes(body);
            break;
        case Feed::HTMLView:
            probeHtmlForFeedAndRefetch(body, reply->url(), *this);
            break;
        }
    } else if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
        const QUrl location = QUrl::fromEncoded(reply->rawHeader("Location"));
        const QUrl url = reply->url().resolved(location);

        // never follow a server to a local file or another protocol
        if (!location.isEmpty() && (url.scheme() == QStringLiteral("http") || url.scheme() == QStringLiteral("https"))) {
            redirectTo(url, status == 301 || status == 308);
            delete reply;
            return;
        }
        qDebug() << "/!\\ Unusable redirection for" << m_feed.xmlUrl() << location;
    } else if (status == 406) {
        qDebug() << "/!\\ Fetch status" << status << m_feed.xmlUrl() << ", acceptable formats are:" << reply->readAll();
    } else {
        qDebug() << "/!\\ Fetch status" << status << m_feed.xmlUrl();
    }
    onFinished();
    delete reply;
}

void FeedFetcher::redirectTo(const QUrl &url, bool permanent)
{
    // once a redirection is temporary, what follows it is too
    if (permanent && m_temporaryUrl.isEmpty())
        m_feed.setXmlUrl(url);
    else
        m_temporaryUrl = url;
    m_requestCounter++;
    fetch();
}

void FeedFetcher::onStarted()
{
    m_feed.m_progress = 0;
    m_feed.m_fetching = true;
    Q_EMIT m_feed.fetchingChanged();
}

void FeedFetcher::onEnded()
{
    m_feed.m_progress = 1;
    m_feed.m_fetching = false;
    Q_EMIT m_feed.fetchingChanged();
    deleteLater();
}

void FeedFetcher::onFinished()
{
    if (m_success)
        m_feed.m_feedUpdater.fetchSucceeded();
    else
        m_feed.m_feedUpdater.fetchFailed();
    runNextQuery();
    onEnded();
}
