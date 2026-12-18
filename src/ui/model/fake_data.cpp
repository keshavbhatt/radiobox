#include "ui/model/fake_data.h"

#include <QHash>

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace radiobird::ui::model {

namespace {

struct Row
{
    const char16_t* key;
    const char16_t* name;
    const char16_t* country;
    const char16_t* styles;
    const char16_t* codec;
    int bitrate;
    int hue;
};

// The stations of the mocks (DOCS/mocks/rb/screens.js), with their tiles' hues.
constexpr std::array kRows{
    Row{u"jazz", u"Jazz Cellar", u"France", u"Jazz", u"AAC", 192, 262},
    Row{u"lofi", u"Lofi Harbour", u"Japan", u"Lo-fi", u"MP3", 128, 196},
    Row{u"gold", u"Bollywood Gold", u"India", u"Bollywood", u"AAC", 128, 38},
    Row{u"nord", u"Nordlys FM", u"Norway", u"Pop", u"MP3", 192, 210},
    Row{u"vinyl", u"Classic Vinyl 88", u"United States", u"Classic rock", u"MP3", 320, 8},
    Row{u"news", u"Newsline 24", u"United Kingdom", u"News", u"AAC", 96, 222},
    Row{u"dhun", u"Desi Dhun Radio", u"India", u"Hindi pop", u"MP3", 128, 322},
    Row{u"sol", u"Cafe del Sol", u"Spain", u"Chillout", u"AAC", 256, 28},
    Row{u"indie", u"Indie Shelf", u"Germany", u"Indie", u"Opus", 128, 150},
    Row{u"city", u"Tokyo City Pop", u"Japan", u"City pop", u"AAC", 192, 300},
    Row{u"tide", u"Deep Tide", u"Netherlands", u"Deep house", u"MP3", 320, 180},
    Row{u"raag", u"Raag Sagar", u"India", u"Classical", u"FLAC", 900, 52},
    Row{u"rock", u"Rock Depot", u"Canada", u"Rock", u"MP3", 192, 0},
    Row{u"attic", u"Chillhop Attic", u"Sweden", u"Chillhop", u"Opus", 96, 128},
    Row{u"sunr", u"Sunrise Bhakti", u"India", u"Devotional", u"MP3", 64, 44},
    Row{u"punj", u"Punjabi Junction", u"India", u"Punjabi", u"AAC", 128, 282},
    Row{u"bbop", u"Bebop Lounge", u"United States", u"Jazz", u"MP3", 128, 240},
    Row{u"swing", u"Swing Street", u"United Kingdom", u"Swing, Jazz", u"AAC", 128, 16},
    Row{u"smooth", u"Smooth Jazz Bay", u"Australia", u"Smooth jazz", u"MP3", 192, 200},
    Row{u"jfm", u"Jazzowa Fala", u"Poland", u"Jazz", u"MP3", 128, 340},
    Row{u"late", u"Late Night Jazz", u"United States", u"Jazz", u"AAC", 256, 230},
    Row{u"milano", u"Milano Jazz Club", u"Italy", u"Jazz", u"MP3", 192, 350},
    Row{u"harlem", u"Harlem Nights Jazz", u"United States", u"Jazz, Soul", u"MP3", 128, 270},
    Row{u"kyoto", u"Kyoto Jazz Lounge", u"Japan", u"Jazz", u"AAC", 192, 170},
    Row{u"zind", u"Radio Zindagi Lucknow", u"India", u"Hindi pop", u"MP3", 128, 12},
};

struct StyleRow
{
    const char16_t* name;
    int hue;
};

constexpr std::array kStyles{
    StyleRow{u"Pop", 330},      StyleRow{u"Rock", 8},        StyleRow{u"Jazz", 262},       StyleRow{u"Classical", 52},
    StyleRow{u"Bollywood", 38}, StyleRow{u"News", 222},      StyleRow{u"Lo-fi", 196},      StyleRow{u"Electronic", 180},
    StyleRow{u"Devotional", 44}, StyleRow{u"Talk", 100},     StyleRow{u"Hip hop", 286},    StyleRow{u"Oldies", 20},
};

constexpr int kStationCount = 69330;
constexpr int kVolume = 72;
constexpr int kRecorded = (4 * 60) + 12;
constexpr int kSleepLeft = (24 * 60) + 10;

const QStringList kFavourites{u"jazz"_s, u"gold"_s, u"lofi"_s, u"nord"_s, u"raag"_s, u"sol"_s,
                              u"indie"_s, u"tide"_s, u"dhun"_s, u"vinyl"_s, u"attic"_s, u"city"_s};
const QStringList kPinned{u"jazz"_s, u"gold"_s};
const QStringList kRecent{u"gold"_s, u"lofi"_s, u"news"_s, u"tide"_s, u"punj"_s, u"rock"_s};
const QStringList kPopularIndia{u"dhun"_s, u"punj"_s, u"raag"_s, u"sunr"_s, u"gold"_s, u"city"_s};
const QStringList kPopularIndiaFirst{u"gold"_s, u"dhun"_s, u"punj"_s, u"raag"_s, u"sunr"_s, u"city"_s};
const QStringList kTrending{u"sol"_s, u"attic"_s, u"vinyl"_s, u"nord"_s, u"indie"_s, u"bbop"_s};

Stations stations(const QStringList& keys, int count)
{
    Stations out;
    for (const QString& key : keys) {
        if (out.size() >= count) {
            break;
        }
        out << FakeData::station(key);
    }
    return out;
}

Song songOf(const QString& key)
{
    if (key == u"gold") {
        return {.artist = u"Meera Kapoor, Arjun Sethi"_s, .title = u"Chaand Si Raat"_s, .coverFile = {}};
    }
    if (key == u"lofi") {
        return {.artist = u"Kaito"_s, .title = u"Paper Lanterns"_s, .coverFile = {}};
    }
    return {.artist = u"Camille Darcy Trio"_s, .title = u"Blue Hour in Lyon"_s, .coverFile = {}};
}

PlayingState playing(const QString& key, bool withSong = true)
{
    PlayingState s;
    s.phase = PlayingState::Phase::Playing;
    s.station = FakeData::station(key);
    if (withSong) {
        s.song = songOf(key);
    }
    s.volume = kVolume;
    return s;
}

} // namespace

FakeCatalogue::~FakeCatalogue() = default;

int FakeCatalogue::stationCount() const
{
    return kStationCount;
}

QString FakeCatalogue::homeCountry() const
{
    return u"India"_s;
}

Stations FakeCatalogue::popularIn(const QString& country, int count) const
{
    if (country != u"India") {
        return {};
    }
    return stations(m_firstStart ? kPopularIndiaFirst : kPopularIndia, count);
}

Stations FakeCatalogue::trending(int count) const
{
    return stations(kTrending, count);
}

QList<Style> FakeCatalogue::topStyles(int count) const
{
    QList<Style> out;
    for (const StyleRow& row : kStyles) {
        if (out.size() >= count) {
            break;
        }
        out << Style{.name = QString::fromUtf16(row.name), .hue = row.hue};
    }
    return out;
}

void FakeCatalogue::setFirstStart(bool firstStart)
{
    m_firstStart = firstStart;
    Q_EMIT changed();
}

FakeLibrary::FakeLibrary(QObject* parent)
    : Library(parent)
    , m_favourites(kFavourites)
    , m_recent(kRecent)
{
}

FakeLibrary::~FakeLibrary() = default;

Stations FakeLibrary::favourites() const
{
    Stations out = stations(m_favourites, static_cast<int>(m_favourites.size()));
    for (Station& s : out) {
        s.pinned = kPinned.contains(s.id);
    }
    return out;
}

bool FakeLibrary::isFavourite(const QString& stationId) const
{
    return m_favourites.contains(stationId);
}

void FakeLibrary::setFavourite(const Station& station, bool favourite)
{
    if (favourite == m_favourites.contains(station.id)) {
        return;
    }
    if (favourite) {
        m_favourites << station.id;
    } else {
        m_favourites.removeAll(station.id);
    }
    Q_EMIT favouritesChanged();
}

Stations FakeLibrary::recentlyPlayed(int count) const
{
    return stations(m_recent, count);
}

void FakeLibrary::clear()
{
    m_favourites.clear();
    m_recent.clear();
    Q_EMIT favouritesChanged();
    Q_EMIT historyChanged();
}

FakePlayer::FakePlayer(const FakeLibrary& library, QObject* parent)
    : Player(parent)
    , m_library(library)
    , m_state(playing(u"jazz"_s))
{
}

FakePlayer::~FakePlayer() = default;

void FakePlayer::setState(const PlayingState& state)
{
    m_state = state;
    Q_EMIT stateChanged();
}

void FakePlayer::play(const Station& station)
{
    PlayingState next = playing(station.id);
    next.volume = m_state.volume;
    next.muted = m_state.muted;
    next.equalizerOn = m_state.equalizerOn;
    next.sleepSecondsLeft = m_state.sleepSecondsLeft;
    next.station = station;
    setState(next);
}

void FakePlayer::stop()
{
    if (!m_state.hasStation()) {
        return;
    }
    m_state.phase = PlayingState::Phase::Stopped;
    m_state.song = {};
    m_state.recording = false;
    Q_EMIT stateChanged();
}

void FakePlayer::playOrStop()
{
    if (m_state.isActive()) {
        stop();
    } else if (m_state.hasStation()) {
        play(m_state.station);
    }
}

void FakePlayer::retry()
{
    if (m_state.hasStation()) {
        play(m_state.station);
    }
}

void FakePlayer::step(int by)
{
    const Stations favourites = m_library.favourites();
    if (favourites.isEmpty()) {
        return;
    }
    const auto at = std::find_if(favourites.cbegin(), favourites.cend(),
                                 [this](const Station& s) { return s.id == m_state.station.id; });
    const auto size = favourites.size();
    const auto from = at == favourites.cend() ? (by > 0 ? size - 1 : 0) : at - favourites.cbegin();
    play(favourites.at(((from + by) % size + size) % size));
}

void FakePlayer::playPreviousFavourite()
{
    step(-1);
}

void FakePlayer::playNextFavourite()
{
    step(1);
}

void FakePlayer::setVolume(int volume)
{
    volume = std::clamp(volume, 0, 100);
    if (volume == m_state.volume && !m_state.muted) {
        return;
    }
    m_state.volume = volume;
    m_state.muted = false;
    Q_EMIT stateChanged();
}

void FakePlayer::setMuted(bool muted)
{
    if (muted == m_state.muted) {
        return;
    }
    m_state.muted = muted;
    Q_EMIT stateChanged();
}

void FakePlayer::setRecording(bool recording)
{
    if (recording == m_state.recording || (recording && m_state.phase != PlayingState::Phase::Playing)) {
        return;
    }
    m_state.recording = recording;
    m_state.recordedSeconds = recording ? kRecorded : 0;
    Q_EMIT stateChanged();
}

FakeData::FakeData()
    : m_player(m_library)
{
}

Station FakeData::station(const QString& key)
{
    for (const Row& row : kRows) {
        if (key == QStringView(row.key)) {
            Station s;
            s.id = key;
            s.name = QString::fromUtf16(row.name);
            s.country = QString::fromUtf16(row.country);
            s.styles = QString::fromUtf16(row.styles);
            s.codec = QString::fromUtf16(row.codec);
            s.bitrate = row.bitrate;
            s.hue = row.hue;
            return s;
        }
    }
    return {};
}

QStringList FakeData::barStates()
{
    return {u"nothing"_s, u"stopped"_s,   u"connecting"_s, u"playing"_s,   u"nosong"_s, u"reconnecting"_s,
            u"error"_s,   u"recording"_s, u"sleep"_s,      u"equalizer"_s, u"rec-other"_s, u"muted"_s};
}

bool FakeData::apply(const QString& name)
{
    if (name == u"home:first-start") {
        m_library.clear();
        m_catalogue.setFirstStart(true);
        m_player.setState(PlayingState{});
        return true;
    }
    if (!name.startsWith(u"bar:")) {
        return false;
    }
    const QString bar = name.mid(4);
    PlayingState s = playing(u"jazz"_s);
    if (bar == u"nothing") {
        s = PlayingState{};
    } else if (bar == u"stopped") {
        s = playing(u"gold"_s, false);
        s.phase = PlayingState::Phase::Stopped;
    } else if (bar == u"connecting") {
        s = playing(u"jazz"_s, false);
        s.phase = PlayingState::Phase::Connecting;
    } else if (bar == u"nosong") {
        s = playing(u"news"_s, false);
    } else if (bar == u"reconnecting") {
        s = playing(u"jazz"_s, false);
        s.phase = PlayingState::Phase::Reconnecting;
    } else if (bar == u"error") {
        s = playing(u"rock"_s, false);
        s.phase = PlayingState::Phase::NotAnswering;
    } else if (bar == u"recording") {
        s.recording = true;
        s.recordedSeconds = kRecorded;
        s.sleepSecondsLeft = kSleepLeft;
        s.equalizerOn = true;
    } else if (bar == u"sleep") {
        s.sleepSecondsLeft = kSleepLeft;
    } else if (bar == u"equalizer") {
        s.equalizerOn = true;
    } else if (bar == u"rec-other") {
        s.recordingOther = station(u"gold"_s).name;
        s.recordedSeconds = kRecorded;
    } else if (bar == u"muted") {
        s.muted = true;
    } else if (bar != u"playing") {
        return false;
    }
    m_player.setState(s);
    return true;
}

} // namespace radiobird::ui::model
