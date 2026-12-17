#include "htmltools.h"

#include <QSet>
#include <QStringList>
#include <QVector>

#include <lexbor/dom/dom.h>
#include <lexbor/encoding/encoding.h>
#include <lexbor/html/encoding.h>
#include <lexbor/html/html.h>

namespace
{
class Document
{
public:
    explicit Document(const QString &html)
        : m_utf8(html.toUtf8())
        , m_document(lxb_html_document_create())
    {
        if (m_document) {
            const auto status =
                lxb_html_document_parse(m_document, reinterpret_cast<const lxb_char_t *>(m_utf8.constData()), static_cast<size_t>(m_utf8.size()));
            m_valid = status == LXB_STATUS_OK;
        }
    }

    ~Document()
    {
        if (m_document)
            lxb_html_document_destroy(m_document);
    }

    Document(const Document &) = delete;
    Document &operator=(const Document &) = delete;

    lxb_dom_node_t *root() const
    {
        return m_valid ? lxb_dom_interface_node(m_document) : nullptr;
    }

private:
    QByteArray m_utf8;
    lxb_html_document_t *m_document;
    bool m_valid = false;
};

QString fromLexbor(const lxb_char_t *data, size_t length)
{
    return data ? QString::fromUtf8(reinterpret_cast<const char *>(data), static_cast<qsizetype>(length)) : QString();
}

QString tagName(lxb_dom_node_t *node)
{
    size_t length = 0;
    const lxb_char_t *name = lxb_dom_element_qualified_name(lxb_dom_interface_element(node), &length);

    return fromLexbor(name, length).toLower();
}

QString textOf(lxb_dom_node_t *node)
{
    const auto &data = lxb_dom_interface_text(node)->char_data.data;

    return fromLexbor(data.data, data.length);
}

QString attribute(lxb_dom_node_t *node, const char *name)
{
    size_t length = 0;
    const lxb_char_t *value =
        lxb_dom_element_get_attribute(lxb_dom_interface_element(node), reinterpret_cast<const lxb_char_t *>(name), qstrlen(name), &length);

    return fromLexbor(value, length);
}

// XML 1.0 refuses most control characters
QString escaped(const QString &input)
{
    QString output;

    output.reserve(input.size());
    for (const QChar c : input) {
        if (c == QLatin1Char('&'))
            output += QLatin1String("&amp;");
        else if (c == QLatin1Char('<'))
            output += QLatin1String("&lt;");
        else if (c == QLatin1Char('>'))
            output += QLatin1String("&gt;");
        else if (c == QLatin1Char('"'))
            output += QLatin1String("&quot;");
        else if (c.unicode() >= 0x20 || c == QLatin1Char('\n') || c == QLatin1Char('\t') || c == QLatin1Char('\r'))
            output += c;
    }
    return output;
}

bool isVoid(const QString &tag)
{
    static const QSet<QString> tags{QStringLiteral("area"),
                                    QStringLiteral("base"),
                                    QStringLiteral("br"),
                                    QStringLiteral("col"),
                                    QStringLiteral("embed"),
                                    QStringLiteral("hr"),
                                    QStringLiteral("img"),
                                    QStringLiteral("input"),
                                    QStringLiteral("link"),
                                    QStringLiteral("meta"),
                                    QStringLiteral("source"),
                                    QStringLiteral("track"),
                                    QStringLiteral("wbr")};
    return tags.contains(tag);
}

bool isXmlName(const QString &name)
{
    if (name.isEmpty() || !(name.at(0).isLetter() || name.at(0) == QLatin1Char('_')))
        return false;
    for (const QChar c : name) {
        if (!(c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('-') || c == QLatin1Char(':') || c == QLatin1Char('.')))
            return false;
    }
    return true;
}

// Depth-first walk without recursion: hostile pages can nest very deeply.
// enter() returns false to skip a subtree; leave() is only called for entered elements.
template<typename Enter, typename Text, typename Leave>
void walk(lxb_dom_node_t *root, Enter enter, Text text, Leave leave)
{
    lxb_dom_node_t *node = root ? root->first_child : nullptr;

    while (node) {
        bool descend = false;

        if (node->type == LXB_DOM_NODE_TYPE_TEXT) {
            text(node);
        } else if (node->type == LXB_DOM_NODE_TYPE_ELEMENT && enter(node)) {
            if (node->first_child)
                descend = true;
            else
                leave(node);
        }
        if (descend) {
            node = node->first_child;
            continue;
        }
        while (node && !node->next) {
            node = node->parent;
            if (node == root)
                return;
            if (node)
                leave(node);
        }
        node = node ? node->next : nullptr;
    }
}

bool isWebUrl(const QUrl &url)
{
    return url.isValid() && !url.host().isEmpty() && (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https"));
}

QUrl resolve(const QUrl &base, const QString &reference)
{
    const QString trimmed = reference.trimmed();

    return trimmed.isEmpty() ? QUrl() : base.resolved(QUrl(trimmed));
}

// "a.jpg 400w, b.jpg 1200w" -> the widest candidate that is not larger than needed
QString bestFromSrcset(const QString &srcset)
{
    constexpr double enough = 1600;
    QString best;
    double bestWidth = -1;
    const QStringList parts = srcset.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QString url;

    // URLs may contain commas, so the list is read token by token
    auto consider = [&](const QString &candidate, double width) {
        const bool better = bestWidth < 0 || (bestWidth > enough ? width < bestWidth : (width > bestWidth && width <= enough));
        if (better) {
            best = candidate;
            bestWidth = width;
        }
    };

    for (QString token : parts) {
        const bool endsCandidate = token.endsWith(QLatin1Char(','));

        while (token.endsWith(QLatin1Char(',')))
            token.chop(1);
        if (url.isEmpty()) {
            url = token;
            if (endsCandidate) {
                consider(url, 0);
                url.clear();
            }
        } else {
            double width = token.left(token.size() - 1).toDouble();
            if (token.endsWith(QLatin1Char('x')))
                width *= 800;
            consider(url, width);
            url.clear();
        }
    }
    if (!url.isEmpty())
        consider(url, 0);
    return best;
}

QUrl imageUrl(lxb_dom_node_t *node, const QUrl &base)
{
    // Lazy loading pages keep a placeholder in src and the real address elsewhere
    for (const char *name : {"data-src", "data-lazy-src", "data-original"}) {
        const QUrl url = resolve(base, attribute(node, name));
        if (isWebUrl(url))
            return url;
    }
    for (const char *name : {"data-srcset", "srcset"}) {
        const QUrl url = resolve(base, bestFromSrcset(attribute(node, name)));
        if (isWebUrl(url))
            return url;
    }

    const QUrl url = resolve(base, attribute(node, "src"));

    return isWebUrl(url) ? url : QUrl();
}

// video and audio name their file themselves or in a <source> child
QString playerSource(lxb_dom_node_t *node)
{
    QString source = attribute(node, "src");

    for (lxb_dom_node_t *child = node->first_child; source.isEmpty() && child; child = child->next) {
        if (child->type == LXB_DOM_NODE_TYPE_ELEMENT && tagName(child) == QLatin1String("source"))
            source = attribute(child, "src");
    }
    return source;
}

const QSet<QString> &droppedTags()
{
    static const QSet<QString> tags{QStringLiteral("script"), QStringLiteral("style"),    QStringLiteral("noscript"), QStringLiteral("template"),
                                    QStringLiteral("iframe"), QStringLiteral("frame"),    QStringLiteral("object"),   QStringLiteral("embed"),
                                    QStringLiteral("applet"), QStringLiteral("form"),     QStringLiteral("input"),    QStringLiteral("button"),
                                    QStringLiteral("select"), QStringLiteral("textarea"), QStringLiteral("svg"),      QStringLiteral("math"),
                                    QStringLiteral("canvas"), QStringLiteral("video"),    QStringLiteral("audio"),    QStringLiteral("head"),
                                    QStringLiteral("title"),  QStringLiteral("meta"),     QStringLiteral("link"),     QStringLiteral("base")};
    return tags;
}

const QSet<QString> &keptTags()
{
    static const QSet<QString> tags{
        QStringLiteral("a"),          QStringLiteral("abbr"),   QStringLiteral("article"),    QStringLiteral("aside"),   QStringLiteral("b"),
        QStringLiteral("blockquote"), QStringLiteral("br"),     QStringLiteral("caption"),    QStringLiteral("cite"),    QStringLiteral("code"),
        QStringLiteral("dd"),         QStringLiteral("del"),    QStringLiteral("details"),    QStringLiteral("div"),     QStringLiteral("dl"),
        QStringLiteral("dt"),         QStringLiteral("em"),     QStringLiteral("figcaption"), QStringLiteral("figure"),  QStringLiteral("h1"),
        QStringLiteral("h2"),         QStringLiteral("h3"),     QStringLiteral("h4"),         QStringLiteral("h5"),      QStringLiteral("h6"),
        QStringLiteral("hr"),         QStringLiteral("i"),      QStringLiteral("img"),        QStringLiteral("ins"),     QStringLiteral("kbd"),
        QStringLiteral("li"),         QStringLiteral("mark"),   QStringLiteral("ol"),         QStringLiteral("p"),       QStringLiteral("pre"),
        QStringLiteral("q"),          QStringLiteral("s"),      QStringLiteral("samp"),       QStringLiteral("section"), QStringLiteral("small"),
        QStringLiteral("span"),       QStringLiteral("strong"), QStringLiteral("sub"),        QStringLiteral("summary"), QStringLiteral("sup"),
        QStringLiteral("table"),      QStringLiteral("tbody"),  QStringLiteral("td"),         QStringLiteral("tfoot"),   QStringLiteral("th"),
        QStringLiteral("thead"),      QStringLiteral("time"),   QStringLiteral("tr"),         QStringLiteral("u"),       QStringLiteral("ul"),
        QStringLiteral("var")};
    return tags;
}
}

namespace HtmlTools
{
QString decode(const QByteArray &body, const QString &contentTypeHeader)
{
    if (body.startsWith("\xEF\xBB\xBF"))
        return QString::fromUtf8(body.mid(3));
    if (body.startsWith("\xFF\xFE") || body.startsWith("\xFE\xFF"))
        return QString::fromUtf16(reinterpret_cast<const char16_t *>(body.constData()), body.size() / 2);

    auto lookup = [](const QByteArray &label) -> const lxb_encoding_data_t * {
        if (label.isEmpty())
            return nullptr;
        return lxb_encoding_data_by_pre_name(reinterpret_cast<const lxb_char_t *>(label.constData()), static_cast<size_t>(label.size()));
    };

    const lxb_encoding_data_t *encoding = nullptr;
    const qsizetype position = contentTypeHeader.indexOf(QLatin1String("charset="), 0, Qt::CaseInsensitive);

    if (position >= 0) {
        QString label = contentTypeHeader.mid(position + 8).section(QLatin1Char(';'), 0, 0).trimmed();
        label.remove(QLatin1Char('"'));
        label.remove(QLatin1Char('\''));
        encoding = lookup(label.toLatin1());
    }
    if (!encoding) {
        lxb_html_encoding_t prescan;

        if (lxb_html_encoding_init(&prescan) == LXB_STATUS_OK) {
            const auto *data = reinterpret_cast<const lxb_char_t *>(body.constData());

            if (lxb_html_encoding_determine(&prescan, data, data + qMin<qsizetype>(body.size(), 4096)) == LXB_STATUS_OK) {
                const lxb_html_encoding_entry_t *entry = lxb_html_encoding_meta_entry(&prescan, 0);

                if (entry)
                    encoding = lookup(QByteArray(reinterpret_cast<const char *>(entry->name), entry->end - entry->name));
            }
        }
        lxb_html_encoding_destroy(&prescan, false);
    }
    if (!encoding || encoding->encoding == LXB_ENCODING_UTF_8 || encoding->encoding == LXB_ENCODING_UTF_16LE || encoding->encoding == LXB_ENCODING_UTF_16BE)
        return QString::fromUtf8(body);

    lxb_encoding_decode_t context;
    lxb_codepoint_t buffer[4096];
    const lxb_codepoint_t replacement = LXB_ENCODING_REPLACEMENT_CODEPOINT;
    const auto *data = reinterpret_cast<const lxb_char_t *>(body.constData());
    const auto *end = data + body.size();
    QString output;
    lxb_status_t status;

    if (lxb_encoding_decode_init(&context, encoding, buffer, sizeof(buffer) / sizeof(buffer[0])) != LXB_STATUS_OK
        || lxb_encoding_decode_replace_set(&context, &replacement, 1) != LXB_STATUS_OK)
        return QString::fromUtf8(body);

    auto flush = [&]() {
        output += QString::fromUcs4(reinterpret_cast<const char32_t *>(buffer), lxb_encoding_decode_buf_used(&context));
        lxb_encoding_decode_buf_used_set(&context, 0);
    };

    output.reserve(body.size());
    do {
        status = encoding->decode(&context, &data, end);
        flush();
    } while (status == LXB_STATUS_SMALL_BUFFER);
    lxb_encoding_decode_finish(&context);
    flush();
    return output;
}

QList<QUrl> imageAddresses(const QString &html, const QUrl &baseUrl, const QString &containerId, const QString &cssClass, const char *name)
{
    const Document document(html);
    QList<QUrl> result;
    lxb_dom_node_t *container = nullptr;

    walk(
        document.root(),
        [&](lxb_dom_node_t *node) {
            if (!container) {
                if (attribute(node, "id") == containerId)
                    container = node;
            } else if (tagName(node) == QLatin1String("img") && attribute(node, "class").simplified().split(QLatin1Char(' ')).contains(cssClass)) {
                const QUrl url = resolve(baseUrl, attribute(node, name));

                if (isWebUrl(url))
                    result.append(url);
            }
            return true;
        },
        [](lxb_dom_node_t *) {},
        [&](lxb_dom_node_t *node) {
            if (node == container)
                container = nullptr;
        });
    return result;
}

QString toWellFormed(const QString &html)
{
    static const QSet<QString> skipped{QStringLiteral("script"),
                                       QStringLiteral("style"),
                                       QStringLiteral("noscript"),
                                       QStringLiteral("template"),
                                       QStringLiteral("svg"),
                                       QStringLiteral("math")};
    const Document document(html);
    QString output;

    output.reserve(html.size());
    walk(
        document.root(),
        [&](lxb_dom_node_t *node) {
            const QString tag = tagName(node);

            if (skipped.contains(tag) || !isXmlName(tag))
                return false;
            output += QLatin1Char('<') + tag;
            for (auto *attr = lxb_dom_element_first_attribute(lxb_dom_interface_element(node)); attr; attr = lxb_dom_element_next_attribute(attr)) {
                size_t nameLength = 0, valueLength = 0;
                const lxb_char_t *name = lxb_dom_attr_qualified_name(attr, &nameLength);
                const lxb_char_t *value = lxb_dom_attr_value(attr, &valueLength);
                const QString attributeName = fromLexbor(name, nameLength);

                if (isXmlName(attributeName))
                    output += QLatin1Char(' ') + attributeName + QLatin1String("=\"") + escaped(fromLexbor(value, valueLength)) + QLatin1Char('"');
            }
            output += isVoid(tag) ? QLatin1String("/>") : QLatin1String(">");
            return true;
        },
        [&](lxb_dom_node_t *node) {
            output += escaped(textOf(node));
        },
        [&](lxb_dom_node_t *node) {
            const QString tag = tagName(node);

            if (!isVoid(tag))
                output += QLatin1String("</") + tag + QLatin1Char('>');
        });
    return output;
}

Cleaned sanitize(const QString &html, const QUrl &baseUrl, const ImageMapper &mapper)
{
    const Document document(html);
    Cleaned result;
    QSet<QString> seenImages;
    QVector<lxb_dom_node_t *> openLinks; // links that were written, so they can be closed
    bool space = true;

    walk(
        document.root(),
        [&](lxb_dom_node_t *node) {
            const QString tag = tagName(node);
            const bool player = tag == QLatin1String("video") || tag == QLatin1String("audio");

            if (player || tag == QLatin1String("iframe") || tag == QLatin1String("embed")) {
                const QUrl url = resolve(baseUrl, player ? playerSource(node) : attribute(node, "src"));
                const bool hidden = !player
                    && (attribute(node, "width").toInt() == 1 || attribute(node, "height").toInt() == 1 || attribute(node, "width") == QLatin1String("0")
                        || attribute(node, "height") == QLatin1String("0"));

                if (isWebUrl(url) && !hidden)
                    result.media.append({player ? tag : QStringLiteral("embed"), url, attribute(node, "title")});
            }
            if (droppedTags().contains(tag))
                return false;
            if (!keptTags().contains(tag))
                return true; // unknown element: keep its content only
            if (tag == QLatin1String("img")) {
                const QUrl url = imageUrl(node, baseUrl);
                const QString alt = attribute(node, "alt");

                if (!url.isValid() || attribute(node, "width") == QLatin1String("1") || attribute(node, "height") == QLatin1String("1"))
                    return false; // tracking pixel or unusable address
                if (!seenImages.contains(url.toString())) {
                    seenImages.insert(url.toString());
                    result.images.append(url);
                }

                const QString source = mapper ? mapper(url) : url.toString(QUrl::FullyEncoded);

                if (source.isEmpty()) {
                    result.html += escaped(alt);
                    return false;
                }
                result.html += QLatin1String("<img src=\"") + escaped(source) + QLatin1String("\" alt=\"") + escaped(alt) + QLatin1String("\">");
                return false;
            }
            if (tag == QLatin1String("a")) {
                const QUrl url = resolve(baseUrl, attribute(node, "href"));

                if (isWebUrl(url) || url.scheme() == QLatin1String("mailto")) {
                    result.html += QLatin1String("<a href=\"") + escaped(url.toString(QUrl::FullyEncoded)) + QLatin1String("\">");
                    openLinks.append(node);
                }
                return true;
            }
            result.html += QLatin1Char('<') + tag;
            if (tag == QLatin1String("td") || tag == QLatin1String("th")) {
                for (const char *name : {"colspan", "rowspan"}) {
                    const int value = attribute(node, name).toInt();
                    if (value > 1)
                        result.html += QStringLiteral(" %1=\"%2\"").arg(QLatin1String(name)).arg(value);
                }
            }
            const QString direction = attribute(node, "dir").toLower();
            if (direction == QLatin1String("rtl") || direction == QLatin1String("ltr"))
                result.html += QLatin1String(" dir=\"") + direction + QLatin1Char('"');
            result.html += QLatin1Char('>');
            space = true;
            return true;
        },
        [&](lxb_dom_node_t *node) {
            const QString text = textOf(node);

            result.html += escaped(text);
            for (const QChar c : text) {
                if (!c.isSpace()) {
                    ++result.textLength;
                    space = false;
                } else if (!space) {
                    ++result.textLength;
                    space = true;
                }
            }
        },
        [&](lxb_dom_node_t *node) {
            const QString tag = tagName(node);

            if (tag == QLatin1String("a")) {
                if (!openLinks.isEmpty() && openLinks.last() == node) {
                    openLinks.removeLast();
                    result.html += QLatin1String("</a>");
                }
            } else if (keptTags().contains(tag) && !isVoid(tag)) {
                result.html += QLatin1String("</") + tag + QLatin1Char('>');
            }
        });
    return result;
}
}
