#pragma once

#include <QString>
#include <QUrl>

// Runs Mozilla's Readability.js without a web view.
// extract() is blocking and self-contained, should be called from a worker thread.
namespace ReaderExtractor
{
struct Result {
    bool ok = false;
    QString title;
    QString byline;
    QString content; // unsanitized HTML
    QUrl baseUrl; // relative addresses in content start from here
    QString error;
};

Result extract(const QString &pageHtml, const QUrl &pageUrl, int timeoutMs = 15000);
}
