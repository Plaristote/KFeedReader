#include "readerextractor.h"
#include "htmltools.h"

#include <QFile>
#include <QJSEngine>
#include <QJSValue>

#include <condition_variable>
#include <mutex>
#include <thread>

namespace
{
constexpr qsizetype maximumPageLength = 5 * 1024 * 1024;

QString readScript(const QString &name)
{
    QFile file(QStringLiteral(":/offline/") + name);

    if (!file.open(QIODevice::ReadOnly))
        return QString();

    QString source = QString::fromUtf8(file.readAll());

    // QJSEngine does not accept a catch clause without a binding (at least up to Qt 6.4).
    // The vendored files are patched here so they can be updated by copying them over.
    source.replace(QLatin1String("catch {"), QLatin1String("catch (ignored) {"));
    // It also ignores __proto__ in object literals, which JSDOMParser uses for inheritance
    source.replace(QLatin1String("  var JSDOMParser = function () {"),
                   QLatin1String("  [Comment, Text, Document, Element].forEach(function (type) {"
                                 " Object.setPrototypeOf(type.prototype, Node.prototype); });\n"
                                 "  var JSDOMParser = function () {"));
    // "extra" marks clutter for Readability, but it must not match "extract" (article excerpts)
    source.replace(QLatin1String("|disqus|extra|"), QLatin1String("|disqus|extra(?!ct)|"));
    // a block holding little but a player has no text, and would be cleared away as clutter
    source.replace(QLatin1String("      var isList = tag === \"ul\" || tag === \"ol\";\n"),
                   QLatin1String("      if ((this._getAllNodesWithTag(node, [\"audio\", \"video\"]).length) && this._getInnerText(node).length < 200)"
                                 " return false;\n"
                                 "      var isList = tag === \"ul\" || tag === \"ol\";\n"));
    // and so would the paragraph such a block is turned into
    source.replace(QLatin1String("\"iframe\",\n        ]).length;"),
                   QLatin1String("\"iframe\",\n          \"audio\",\n          \"video\",\n        ]).length;"));
    return source;
}

// Many sites say where the article body is. Readability only guesses, and can drop
// parts of articles made of several blocks. A marked body often holds advertising too,
// so it is only used when Readability lost its opening paragraph.
const char markedBodyScript[] = R"JS(
function markedBody(document, extracted) {
  var all = document.getElementsByTagName('*');
  var found = [];
  for (var i = 0; i < all.length; ++i) {
    var names = ' ' + (all[i].getAttribute('class') || '') + ' ';
    if (all[i].getAttribute('itemprop') === 'articleBody' || names.indexOf(' entry-content ') >= 0)
      found.push(all[i]);
  }
  if (found.length !== 1)
    return '';

  var body = found[0];
  var length = body.textContent.trim().length;
  if (length < 500)
    return '';

  var clutter = /(^|[\s_-])(share|sharing|sharedaddy|related|relatedposts|comments?|newsletter|subscribe|social|sidebar|promo|advert|ads?|breadcrumbs?)([\s_-]|$)/i;
  var unwanted = /^(script|style|noscript|nav|aside|form|button|template)$/i;
  var hidden = /display\s*:\s*none|visibility\s*:\s*hidden/i;

  (function clean(element) {
    var children = [];
    for (var i = 0; i < element.children.length; ++i)
      children.push(element.children[i]);
    children.forEach(function (child) {
      var marks = (child.getAttribute('class') || '') + ' ' + (child.getAttribute('id') || '');
      // a block holding much of the text is not clutter, whatever it is called
      var boxed = clutter.test(marks) && child.textContent.trim().length < length / 4;
      if (unwanted.test(child.tagName) || boxed || child.getAttribute('hidden') != null
          || hidden.test(child.getAttribute('style') || '')) {
        element.removeChild(child);
        return;
      }
      if (child.tagName === 'IMG') {
        var lazy = child.getAttribute('data-src') || child.getAttribute('data-lazy-src');
        var src = child.getAttribute('src') || '';
        if (lazy && (!src || src.indexOf('data:') === 0))
          child.setAttribute('src', lazy);
      }
      clean(child);
    });
  })(body);

  function flatten(text) { return text.replace(/\s+/g, ' ').trim(); }

  var paragraphs = body.getElementsByTagName('p');
  for (var k = 0; k < paragraphs.length; ++k) {
    var opening = flatten(paragraphs[k].textContent);
    if (opening.length >= 80)
      return flatten(extracted).indexOf(opening.slice(0, 80)) < 0 ? body.innerHTML : '';
  }
  return '';
}
)JS";

