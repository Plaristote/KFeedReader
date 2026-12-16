#include "reader-json.h"
#include "feed.h"
#include "feedarticle.h"
#include "feedarticleenclosure.h"
#include "feedfavicon.h"
#include "medialistupdater.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

enum FeedAttribute {
    TitleAttribute,
    LinkAttribute,
    DescriptionAttribute,
    AuthorAttribute,
    ArticlesAttribute,
    IconAttribute,
    IdAttribute,
    ArticleLinkAttribute,
    HtmlDescriptionAttribute,
    TextDescriptionAttribute,
    ArticleDescriptionAttribute,
    PublicationDateAttribute,
    ModifiedDateAttribute,
    NameAttribute,
    UrlAttribute,
    ExternalLinkAttribute,
    AttachmentsAttribute,
    SizeAttribute,
    MimetypeAttribute,
    FaviconAttribute,
    LogoAttribute,
    BannerAttribute,
    CommentAttribute,
    AuthorsAttribute
};

static const QMap<FeedAttribute, QString> attributes{{TitleAttribute, QStringLiteral("title")},
                                                     {LinkAttribute, QStringLiteral("home_page_url")},
                                                     {DescriptionAttribute, QStringLiteral("description")},
                                                     {AuthorAttribute, QStringLiteral("author")},
                                                     {ArticlesAttribute, QStringLiteral("items")},
                                                     {IconAttribute, QStringLiteral("icon")},
                                                     {IdAttribute, QStringLiteral("id")},
                                                     {ArticleLinkAttribute, QStringLiteral("url")},
                                                     {HtmlDescriptionAttribute, QStringLiteral("content_html")},
                                                     {ArticleDescriptionAttribute, QStringLiteral("summary")},
                                                     {PublicationDateAttribute, QStringLiteral("date_published")},
                                                     {ModifiedDateAttribute, QStringLiteral("date_modified")},
                                                     {NameAttribute, QStringLiteral("name")},
                                                     {UrlAttribute, QStringLiteral("url")},
                                                     {AttachmentsAttribute, QStringLiteral("attachments")},
                                                     {SizeAttribute, QStringLiteral("size_in_bytes")},
                                                     {MimetypeAttribute, QStringLiteral("mime_type")},
                                                     {FaviconAttribute, QStringLiteral("favicon")},
                                                     {LogoAttribute, QStringLiteral("image")},
                                                     {BannerAttribute, QStringLiteral("banner_image")},
                                                     {CommentAttribute, QStringLiteral("_comment")},
                                                     {AuthorsAttribute, QStringLiteral("authors")},
                                                     {TextDescriptionAttribute, QStringLiteral("content_text")},
                                                     {ExternalLinkAttribute, QStringLiteral("external_url")}};

// invalid when absent or malformed
static QDateTime parseJsonDate(const QJsonValue &value)
{
    return QDateTime::fromString(value.toString(), Qt::ISODate);
}

static QString plainTextToHtml(const QString &text)
{
    return text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br/>"));
}

// ids should be strings, but some feeds use numbers
static QString articleId(const QJsonObject &item)
{
    const QString id = item[attributes[IdAttribute]].toVariant().toString();

    return id.isEmpty() ? item[attributes[ArticleLinkAttribute]].toString() : id;
}

void JsonFeedReader::loadBytes(const QByteArray &bytes)
{
    QJsonDocument document = QJsonDocument::fromJson(bytes);

    loadDocument(document.object());
}

