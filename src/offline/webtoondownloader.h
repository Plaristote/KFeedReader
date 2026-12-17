#pragma once

#include "sitedownloader.h"

// Episodes of webtoons.com: the feed only has a thumbnail, the pictures are listed by the page
class WebtoonDownloader : public PageDownloader
{
public:
    using PageDownloader::PageDownloader;

    QString id() const override;
    QString name() const override;
    QList<Setting> settings() const override;
    QUrl canonical(const QUrl &url) const override;
    Page read(const QString &html, const QUrl &url) const override;
};
