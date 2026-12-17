#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QUrl>
#include <functional>

// HTML helpers for offline articles, built on the lexbor HTML5 parser.
// Every function is reentrant and may be called from a worker thread.
namespace HtmlTools
{
// Decodes a downloaded page: BOM, then the Content-Type header, then <meta charset>, then UTF-8.
QString decode(const QByteArray &body, const QString &contentTypeHeader);

// Re-serialises a page as well-formed markup, which is what JSDOMParser expects.
QString toWellFormed(const QString &html);

// The addresses which an attribute holds on the images of one class inside the element with this id
QList<QUrl> imageAddresses(const QString &html, const QUrl &baseUrl, const QString &containerId, const QString &cssClass, const char *name);

// Given the absolute URL of an image, returns what to write in its src attribute.
// Returning an empty string drops the image and keeps its alternative text.
using ImageMapper = std::function<QString(const QUrl &)>;

// Something embedded in the text which the cleaned copy cannot show
struct Media {
    QString kind; // "audio", "video" or "embed" (a frame from another site)
    QUrl url;
    QString label;
};

struct Cleaned {
    QList<Media> media;
    QString html; // only allowed tags and attributes: no scripts, styles, frames or forms
    QList<QUrl> images; // absolute http(s) URLs, without duplicates, in document order
    int textLength = 0; // visible characters, white space collapsed
};

// Without a mapper, images keep their absolute remote URL.
Cleaned sanitize(const QString &html, const QUrl &baseUrl, const ImageMapper &mapper = {});
}
