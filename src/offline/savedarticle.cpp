#include "savedarticle.h"
#include "../feedarticle.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMimeDatabase>
#include <QSaveFile>

SavedArticle::SavedArticle(const QString &id, const QString &directory, QObject *parent)
    : QObject(parent)
    , m_id(id)
    , m_directory(directory)
{
}

void SavedArticle::setState(State state, const QString &error)
{
    m_state = state;
    m_error = error;
    save();
    Q_EMIT changed();
}

QObject *SavedArticle::source() const
{
    return m_source.data();
}

void SavedArticle::setSource(FeedArticle *source)
{
    if (source == m_source)
        return;
    if (m_source)
        m_source->disconnect(this);
    m_source = source;
    if (source) {
        connect(source, &FeedArticle::readChanged, this, &SavedArticle::readChanged);
        connect(source, &QObject::destroyed, this, [this]() {
            Q_EMIT sourceChanged();
            Q_EMIT readChanged();
        });
    }
    Q_EMIT sourceChanged();
    Q_EMIT readChanged();
}

bool SavedArticle::isRead() const
{
    return !m_source || m_source->isRead();
}

void SavedArticle::setRead(bool read)
{
    if (m_source)
        m_source->setRead(read);
}

double SavedArticle::progress() const
{
    int chosen = 0;
    double finished = 0;

    for (const Item &item : items) {
        if (item.chosen) {
            ++chosen;
            if (item.done || !item.error.isEmpty())
                finished += 1;
            else if (item.total > 0)
                finished += qMin(1.0, double(item.received) / item.total);
        }
    }
    if (m_state == Ready || m_state == Incomplete)
        return 1;
    // the first tenth stands for the article text
    return pageChecked ? 0.1 + (chosen ? 0.9 * finished / chosen : 0.9) : 0;
}

QUrl SavedArticle::pageUrl() const
{
    const QString path = m_directory + QStringLiteral("/article.html");

    return QFile::exists(path) ? QUrl::fromLocalFile(path) : QUrl();
}

// Attachments come from strangers: only hand passive formats to other programs
static bool safeToOpen(const QString &fileName)
{
    static const QStringList suffixes{QStringLiteral("pdf"),  QStringLiteral("epub"), QStringLiteral("txt"), QStringLiteral("md"),   QStringLiteral("csv"),
                                      QStringLiteral("jpg"),  QStringLiteral("jpeg"), QStringLiteral("png"), QStringLiteral("gif"),  QStringLiteral("webp"),
                                      QStringLiteral("mp3"),  QStringLiteral("ogg"),  QStringLiteral("oga"), QStringLiteral("opus"), QStringLiteral("m4a"),
                                      QStringLiteral("aac"),  QStringLiteral("flac"), QStringLiteral("wav"), QStringLiteral("mp4"),  QStringLiteral("m4v"),
                                      QStringLiteral("webm"), QStringLiteral("mkv"),  QStringLiteral("mov"), QStringLiteral("avi"),  QStringLiteral("ogv"),
                                      QStringLiteral("odt"),  QStringLiteral("ods"),  QStringLiteral("odp"), QStringLiteral("docx"), QStringLiteral("xlsx"),
                                      QStringLiteral("pptx"), QStringLiteral("cbz"),  QStringLiteral("zip")};

    return suffixes.contains(QFileInfo(fileName).suffix().toLower());
}

// The icon theme's name for this file, with a broader one for themes which lack it
static std::pair<QString, QString> iconFor(const SavedArticle::Item &item, const QString &path)
{
    if (item.kind == QStringLiteral("embed"))
        return {QStringLiteral("internet-services"), QStringLiteral("unknown")};

    const QString name = item.done ? path : item.url.fileName();
    const QMimeType type = QMimeDatabase().mimeTypeForFile(name, QMimeDatabase::MatchExtension);
    QString broad = QStringLiteral("unknown");

    if (item.kind == QStringLiteral("audio") || item.kind == QStringLiteral("video"))
        broad = item.kind + QStringLiteral("-x-generic");
    // the address may say nothing about the file: "watch?v=...", "get.php"
    if (type.isDefault())
        return {broad, QStringLiteral("unknown")};
    // a container can hold either: what the feed announced says which
    if (broad != QStringLiteral("unknown") && !type.name().startsWith(item.kind))
        return {broad, type.genericIconName()};
    return {type.iconName(), type.genericIconName()};
}

QStringList SavedArticle::fileIcons() const
{
    bool audio = false, video = false, pdf = false, other = false;

    for (const Item &item : items) {
        if (!item.done || item.kind == QStringLiteral("image"))
            continue;
        if (item.kind == QStringLiteral("audio"))
            audio = true;
        else if (item.kind == QStringLiteral("video"))
            video = true;
        else if (item.fileName.endsWith(QStringLiteral(".pdf")))
            pdf = true;
        else
            other = true;
    }

    QStringList icons;

    if (audio)
        icons << QStringLiteral("audio-x-generic");
    if (video)
        icons << QStringLiteral("video-x-generic");
    if (pdf)
        icons << QStringLiteral("application-pdf");
    if (other)
        icons << QStringLiteral("mail-attachment");
    return icons;
}

