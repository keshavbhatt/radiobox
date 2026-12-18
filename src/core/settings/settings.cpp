#include "core/settings/settings.h"

#include "core/app_paths.h"
#include "core/logging.h"
#include "core/settings/settings_keys.h"

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace radiobird::core {

namespace {

struct Default
{
    QStringView key;
    QVariant value;
};

const std::array<Default, keys::kAll.size()>& defaults()
{
    static const std::array<Default, keys::kAll.size()> kTable{
        Default{.key = keys::kTheme, .value = u"system"_s},
        Default{.key = keys::kShowOtherApps, .value = true},
        Default{.key = keys::kVolume, .value = 80},
        Default{.key = keys::kWhatsNewSeen, .value = QString()},
    };
    return kTable;
}

struct ThemeName
{
    Settings::Theme theme;
    QStringView name;
};

constexpr std::array kThemeNames{
    ThemeName{.theme = Settings::Theme::System, .name = u"system"},
    ThemeName{.theme = Settings::Theme::Light, .name = u"light"},
    ThemeName{.theme = Settings::Theme::Dark, .name = u"dark"},
};

} // namespace

Settings::Settings(QObject* parent)
    : Settings(paths::settingsFile(), parent)
{}

Settings::Settings(const QString& file, QObject* parent)
    : QObject(parent)
    , m_store(file, QSettings::IniFormat)
{
    qCDebug(lcSettings) << "settings file" << m_store.fileName();
}

Settings::~Settings() = default;

QVariant Settings::defaultValue(QStringView key)
{
    const auto& table = defaults();
    const auto* const it = std::ranges::find(table, key, &Default::key);
    return it == table.end() ? QVariant() : it->value;
}

QVariant Settings::read(QStringView key) const
{
    return m_store.value(key, defaultValue(key));
}

void Settings::write(QStringView key, const QVariant& value)
{
    m_store.setValue(key, value);
}

Settings::Theme Settings::theme() const
{
    const QString name = read(keys::kTheme).toString();
    for (const ThemeName& entry : kThemeNames) {
        if (entry.name == name) {
            return entry.theme;
        }
    }
    return Theme::System;
}

void Settings::setTheme(Theme theme)
{
    if (theme == this->theme()) {
        return;
    }
    for (const ThemeName& entry : kThemeNames) {
        if (entry.theme == theme) {
            write(keys::kTheme, entry.name.toString());
        }
    }
    Q_EMIT themeChanged(theme);
}

bool Settings::showOtherApps() const
{
    return read(keys::kShowOtherApps).toBool();
}

void Settings::setShowOtherApps(bool show)
{
    if (show == showOtherApps()) {
        return;
    }
    write(keys::kShowOtherApps, show);
    Q_EMIT showOtherAppsChanged(show);
}

int Settings::volume() const
{
    bool ok = false;
    const int stored = read(keys::kVolume).toInt(&ok);
    return ok ? std::clamp(stored, kMinVolume, kMaxVolume) : defaultValue(keys::kVolume).toInt();
}

void Settings::setVolume(int volume)
{
    const int clamped = std::clamp(volume, kMinVolume, kMaxVolume);
    if (clamped == this->volume()) {
        return;
    }
    write(keys::kVolume, clamped);
    Q_EMIT volumeChanged(clamped);
}

QString Settings::whatsNewSeen() const
{
    return read(keys::kWhatsNewSeen).toString();
}

void Settings::setWhatsNewSeen(const QString& version)
{
    write(keys::kWhatsNewSeen, version);
}

} // namespace radiobird::core
