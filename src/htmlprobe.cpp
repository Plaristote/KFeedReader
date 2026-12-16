#include "feed.h"
#include "feedfetch.h"
#include <QDebug>
#include <QRegularExpression>

static QUrl makeUrlFromHref(const QUrl &pageUrl, QString href)
{
    href = href.trimmed().replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return pageUrl.resolved(QUrl(href));
}

static void planReFetch(FeedFetcher &feedFetcher, QUrl newUrl)
{
    Feed *feed = &(feedFetcher.feed());
    QTimer *timer = new QTimer(feed);
    int requestCount = feedFetcher.requestCount();

    QObject::connect(timer, &QTimer::timeout, feed, [feed, timer, newUrl, requestCount]() {
        FeedFetcher *fetcher = new FeedFetcher(*feed, requestCount);
        fetcher->redirectTo(newUrl);
        timer->deleteLater();
    });
    timer->setInterval(300);
    timer->setSingleShot(true);
    timer->start();
}

void probeHtmlForFeedAndRefetch(const QByteArray &body, FeedFetcher &feedFetcher)
{
    static const QStringList formatPatterns = QStringList()
        << QStringLiteral("application/rss+xml") << QStringLiteral("application/atom+xml") << QStringLiteral("application/feed+json")
        << QStringLiteral("text/rss+xml") << QStringLiteral("text/atom+xml") << QStringLiteral("application/xml");
    static const QString pattern = QStringLiteral("<link[^>]*type=\"([a-z/+]+)\"[^>]*>");
    QString subject = QString::fromUtf8(body);
    QRegularExpression regex(pattern, QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatch match;
    Feed &feed = feedFetcher.feed();
    int offset = 0;

    qDebug() << "HTML\n" << qPrintable(subject);
    qDebug() << "Using pattern:" << pattern;
    while ((match = regex.match(subject, offset)).hasMatch()) {
        QString linkType = match.captured(1);
        QString linkElement = match.captured(0);

        qDebug() << "Probed feed link element in HTML view:" << linkElement;
        qDebug() << "Link type: " << linkType;

        offset = match.capturedEnd(0);
        if (!formatPatterns.contains(linkType))
            continue;

        static const QString hrefPattern = QStringLiteral("href=\"([^\"]*)\"");
        QRegularExpression hrefRegex(hrefPattern, QRegularExpression::CaseInsensitiveOption);
        QRegularExpressionMatch hrefMatch = hrefRegex.match(linkElement);

        if (hrefMatch.hasMatch()) {
            QUrl newUrl = makeUrlFromHref(feed.xmlUrl(), hrefMatch.captured(1));

            planReFetch(feedFetcher, QUrl(newUrl));
            break;
        }
    }
}

static bool findFaviconUrl(const QByteArray &body, Feed &feed, const QUrl &pageUrl, QRegularExpression pattern, QRegularExpression relPattern)
{
    auto it = pattern.globalMatch(QString::fromUtf8(body));

    while (it.hasNext()) {
        auto match = it.next();

        if (match.hasMatch()) {
            QString text = match.captured();

            if (relPattern.match(text).hasMatch()) {
                QString href = match.captured(QStringLiteral("url"));
                QUrl faviconUrl = makeUrlFromHref(pageUrl, href);

                qDebug() << "Favicon found at" << faviconUrl;
                feed.setFaviconUrl(faviconUrl);
                return true;
            }
        }
    }
    return false;
}

void probeHtmlForFavicon(const QByteArray &body, Feed &feed, const QUrl &pageUrl)
{
    QRegularExpression patternDoubleQuotes(
        // Source: <\s*link\s+[^>]*href="(?<url>[^']+)"[^>]*>
        QStringLiteral("<\\s*link\\s+[^>]*href=\"(?<url>[^\"]+)\"[^>]*>"),
        QRegularExpression::CaseInsensitiveOption);
    QRegularExpression relPatternDoubleQuotes(QStringLiteral("\\s+rel=\"[^\"]*icon[^\"]*\""), QRegularExpression::CaseInsensitiveOption);

    QRegularExpression patternSingleQuotes(QStringLiteral("<\\s*link\\s+[^>]*href='(?<url>[^']+)'[^>]*>"), QRegularExpression::CaseInsensitiveOption);
    QRegularExpression relPatternSingleQuotes(QStringLiteral("\\s+rel='[^']*icon[^']*'"), QRegularExpression::CaseInsensitiveOption);

    qDebug() << "Probing" << feed.xmlUrl() << "for favicon...";

    if (!findFaviconUrl(body, feed, pageUrl, patternDoubleQuotes, relPatternDoubleQuotes)
        && !findFaviconUrl(body, feed, pageUrl, patternSingleQuotes, relPatternSingleQuotes)) {
        qDebug() << "Feed::loadFavicon: No favicon match";
    }
}
