#include "feedupdate.h"
#include "feed.h"
#include <QSettings>

FeedUpdater::FeedUpdater(Feed &feed)
    : feed(feed)
{
    connect(&feed, &Feed::ttlChanged, this, &FeedUpdater::resetUpdateTimer);
    connect(&feed, &Feed::customTtlChanged, this, &FeedUpdater::resetUpdateTimer);
    connect(&feed, &Feed::lastUpdateChanged, this, &FeedUpdater::resetUpdateTimer);
    connect(&feed, &Feed::skipDaysChanged, this, &FeedUpdater::resetUpdateTimer);
    connect(&feed, &Feed::skipHoursChanged, this, &FeedUpdater::resetUpdateTimer);
    connect(&feed, &Feed::scheduledUpdateChanged, this, &FeedUpdater::restartUpdateTimer);
    connect(&m_updateTimer, &QTimer::timeout, this, &FeedUpdater::timerTicked);
}

void FeedUpdater::timerTicked()
{
    if (feed.autoUpdateEnabled()) {
        feed.fetch();
        feed.setLastUpdate(QDateTime::currentDateTime());
    }
}

int FeedUpdater::ttlInUnits(int ttl, TtlType type)
{
    switch (type) {
    case TtlInMinutes:
        break;
    case TtlInHours:
        return ttl * 60;
    }
    return ttl;
}

MenuItem *findNearestCustomTtlSettings(MenuItem *item)
{
    if (item->useCustomTtl())
        return item;
    return item->parentItem() ? findNearestCustomTtlSettings(item->parentItem()) : nullptr;
}

void FeedUpdater::resetUpdateTimer()
{
    QSettings settings;
    qint64 ttl = feed.m_ttl > 0 ? feed.m_ttl : settings.value(QStringLiteral("defaultTTL"), 60).toInt();
    QDateTime nextUpdate;
    const MenuItem *ttlSettings = findNearestCustomTtlSettings(&feed);

    if (ttlSettings)
        ttl = ttlSettings->customTtl();
    else
        ttlSettings = &feed;
    if (feed.m_lastUpdate.isNull())
        feed.m_lastUpdate = QDateTime::currentDateTime();
    nextUpdate = QDateTime(feed.m_lastUpdate).addSecs(ttl * 60);
    // an overdue update happens now, so it is "now" which must not be skipped
    nextUpdate = std::max(nextUpdate, QDateTime::currentDateTime());

    // hints published by the feed are in GMT, user settings are in local time
    const bool inGmt = !ttlSettings->useCustomTtl();
    auto isSkipped = [ttlSettings, inGmt](const QDateTime &date) {
        const QDateTime value = inGmt ? date.toUTC() : date;

        return ttlSettings->isSkippedDay(value.date().dayOfWeek()) || ttlSettings->isSkippedHour(value.time().hour());
    };

    // checked together: skipping hours may lead into a skipped day
    for (int i = 0; i < 24 * 8 && isSkipped(nextUpdate); ++i)
        nextUpdate = nextUpdate.addSecs(3600);
    feed.setScheduledUpdate(nextUpdate);
}

void FeedUpdater::restartUpdateTimer()
{
    QDateTime now = QDateTime::currentDateTime();
    qint64 interval;

    if (now < feed.m_scheduledUpdate)
        interval = now.msecsTo(feed.m_scheduledUpdate);
    else
        interval = 500;
    m_updateTimer.stop();
    m_updateTimer.setInterval(interval);
    m_updateTimer.start();
}
