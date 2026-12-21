#include "core/settings/settings.h"
#include "core/settings/settings_keys.h"

#include <algorithm>
#include <array>
#include <cmath>

using namespace Qt::StringLiterals;

namespace radiobox::core {

namespace {

constexpr std::array kTextSizes{1.0, 1.1, 1.25, 1.5};

} // namespace

bool Settings::startAtHalfVolume() const
{
    return read(keys::kStartVolume).toString() == u"half";
}

void Settings::setStartAtHalfVolume(bool half)
{
    write(keys::kStartVolume, half ? u"half"_s : u"asLeft"_s);
}

bool Settings::dailyUpdate() const
{
    return read(keys::kDailyUpdate).toBool();
}

void Settings::setDailyUpdate(bool on)
{
    writeBool(keys::kDailyUpdate, on);
}

QString Settings::homeCountry() const
{
    const QString code = read(keys::kHomeCountry).toString().trimmed().toUpper();
    return code.size() == 2 ? code : QString();
}

void Settings::setHomeCountry(const QString& code)
{
    const QString clean = code.trimmed().toUpper();
    write(keys::kHomeCountry, clean.size() == 2 ? clean : QString());
}

bool Settings::hideDead() const
{
    return read(keys::kHideDead).toBool();
}

void Settings::setHideDead(bool hide)
{
    writeBool(keys::kHideDead, hide);
}

bool Settings::onePerStation() const
{
    return read(keys::kOnePerStation).toBool();
}

void Settings::setOnePerStation(bool once)
{
    writeBool(keys::kOnePerStation, once);
}

bool Settings::searchOnline() const
{
    return read(keys::kSearchOnline).toBool();
}

void Settings::setSearchOnline(bool on)
{
    writeBool(keys::kSearchOnline, on);
}

bool Settings::reportPlays() const
{
    return read(keys::kReportPlays).toBool();
}

void Settings::setReportPlays(bool on)
{
    writeBool(keys::kReportPlays, on);
}

int Settings::keepSongsDays() const
{
    bool ok = false;
    const int days = read(keys::kKeepSongsDays).toInt(&ok);
    return ok && days > 0 ? std::min(days, kMostKeepSongsDays) : defaultValue(keys::kKeepSongsDays).toInt();
}

void Settings::setKeepSongsDays(int days)
{
    write(keys::kKeepSongsDays, std::clamp(days, 1, kMostKeepSongsDays));
}

bool Settings::closeToTray() const
{
    return read(keys::kCloseToTray).toBool();
}

void Settings::setCloseToTray(bool on)
{
    writeBool(keys::kCloseToTray, on);
}

bool Settings::closeNoteOff() const
{
    return read(keys::kCloseNoteOff).toBool();
}

void Settings::setCloseNoteOff(bool off)
{
    writeBool(keys::kCloseNoteOff, off);
}

bool Settings::startWithComputer() const
{
    return read(keys::kStartWithComputer).toBool();
}

void Settings::setStartWithComputer(bool on)
{
    writeBool(keys::kStartWithComputer, on);
}

bool Settings::startInTray() const
{
    return read(keys::kStartInTray).toBool();
}

void Settings::setStartInTray(bool on)
{
    writeBool(keys::kStartInTray, on);
}

bool Settings::notifySong() const
{
    return read(keys::kNotifySong).toBool();
}

void Settings::setNotifySong(bool on)
{
    writeBool(keys::kNotifySong, on);
}

bool Settings::notifyRecording() const
{
    return read(keys::kNotifyRecording).toBool();
}

void Settings::setNotifyRecording(bool on)
{
    writeBool(keys::kNotifyRecording, on);
}

bool Settings::welcomeDone() const
{
    return read(keys::kWelcomeDone).toBool();
}

void Settings::setWelcomeDone(bool done)
{
    writeBool(keys::kWelcomeDone, done);
}

QStringList Settings::tastes() const
{
    return read(keys::kTastes).toStringList();
}

void Settings::setTastes(const QStringList& styles)
{
    write(keys::kTastes, styles);
}

double Settings::textSize() const
{
    const double stored = read(keys::kTextSize).toDouble();
    // The nearest of the sizes the Appearance page offers.
    // An iterator: a plain pointer only in libstdc++, not with MSVC.
    const auto nearest = std::ranges::min_element( // NOLINT(readability-qualified-auto)
        kTextSizes, [stored](double a, double b) { return std::abs(a - stored) < std::abs(b - stored); });
    return *nearest;
}

void Settings::setTextSize(double size)
{
    write(keys::kTextSize, size);
}

QString Settings::accent() const
{
    return read(keys::kAccent).toString();
}

void Settings::setAccent(const QString& name)
{
    write(keys::kAccent, name);
}

bool Settings::coverColours() const
{
    return read(keys::kCoverColours).toBool();
}

void Settings::setCoverColours(bool on)
{
    write(keys::kCoverColours, on);
}

bool Settings::coverAccent() const
{
    return read(keys::kCoverAccent).toBool();
}

void Settings::setCoverAccent(bool on)
{
    write(keys::kCoverAccent, on);
}

} // namespace radiobox::core
