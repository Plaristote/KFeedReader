#include "feedupdate.h"
#include "feed.h"
#include <QSettings>
#include <algorithm>

FeedUpdater::FeedUpdater(Feed &feed)
    : feed(feed)
{
    connect(&feed, &Feed::ttlChanged, this, &FeedUpdater::resetUpdateTimer);
    connect(&feed, &Feed::scheduleSettingsChanged, this, &FeedUpdater::resetUpdateTimer);
    connect(&feed, &Feed::lastUpdateChanged, this, &FeedUpdater::resetUpdateTimer);
    connect(&feed, &Feed::scheduledUpdateChanged, this, &FeedUpdater::restartUpdateTimer);
    connect(&m_updateTimer, &QTimer::timeout, this, &FeedUpdater::timerTicked);
}

static MenuItem *findNearestCustomTtlSettings(MenuItem *item)
{
    if (item->useCustomTtl())
        return item;
    return item->parentItem() ? findNearestCustomTtlSettings(item->parentItem()) : nullptr;
}

static const int heartbeatMs = 30 * 1000;
static const int minRetryMinutes = 2;

void FeedUpdater::timerTicked()
{
    // the timer may have been late (computer asleep) or early (it is only a heartbeat): the clock is the judge
    if (QDateTime::currentDateTime() < feed.m_scheduledUpdate) {
        restartUpdateTimer();
        return;
    }
    m_updateTimer.stop();
    if (feed.autoUpdateEnabled()) {
        // the fetcher reports back through fetchSucceeded() or fetchFailed(), which schedule the next attempt
        feed.fetch();
    } else {
        // nothing to do now, but the schedule is still checked later (the setting can be turned on)
        feed.setScheduledUpdate(QDateTime::currentDateTime().addSecs(minRetryMinutes * 60));
        restartUpdateTimer();
    }
}

void FeedUpdater::fetchSucceeded()
{
    m_failures = 0;
    feed.setLastUpdate(QDateTime::currentDateTime());
    // lastUpdateChanged() reschedules; this covers a lastUpdate which did not change
    resetUpdateTimer();
}

void FeedUpdater::fetchFailed()
{
    // lastUpdate is left alone: the feed is not up to date. Try again soon, with growing delays, never later than the TTL.
    const qint64 minutes = std::min<qint64>(std::max<qint64>(ttlInMinutes(), minRetryMinutes), minRetryMinutes << std::min(m_failures, 10));

    m_failures++;
    feed.setScheduledUpdate(QDateTime::currentDateTime().addSecs(minutes * 60));
    restartUpdateTimer();
}

qint64 FeedUpdater::ttlInMinutes() const
{
    QSettings settings;
    qint64 ttl = feed.m_ttl > 0 ? feed.m_ttl : settings.value(QStringLiteral("defaultTTL"), 60).toInt();
    const MenuItem *ttlSettings = findNearestCustomTtlSettings(const_cast<Feed *>(&feed));

    return ttlSettings ? ttlSettings->customTtl() : ttl;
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

void FeedUpdater::resetUpdateTimer()
{
    qint64 ttl = ttlInMinutes();
    QDateTime nextUpdate;
    const MenuItem *ttlSettings = findNearestCustomTtlSettings(&feed);

    if (!ttlSettings)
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
        interval = std::min<qint64>(now.msecsTo(feed.m_scheduledUpdate), heartbeatMs);
    else
        interval = 500;
    m_updateTimer.stop();
    m_updateTimer.setInterval(interval);
    m_updateTimer.start();
}