// Interrupts the engine when a page takes too long
class Watchdog
{
public:
    Watchdog(QJSEngine &engine, int timeoutMs)
        : m_thread([this, &engine, timeoutMs]() {
            std::unique_lock<std::mutex> lock(m_mutex);

            if (!m_condition.wait_for(lock, std::chrono::milliseconds(timeoutMs), [this]() {
                    return m_done;
                }))
                engine.setInterrupted(true);
        })
    {
    }

    ~Watchdog()
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_done = true;
        }
        m_condition.notify_one();
        m_thread.join();
    }

private:
    std::mutex m_mutex;
    std::condition_variable m_condition;
    bool m_done = false;
    std::thread m_thread;
};
}

ReaderExtractor::Result ReaderExtractor::extract(const QString &pageHtml, const QUrl &pageUrl, int timeoutMs)
{
    Result result;

    if (pageHtml.size() > maximumPageLength) {
        result.error = QStringLiteral("page too large");
        return result;
    }

    const QString markup = HtmlTools::toWellFormed(pageHtml);
    QJSEngine engine;
    Watchdog watchdog(engine, timeoutMs);

    // Readability also expects String.prototype.matchAll
    engine.evaluate(
        QStringLiteral("if (!String.prototype.matchAll) String.prototype.matchAll = function (pattern) {"
                       "  var all = new RegExp(pattern.source, pattern.flags.indexOf('g') < 0 ? pattern.flags + 'g' : pattern.flags);"
                       "  var matches = [], match;"
                       "  while ((match = all.exec(this)) !== null) { matches.push(match); if (match[0] === '') ++all.lastIndex; }"
                       "  return matches;"
                       "};"));
    // QJSEngine resolves addresses wrongly (it appends absolute ones to the base, at least in Qt 6.4).
    // Failing instead makes the scripts keep them as written, for the caller to resolve.
    engine.evaluate(
        QStringLiteral("URL = function (address, base) {"
                       "  if (base !== undefined || !/^[a-z][a-z0-9+.-]*:/i.test(address)) throw new TypeError('unsupported');"
                       "};"));
    engine.evaluate(QString::fromLatin1(markedBodyScript));

    for (const QString &name : {QStringLiteral("JSDOMParser.js"), QStringLiteral("Readability.js")}) {
        const QString source = readScript(name);

        if (source.isEmpty()) {
            result.error = name + QStringLiteral(" is missing from the resources");
            return result;
        }

        const QJSValue loaded = engine.evaluate(source, name);

        if (loaded.isError()) {
            result.error = loaded.toString();
            return result;
        }
    }

    QJSValue function =
        engine.evaluate(QStringLiteral("(function (markup, url) {"
                                       "  var document = new JSDOMParser().parse(markup, url);"
                                       "  var bases = document.getElementsByTagName('base');"
                                       "  var base = bases.length ? bases[0].getAttribute('href') || '' : '';"
                                       "  var article = new Readability(document).parse();"
                                       // parsed again: Readability changed the first document
                                       "  var marked = markedBody(new JSDOMParser().parse(markup, url), article && article.textContent || '');"
                                       "  if (!article && !marked) return null;"
                                       "  return { title: article && article.title || '', byline: article && article.byline || '',"
                                       "           content: marked || article.content || '', base: base };"
                                       "})"));
    const QJSValue article = function.call({markup, pageUrl.toString(QUrl::FullyEncoded)});

    if (engine.isInterrupted()) {
        result.error = QStringLiteral("extraction timed out");
    } else if (article.isError()) {
        result.error = article.toString();
    } else if (!article.isObject()) {
        result.error = QStringLiteral("no article found");
    } else {
        result.title = article.property(QStringLiteral("title")).toString();
        result.byline = article.property(QStringLiteral("byline")).toString();
        result.content = article.property(QStringLiteral("content")).toString();
        result.baseUrl = pageUrl.resolved(QUrl(article.property(QStringLiteral("base")).toString()));
        result.ok = !result.content.isEmpty();
    }
    return result;
}
