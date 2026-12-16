#include "feedfavicon.h"
#include "feed.h"
#include <QFile>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkReply>

static const char *storageFormat = "png";
static const char maxRedirectCount = 5;

void probeHtmlForFavicon(const QByteArray &body, Feed &feed, const QUrl &pageUrl);

FeedFavicon::FeedFavicon(Feed &feed)
    : QObject(&feed)
    , m_feed(feed)
{
}

QUrl FeedFavicon::url() const
{
    QString path = storagePath();

    if (QFile::exists(path))
        return QUrl(QStringLiteral("file:") + path);
    return QUrl(QStringLiteral("qrc:/icons/feed.png"));
}

QString FeedFavicon::storagePath() const
{
    return m_feed.storagePrefix() + QStringLiteral(".") + QString::fromLatin1(storageFormat);
}

void FeedFavicon::fetch(const QUrl &url)
{
    QNetworkRequest request(url);
    QNetworkReply *reply = m_feed.m_network->get(request);

    m_fetchCount++;
    m_feed.setRemoteFaviconUrl(url);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        unsigned int status = reply->attribute(QNetworkRequest::Attribute::HttpStatusCodeAttribute).toUInt();

        if ((status == 301 || status == 302 || status == 303 || status == 307 || status == 308) && m_fetchCount < maxRedirectCount) {
            fetch(reply->url().resolved(QUrl::fromEncoded(reply->rawHeader("Location"))));
            reply->deleteLater();
            return;
        } else if (status >= 200 && status < 300) {
            QImage image;

            if (image.loadFromData(reply->readAll())) {
                image.save(storagePath(), storageFormat);
                Q_EMIT m_feed.faviconUrlChanged();
            }
        }
        reply->deleteLater();
        deleteLater();
    });
}

void FeedFavicon::fetchFromHtmlPage(const QUrl &remoteUrl)
{
    QNetworkReply *reply = m_feed.m_network->get(QNetworkRequest(remoteUrl));

    reply->ignoreSslErrors();
    m_fetchCount++;
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        unsigned int status = reply->attribute(QNetworkRequest::Attribute::HttpStatusCodeAttribute).toUInt();

        reply->deleteLater();
        if ((status == 301 || status == 302 || status == 303 || status == 307 || status == 308) && m_fetchCount < maxRedirectCount) {
            fetchFromHtmlPage(reply->url().resolved(QUrl::fromEncoded(reply->rawHeader("Location"))));
            return;
        } else if (status >= 200 && status < 300)
            probeHtmlForFavicon(reply->readAll(), m_feed, reply->url());
        deleteLater();
    });
}