void JsonFeedReader::loadDocument(const QJsonObject &document)
{
    QJsonArray articles = document[attributes[ArticlesAttribute]].toArray();
    QJsonValue favicon = document[attributes[FaviconAttribute]];
    QJsonValue logo = document[attributes[LogoAttribute]];
    QJsonValue banner = document[attributes[BannerAttribute]];

    feed.setName(document[attributes[TitleAttribute]].toString());
    feed.setLink(QUrl(document[attributes[LinkAttribute]].toString()));
    feed.setDescription(document[attributes[DescriptionAttribute]].toString());
    loadArticles(articles);
    if (favicon.isString())
        feed.setFaviconUrl(QUrl(favicon.toString()));
    else
        feed.loadFaviconFrom(feed.link());
    if (!banner.toString().isEmpty())
        feed.setLogoUrl(QUrl(banner.toString()));
    else if (!logo.toString().isEmpty())
        feed.setLogoUrl(QUrl(logo.toString()));
}

void JsonFeedReader::loadArticles(const QJsonArray &items)
{
    for (const QJsonValue &itemValue : items) {
        QJsonObject item = itemValue.toObject();
        FeedArticle *article = feed.findArticleByGuid(articleId(item));

        if (!article) { // articles saved without a guid are matched by link
            const QUrl link(item[attributes[ArticleLinkAttribute]].toString());
            FeedArticle *candidate = link.isEmpty() ? nullptr : feed.findArticleByLink(link);

            if (candidate && candidate->guid().isEmpty())
                article = candidate;
        }

        if (article)
            loadArticle(item, *article);
        else {
            article = feed.newArticle();
            loadArticle(item, *article);
            feed.insertArticle(article);
        }
    }
    Q_EMIT feed.articlesChanged();
}

void JsonFeedReader::loadArticle(const QJsonObject &data, FeedArticle &article)
{
    QJsonValue authorValue = data[attributes[AuthorAttribute]];
    const QJsonArray authors = data[attributes[AuthorsAttribute]].toArray();
    QDateTime date = parseJsonDate(data[attributes[PublicationDateAttribute]]);

    if (!date.isValid())
        date = parseJsonDate(data[attributes[ModifiedDateAttribute]]);
    article.setGuid(articleId(data));
    article.setTitle(data[attributes[TitleAttribute]].toString());
    article.setLink(QUrl(data[attributes[ArticleLinkAttribute]].toString()));
    if (data[attributes[HtmlDescriptionAttribute]].isString())
        article.setDescription(data[attributes[HtmlDescriptionAttribute]].toString());
    else if (data[attributes[TextDescriptionAttribute]].isString())
        article.setDescription(plainTextToHtml(data[attributes[TextDescriptionAttribute]].toString()));
    else
        article.setDescription(plainTextToHtml(data[attributes[ArticleDescriptionAttribute]].toString()));
    if (!authors.isEmpty()) // JSON Feed 1.1
        authorValue = authors.first();
    if (authorValue.isObject()) {
        QJsonObject author = authorValue.toObject();

        article.setAuthor(author[attributes[NameAttribute]].toString());
        article.setAuthorUrl(QUrl(author[attributes[UrlAttribute]].toString()));
    }
    // without any date, the article keeps the one it got when first seen
    article.updatePublicationDate(date);
    article.setSource(QUrl(data[attributes[ExternalLinkAttribute]].toString()));
    loadAttachments(data[attributes[AttachmentsAttribute]].toArray(), article);
    if (data[attributes[CommentAttribute]].isString())
        article.setComments(QUrl(data[attributes[CommentAttribute]].toString()));
}

static void initializeMedia(FeedArticleEnclosure &media, const QJsonObject &attachment)
{
    media.setTitle(attachment[attributes[TitleAttribute]].toString());
    media.setUrl(QUrl(attachment[attributes[UrlAttribute]].toString()));
    media.setSize(attachment[attributes[SizeAttribute]].toInt());
    media.setType(attachment[attributes[MimetypeAttribute]].toString());
}

void JsonFeedReader::loadAttachments(const QJsonArray &list, FeedArticle &article)
{
    MediaListUpdater<FeedArticleEnclosure, QJsonObject> medias(article, article.m_medias, &initializeMedia);

    for (const QJsonValue &value : list) {
        QJsonObject attachment = value.toObject();

        medias.append(attachment);
    }
}
