#include "webtoondownloader.h"
#include "htmltools.h"

#include <KLocalizedString>
#include <QUrlQuery>

QString WebtoonDownloader::id() const
{
    return QStringLiteral("webtoon");
}

QString WebtoonDownloader::name() const
{
    return QStringLiteral("WEBTOON");
}

QList<SiteDownloader::Setting> WebtoonDownloader::settings() const
{
    return {{QStringLiteral("quality"),
             i18n("Picture quality"),
             {{QStringLiteral("site"), i18n("As shown on the site: smaller files")}, {QStringLiteral("original"), i18n("Original")}},
             QStringLiteral("site")}};
}

QUrl WebtoonDownloader::canonical(const QUrl &url) const
{
    const QString host = url.host().toLower();
    const QUrlQuery query(url);

    if ((url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http"))
        || (host != QLatin1String("www.webtoons.com") && host != QLatin1String("m.webtoons.com") && host != QLatin1String("webtoons.com"))
        || !url.path().endsWith(QLatin1String("/viewer")) || !query.hasQueryItem(QStringLiteral("title_no"))
        || !query.hasQueryItem(QStringLiteral("episode_no")))
        return {};

    QUrl page = url;

    page.setScheme(QStringLiteral("https"));
    page.setHost(QStringLiteral("www.webtoons.com"));
    page.setFragment(QString());
    return page;
}

PageDownloader::Page WebtoonDownloader::read(const QString &html, const QUrl &url) const
{
    Page page;

    if (url.path().contains(QLatin1String("ageGate"), Qt::CaseInsensitive)) {
        page.error = QStringLiteral("the site asks to confirm your age");
        return page;
    }

    // the pictures load while scrolling: src only holds a placeholder
    page.pictures = HtmlTools::imageAddresses(html, url, QStringLiteral("_imageList"), QStringLiteral("_images"), "data-url");
    if (page.pictures.isEmpty())
        page.error = QStringLiteral("no pictures on the page: the episode may only be readable in the app or after signing in");
    else if (value(QStringLiteral("quality")) == QLatin1String("original")) {
        for (QUrl &picture : page.pictures)
            picture.setQuery(QString()); // ?type=q90 asks for a recompressed copy
    }
    return page;
}