QVariantList SavedArticle::attachments() const
{
    QVariantList list;

    for (const Item &item : items) {
        if (item.kind == QStringLiteral("image"))
            continue;

        const QString path = m_directory + QStringLiteral("/assets/") + item.fileName;
        QString label = item.label.isEmpty() ? item.url.fileName() : item.label;

        if (label.isEmpty())
            label = item.url.host();
        const auto [icon, fallbackIcon] = iconFor(item, path);

        list << QVariantMap{{QStringLiteral("url"), item.url},
                            {QStringLiteral("icon"), icon},
                            {QStringLiteral("fallbackIcon"), fallbackIcon},
                            {QStringLiteral("kind"), item.kind},
                            {QStringLiteral("label"), label},
                            {QStringLiteral("size"), item.done ? QFileInfo(path).size() : item.expectedSize},
                            {QStringLiteral("chosen"), item.chosen},
                            {QStringLiteral("done"), item.done},
                            {QStringLiteral("received"), item.received},
                            {QStringLiteral("total"), item.total},
                            {QStringLiteral("error"), item.error},
                            {QStringLiteral("file"), item.done ? QUrl::fromLocalFile(path) : QUrl()},
                            {QStringLiteral("folder"), QUrl::fromLocalFile(m_directory + QStringLiteral("/assets"))},
                            {QStringLiteral("canOpen"), item.done && safeToOpen(item.fileName)}};
    }
    return list;
}

bool SavedArticle::hasChoices() const
{
    for (const Item &item : items) {
        if (item.optional())
            return true;
    }
    return false;
}

bool SavedArticle::addItem(const QString &kind, const QUrl &url, const QString &label, qint64 expectedSize, bool chosen)
{
    if (!url.isValid() || (url.scheme() != QStringLiteral("http") && url.scheme() != QStringLiteral("https")))
        return false;
    for (const Item &item : std::as_const(items)) {
        if (item.url == url)
            return false;
    }

    Item item;

    item.kind = kind;
    item.url = url;
    item.label = label;
    item.expectedSize = expectedSize;
    item.chosen = chosen;
    items.append(item);
    return true;
}

bool SavedArticle::load()
{
    QFile file(m_directory + QStringLiteral("/manifest.json"));

    if (!file.open(QIODevice::ReadOnly))
        return false;

    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());

    if (!document.isObject())
        return false;

    const QJsonObject root = document.object();

    title = root.value(QStringLiteral("title")).toString();
    feedName = root.value(QStringLiteral("feedName")).toString();
    author = root.value(QStringLiteral("author")).toString();
    link = QUrl(root.value(QStringLiteral("link")).toString());
    feedUrl = QUrl(root.value(QStringLiteral("feedUrl")).toString());
    guid = root.value(QStringLiteral("guid")).toString();
    publicationDate = QDateTime::fromString(root.value(QStringLiteral("pubDate")).toString(), Qt::ISODate);
    savedAt = QDateTime::fromString(root.value(QStringLiteral("savedAt")).toString(), Qt::ISODate);
    pageChecked = root.value(QStringLiteral("pageChecked")).toBool();
    fromPage = root.value(QStringLiteral("fromPage")).toBool();
    strip = root.value(QStringLiteral("strip")).toBool();
    m_state = static_cast<State>(qBound(int(Queued), root.value(QStringLiteral("state")).toInt(), int(Failed)));
    m_error = root.value(QStringLiteral("error")).toString();
    items.clear();

    const QJsonArray array = root.value(QStringLiteral("items")).toArray();

    for (const QJsonValue &value : array) {
        const QJsonObject object = value.toObject();
        Item item;

        item.kind = object.value(QStringLiteral("kind")).toString();
        item.url = QUrl(object.value(QStringLiteral("url")).toString());
        item.label = object.value(QStringLiteral("label")).toString();
        item.expectedSize = object.value(QStringLiteral("size")).toVariant().toLongLong();
        item.chosen = object.value(QStringLiteral("chosen")).toBool();
        item.done = object.value(QStringLiteral("done")).toBool();
        item.fileName = QFileInfo(object.value(QStringLiteral("file")).toString()).fileName();
        item.error = object.value(QStringLiteral("error")).toString();
        item.fromText = object.value(QStringLiteral("fromText")).toBool();
        if (item.done && !QFile::exists(m_directory + QStringLiteral("/assets/") + item.fileName))
            item.done = false;
        items.append(item);
    }
    return true;
}

void SavedArticle::save() const
{
    QJsonObject root;
    QJsonArray array;

    for (const Item &item : items) {
        array << QJsonObject{{QStringLiteral("kind"), item.kind},
                             {QStringLiteral("url"), item.url.toString(QUrl::FullyEncoded)},
                             {QStringLiteral("label"), item.label},
                             {QStringLiteral("size"), item.expectedSize},
                             {QStringLiteral("chosen"), item.chosen},
                             {QStringLiteral("done"), item.done},
                             {QStringLiteral("file"), item.fileName},
                             {QStringLiteral("error"), item.error},
                             {QStringLiteral("fromText"), item.fromText}};
    }
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("title"), title);
    root.insert(QStringLiteral("feedName"), feedName);
    root.insert(QStringLiteral("author"), author);
    root.insert(QStringLiteral("link"), link.toString(QUrl::FullyEncoded));
    root.insert(QStringLiteral("feedUrl"), feedUrl.toString(QUrl::FullyEncoded));
    root.insert(QStringLiteral("guid"), guid);
    root.insert(QStringLiteral("pubDate"), publicationDate.toString(Qt::ISODate));
    root.insert(QStringLiteral("savedAt"), savedAt.toString(Qt::ISODate));
    root.insert(QStringLiteral("pageChecked"), pageChecked);
    root.insert(QStringLiteral("fromPage"), fromPage);
    root.insert(QStringLiteral("strip"), strip);
    root.insert(QStringLiteral("state"), int(m_state));
    root.insert(QStringLiteral("error"), m_error);
    root.insert(QStringLiteral("items"), array);

    QSaveFile file(m_directory + QStringLiteral("/manifest.json"));

    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(root).toJson());
        if (!file.commit())
            qWarning("SavedArticle: could not write %s", qPrintable(file.fileName()));
    }
}
