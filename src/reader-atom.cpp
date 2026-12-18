#include "reader-atom.h"
#include "feed.h"
#include "feedarticle.h"
#include "feedarticleenclosure.h"
#include "feedarticlemedia.h"
#include "feedfavicon.h"
#include "medialistupdater.h"
#include <QDebug>
#include <QDomDocument>
#include <QTextStream>

// the link to the web page: rel="alternate", which is also the default
static QString alternateHref(const QDomElement &parent)
{
    QString href;

    for (QDomElement link = parent.firstChildElement(QStringLiteral("link")); !link.isNull(); link = link.nextSiblingElement(QStringLiteral("link"))) {
        const QString type = link.attribute(QStringLiteral("type"));

        if (link.attribute(QStringLiteral("rel"), QStringLiteral("alternate")) != QStringLiteral("alternate"))
            continue;
        if (href.isEmpty() || type == QStringLiteral("text/html"))
            href = link.attribute(QStringLiteral("href"));
        if (type == QStringLiteral("text/html"))
            break;
    }
    return href;
}

static QUrl alternateLink(const QDomElement &parent, const QUrl &base)
{
    const QString href = alternateHref(parent);

    return href.isEmpty() ? QUrl() : base.resolved(QUrl(href));
}

// text constructs of type "text", "html" or "xhtml", returned as HTML
static QString textConstructToHtml(const QDomElement &element)
{
    const QString type = element.attribute(QStringLiteral("type"), QStringLiteral("text"));

    if (type == QStringLiteral("xhtml")) {
        QString result;
        QTextStream stream(&result);

        for (QDomNode node = element.firstChild(); !node.isNull(); node = node.nextSibling())
            node.save(stream, -1);
        return result;
    }
    if (type == QStringLiteral("html") || type == QStringLiteral("text/html"))
        return element.text();
    return element.text().toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br/>"));
}

void AtomFeedReader::loadBytes(const QByteArray &bytes)
{
    QDomDocument document;

    document.setContent(bytes);
    loadDocument(document);
}

void AtomFeedReader::loadDocument(const QDomNode &document)
{
    QDomElement feed = document.firstChildElement(QStringLiteral("feed"));
    QDomElement titleElement = feed.firstChildElement(QStringLiteral("title"));
    QDomElement updatedElement = feed.firstChildElement(QStringLiteral("updated"));
    QDomElement publishedElement = feed.firstChildElement(QStringLiteral("published"));
    QDomElement imageElement = feed.firstChildElement(QStringLiteral("icon"));
    QDomElement logoElement = feed.firstChildElement(QStringLiteral("logo"));

    if (imageElement.isNull()) // not part of Atom, but used by some feeds
        imageElement = feed.firstChildElement(QStringLiteral("image"));
    qDebug() << "> Loading ATOM feed";
    this->feed.setName(titleElement.isNull() ? QString() : titleElement.text());
    this->feed.setLink(alternateLink(feed, this->feed.xmlUrl()));
    this->feed.setLastBuildDate(updatedElement.isNull() ? QDateTime::currentDateTime() : QDateTime::fromString(updatedElement.text(), Qt::ISODate));
    this->feed.setPublicationDate(publishedElement.isNull() ? QDateTime() : QDateTime::fromString(publishedElement.text(), Qt::ISODate));
    loadArticles(feed);
    if (!logoElement.isNull())
        this->feed.setLogoUrl(QUrl(logoElement.text()));
    if (imageElement.isNull() && !logoElement.isNull())
        this->feed.setFaviconUrl(QUrl(logoElement.text()));
    else if (!imageElement.isNull())
        this->feed.setFaviconUrl(QUrl(imageElement.text()));
    else
        this->feed.loadFaviconFrom(this->feed.link());
}

void AtomFeedReader::loadArticles(const QDomNode &root)
{
    for (QDomElement itemElement = root.firstChildElement(QStringLiteral("entry")); !itemElement.isNull();
         itemElement = itemElement.nextSiblingElement(QStringLiteral("entry"))) {
        QDomElement idElement = itemElement.firstChildElement(QStringLiteral("id"));
        QString guid = idElement.isNull() ? QString() : idElement.text();
        QUrl link = alternateLink(itemElement, feed.xmlUrl());
        FeedArticle *article = !guid.isEmpty() ? feed.findArticleByGuid(guid) : feed.findArticleByLink(link);

        if (article)
            loadArticle(itemElement, *article);
        else {
            article = feed.newArticle();
            loadArticle(itemElement, *article);
            feed.insertArticle(article);
        }
    }
    Q_EMIT feed.articlesChanged();
}

void AtomFeedReader::loadArticle(const QDomElement &node, FeedArticle &article)
{
    QDomElement guidElement = node.firstChildElement(QStringLiteral("id"));
    QDomElement titleElement = node.firstChildElement(QStringLiteral("title"));
    QDomElement updatedElement = node.firstChildElement(QStringLiteral("updated"));
    QDomElement publishedElement = node.firstChildElement(QStringLiteral("published"));
    QDomElement authorElement = node.firstChildElement(QStringLiteral("author"));
    QDomElement authorNameElement = authorElement.firstChildElement(QStringLiteral("name"));
    QDomElement authorUrlElement = authorElement.firstChildElement(QStringLiteral("uri"));
    QDomElement summaryElement = node.firstChildElement(QStringLiteral("summary"));
    QDomElement contentElement = node.firstChildElement(QStringLiteral("content"));
    XmlMediaListUpdater<FeedArticleMedia> mediaList(article, article.m_medias);

    if (publishedElement.isNull())
        publishedElement = updatedElement;
    article.setAuthor(authorNameElement.isNull() ? QString() : authorNameElement.text());
    article.setAuthorUrl(authorUrlElement.isNull() ? QUrl() : QUrl(authorUrlElement.text()));
    // content with a "src" attribute is hosted elsewhere and has no body
    const bool hasContent = !contentElement.isNull() && !contentElement.hasAttribute(QStringLiteral("src"));
    article.setDescription(textConstructToHtml(hasContent ? contentElement : summaryElement));
    article.setGuid(guidElement.isNull() ? QString() : guidElement.text());
    article.setLinkText(alternateHref(node), feed.xmlUrl());
    article.updatePublicationDate(QDateTime::fromString(publishedElement.text(), Qt::ISODate));
    article.setTitle(titleElement.isNull() ? QString() : titleElement.text());

    for (QDomElement mediaGroup = node.firstChildElement(QStringLiteral("media:group")); !mediaGroup.isNull();
         mediaGroup = mediaGroup.nextSiblingElement(QStringLiteral("media:group"))) {
        mediaList.append(mediaGroup);
    }
    for (QDomElement link = node.firstChildElement(QStringLiteral("link")); !link.isNull(); link = link.nextSiblingElement(QStringLiteral("link"))) {
        if (link.attribute(QStringLiteral("rel")) != QStringLiteral("enclosure") || link.attribute(QStringLiteral("href")).isEmpty())
            continue;

        FeedArticleEnclosure *enclosure = mediaList.next<FeedArticleEnclosure>();

        enclosure->setUrl(feed.xmlUrl().resolved(QUrl(link.attribute(QStringLiteral("href")))));
        enclosure->setType(link.attribute(QStringLiteral("type")));
        enclosure->setSize(link.attribute(QStringLiteral("length")).toLongLong());
        enclosure->setTitle(link.attribute(QStringLiteral("title")));
    }
}
