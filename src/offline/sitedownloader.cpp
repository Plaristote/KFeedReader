#include "sitedownloader.h"

#include <QSettings>

void SiteDownloader::setStorage(const QString &iniFile)
{
    m_storage = iniFile;
}

QString SiteDownloader::value(const QString &key) const
{
    const QList<Setting> all = settings();

    for (const Setting &setting : all) {
        if (setting.key != key)
            continue;

        const QString stored = m_storage.isEmpty() ? QString() : QSettings(m_storage, QSettings::IniFormat).value(id() + QLatin1Char('/') + key).toString();

        for (const Option &option : setting.options) {
            if (option.value == stored)
                return stored;
        }
        return setting.fallback;
    }
    return {};
}

void SiteDownloader::setValue(const QString &key, const QString &value)
{
    if (!m_storage.isEmpty())
        QSettings(m_storage, QSettings::IniFormat).setValue(id() + QLatin1Char('/') + key, value);
}
