#include "core/settings/settings.h"

#include "core/app_paths.h"
#include "core/logging.h"
#include "core/settings/settings_keys.h"

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace radiobox::core {

namespace {

struct Default
{
    QStringView key;
    QVariant value;
};

const std::array<Default, keys::kAll.size()>& defaults()
{
    static const std::array<Default, keys::kAll.size()> kTable{
        Default{.key = keys::kTheme, .value = u"dark"_s},
        Default{.key = keys::kShowOtherApps, .value = true},
        Default{.key = keys::kVolume, .value = 80},
        Default{.key = keys::kWhatsNewSeen, .value = QString()},
        Default{.key = keys::kMuted, .value = false},
        Default{.key = keys::kBuffer, .value = u"normal"_s},
        Default{.key = keys::kFadeBetweenStations, .value = true},
        Default{.key = keys::kPreferLightStream, .value = false},
        Default{.key = keys::kAudioDevice, .value = u"auto"_s},
        Default{.key = keys::kLoudnessLevelling, .value = true},
        Default{.key = keys::kEqualizer, .value = QByteArray()},
        Default{.key = keys::kVisualizer, .value = u"bars"_s},
        Default{.key = keys::kSleepMinutes, .value = 30},
        Default{.key = keys::kRecordingFolder, .value = QString()},
        Default{.key = keys::kRecordingPerSong, .value = true},
        Default{.key = keys::kRecordingNamePattern, .value = u"{artist} - {title}"_s},
        Default{.key = keys::kRecordingKeepMargin, .value = true},
        Default{.key = keys::kRecordingSkipIncomplete, .value = true},
        Default{.key = keys::kAlarm, .value = QByteArray()},
        Default{.key = keys::kPlayLastStation, .value = false},
        Default{.key = keys::kSongCovers, .value = true},
        Default{.key = keys::kFavouritesView, .value = u"cards"_s},
        Default{.key = keys::kHistoryView, .value = u"stations"_s},
        Default{.key = keys::kStartVolume, .value = u"asLeft"_s},
        Default{.key = keys::kDailyUpdate, .value = true},
        Default{.key = keys::kHomeCountry, .value = QString()},
        Default{.key = keys::kHideDead, .value = true},
        Default{.key = keys::kOnePerStation, .value = true},
        Default{.key = keys::kSearchOnline, .value = true},
        Default{.key = keys::kReportPlays, .value = true},
        Default{.key = keys::kKeepSongsDays, .value = 30},
        Default{.key = keys::kCloseToTray, .value = true},
        Default{.key = keys::kCloseNoteOff, .value = false},
        Default{.key = keys::kStartWithComputer, .value = false},
        Default{.key = keys::kStartInTray, .value = false},
        Default{.key = keys::kNotifySong, .value = false},
        Default{.key = keys::kNotifyRecording, .value = true},
        Default{.key = keys::kWelcomeDone, .value = false},
        Default{.key = keys::kTastes, .value = QStringList()},
        Default{.key = keys::kTextSize, .value = 1.0},
        Default{.key = keys::kAccent, .value = u"robin"_s},
        Default{.key = keys::kCoverColours, .value = true},
        Default{.key = keys::kCoverAccent, .value = true},
        Default{.key = keys::kWindowGeometry, .value = QString()},
    };
    return kTable;
}

struct ThemeName
{
    Settings::Theme theme;
    QStringView name;
};

struct BufferName
{
    Settings::Buffer buffer;
    QStringView name;
};

constexpr std::array kBufferNames{
    BufferName{.buffer = Settings::Buffer::Short, .name = u"short"},
    BufferName{.buffer = Settings::Buffer::Normal, .name = u"normal"},
    BufferName{.buffer = Settings::Buffer::Long, .name = u"long"},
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
    // An iterator: a plain pointer only in libstdc++, not with MSVC.
    const auto it = std::ranges::find(table, key, &Default::key); // NOLINT(readability-qualified-auto)
    return it == table.end() ? QVariant() : it->value;
}

QJsonObject Settings::exported() const
{
    QJsonObject values;
    for (const QStringView key : keys::kAll) {
        if (m_store.contains(key)) {
            const QVariant value = m_store.value(key);
            values.insert(key.toString(), value.typeId() == QMetaType::QByteArray
                                              ? QJsonValue(QString::fromUtf8(value.toByteArray()))
                                              : QJsonValue::fromVariant(value));
        }
    }
    return values;
}

int Settings::imported(const QJsonObject& values)
{
    static constexpr std::array kThisComputer{keys::kAudioDevice, keys::kRecordingFolder, keys::kStartWithComputer,
                                              keys::kWelcomeDone, keys::kWhatsNewSeen, keys::kWindowGeometry};
    int taken = 0;
    for (const QStringView key : keys::kAll) {
        const QJsonValue value = values.value(key);
        if (value.isUndefined() || value.isNull() || value.isObject() || std::ranges::find(kThisComputer, key) != kThisComputer.end()) {
            continue;
        }
        write(key, value.toVariant());
        ++taken;
    }
    m_store.sync();
    return taken;
}

QVariant Settings::read(QStringView key) const
{
    return m_store.value(key, defaultValue(key));
}

void Settings::write(QStringView key, const QVariant& value)
{
    const bool changed = read(key) != value;
    m_store.setValue(key, value);
    if (changed) {
        Q_EMIT valueChanged(key.toString());
    }
}

Settings::Theme Settings::theme() const
{
    // A name not known falls back to the default's.
    for (const QString& name : {read(keys::kTheme).toString(), defaultValue(keys::kTheme).toString()}) {
        for (const ThemeName& entry : kThemeNames) {
            if (entry.name == name) {
                return entry.theme;
            }
        }
    }
    return Theme::Dark;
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

bool Settings::writeBool(QStringView key, bool value)
{
    if (value == read(key).toBool()) {
        return false;
    }
    write(key, value);
    return true;
}

bool Settings::muted() const
{
    return read(keys::kMuted).toBool();
}

void Settings::setMuted(bool muted)
{
    if (writeBool(keys::kMuted, muted)) {
        Q_EMIT mutedChanged(muted);
    }
}

Settings::Buffer Settings::buffer() const
{
    const QString name = read(keys::kBuffer).toString();
    // An iterator: a plain pointer only in libstdc++, not with MSVC.
    const auto it = std::ranges::find(kBufferNames, name, &BufferName::name); // NOLINT(readability-qualified-auto)
    return it == kBufferNames.end() ? Buffer::Normal : it->buffer;
}

void Settings::setBuffer(Buffer buffer)
{
    if (buffer == this->buffer()) {
        return;
    }
    // An iterator: a plain pointer only in libstdc++, not with MSVC.
    const auto it = std::ranges::find(kBufferNames, buffer, &BufferName::buffer); // NOLINT(readability-qualified-auto)
    write(keys::kBuffer, it->name.toString());
    Q_EMIT bufferChanged(buffer);
}

bool Settings::fadeBetweenStations() const
{
    return read(keys::kFadeBetweenStations).toBool();
}

void Settings::setFadeBetweenStations(bool fade)
{
    if (writeBool(keys::kFadeBetweenStations, fade)) {
        Q_EMIT fadeBetweenStationsChanged(fade);
    }
}

bool Settings::preferLightStream() const
{
    return read(keys::kPreferLightStream).toBool();
}

void Settings::setPreferLightStream(bool prefer)
{
    if (writeBool(keys::kPreferLightStream, prefer)) {
        Q_EMIT preferLightStreamChanged(prefer);
    }
}

QString Settings::visualizer() const
{
    const QString mode = read(keys::kVisualizer).toString();
    return mode == u"wave" || mode == u"mirror" || mode == u"glow" || mode == u"ring" || mode == u"lights" || mode == u"fade" || mode == u"off" ? mode : u"bars"_s;
}

void Settings::setVisualizer(const QString& mode)
{
    write(keys::kVisualizer, mode == u"wave" || mode == u"mirror" || mode == u"glow" || mode == u"ring" || mode == u"lights" || mode == u"fade" || mode == u"off" ? mode : u"bars"_s);
}

int Settings::sleepMinutes() const
{
    bool ok = false;
    const int stored = read(keys::kSleepMinutes).toInt(&ok);
    return ok && stored > 0 ? std::min(stored, kMostSleepMinutes) : defaultValue(keys::kSleepMinutes).toInt();
}

void Settings::setSleepMinutes(int minutes)
{
    write(keys::kSleepMinutes, std::clamp(minutes, 1, kMostSleepMinutes));
}

QString Settings::audioDevice() const
{
    const QString name = read(keys::kAudioDevice).toString();
    return name.isEmpty() ? u"auto"_s : name;
}

void Settings::setAudioDevice(const QString& name)
{
    const QString device = name.isEmpty() ? u"auto"_s : name;
    if (device == audioDevice()) {
        return;
    }
    write(keys::kAudioDevice, device);
    Q_EMIT audioDeviceChanged(device);
}

bool Settings::loudnessLevelling() const
{
    return read(keys::kLoudnessLevelling).toBool();
}

void Settings::setLoudnessLevelling(bool on)
{
    if (writeBool(keys::kLoudnessLevelling, on)) {
        Q_EMIT loudnessLevellingChanged(on);
    }
}

QByteArray Settings::equalizer() const
{
    return read(keys::kEqualizer).toByteArray();
}

void Settings::setEqualizer(const QByteArray& json)
{
    write(keys::kEqualizer, json);
}

QString Settings::recordingFolder() const
{
    return read(keys::kRecordingFolder).toString();
}

void Settings::setRecordingFolder(const QString& folder)
{
    write(keys::kRecordingFolder, folder);
}

bool Settings::recordingPerSong() const
{
    return read(keys::kRecordingPerSong).toBool();
}

void Settings::setRecordingPerSong(bool perSong)
{
    write(keys::kRecordingPerSong, perSong);
}

QString Settings::recordingNamePattern() const
{
    const QString pattern = read(keys::kRecordingNamePattern).toString().trimmed();
    return pattern.isEmpty() ? defaultValue(keys::kRecordingNamePattern).toString() : pattern;
}

void Settings::setRecordingNamePattern(const QString& pattern)
{
    write(keys::kRecordingNamePattern, pattern);
}

bool Settings::recordingKeepMargin() const
{
    return read(keys::kRecordingKeepMargin).toBool();
}

void Settings::setRecordingKeepMargin(bool keep)
{
    write(keys::kRecordingKeepMargin, keep);
}

bool Settings::recordingSkipIncomplete() const
{
    return read(keys::kRecordingSkipIncomplete).toBool();
}

void Settings::setRecordingSkipIncomplete(bool skip)
{
    write(keys::kRecordingSkipIncomplete, skip);
}

QByteArray Settings::alarm() const
{
    return read(keys::kAlarm).toByteArray();
}

void Settings::setAlarm(const QByteArray& json)
{
    write(keys::kAlarm, json);
}

bool Settings::playLastStation() const
{
    return read(keys::kPlayLastStation).toBool();
}

void Settings::setPlayLastStation(bool play)
{
    write(keys::kPlayLastStation, play);
}

bool Settings::songCovers() const
{
    return read(keys::kSongCovers).toBool();
}

void Settings::setSongCovers(bool get)
{
    if (writeBool(keys::kSongCovers, get)) {
        Q_EMIT songCoversChanged(get);
    }
}

bool Settings::favouritesAsList() const
{
    return read(keys::kFavouritesView).toString() == u"list";
}

void Settings::setFavouritesAsList(bool list)
{
    write(keys::kFavouritesView, list ? u"list"_s : u"cards"_s);
}

bool Settings::historyShowsSongs() const
{
    return read(keys::kHistoryView).toString() == u"songs";
}

void Settings::setHistoryShowsSongs(bool songs)
{
    write(keys::kHistoryView, songs ? u"songs"_s : u"stations"_s);
}

QByteArray Settings::windowGeometry() const
{
    return QByteArray::fromBase64(read(keys::kWindowGeometry).toString().toLatin1());
}

void Settings::setWindowGeometry(const QByteArray& geometry)
{
    write(keys::kWindowGeometry, QString::fromLatin1(geometry.toBase64()));
}

} // namespace radiobox::core
