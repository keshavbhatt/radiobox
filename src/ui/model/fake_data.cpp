#include "ui/model/fake_data.h"

#include <QFileInfo>
#include <QTimer>

#include <QHash>

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace radiobox::ui::model {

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
    Row{u"lis", u"Blue Note Lisboa", u"Portugal", u"Jazz", u"AAC", 256, 215},
    Row{u"cph", u"Copenhagen Jazz Nights", u"Denmark", u"Jazz", u"MP3", 192, 190},
    Row{u"sao", u"Sao Paulo Jazz", u"Brazil", u"Jazz, Bossa nova", u"AAC", 192, 140},
    Row{u"berl", u"Jazz Radio Berlin", u"Germany", u"Jazz", u"AAC", 192, 60},
    Row{u"mtl", u"Montreal Jazz Club", u"Canada", u"Jazz", u"AAC", 128, 320},
};

// Stations that have not answered lately, as the mocks grey them.
const QStringList kNotAnswering{u"swing"_s};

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

constexpr int kStationCount = 64330;
constexpr int kVolume = 72;
constexpr int kRecorded = (4 * 60) + 12;
constexpr int kSleepLeft = (24 * 60) + 10;

const QStringList kFavourites{u"jazz"_s, u"gold"_s, u"lofi"_s, u"nord"_s, u"raag"_s, u"sol"_s,
                              u"indie"_s, u"tide"_s, u"dhun"_s, u"vinyl"_s, u"attic"_s, u"city"_s};
const QStringList kPinned{u"jazz"_s, u"gold"_s};
const QStringList kMorning{u"nord"_s, u"vinyl"_s, u"attic"_s};
const QStringList kWork{u"jazz"_s, u"lofi"_s, u"sol"_s, u"indie"_s, u"tide"_s};
const QStringList kHindi{u"gold"_s, u"raag"_s, u"dhun"_s};
const QStringList kImported{u"vinyl"_s, u"news"_s,   u"attic"_s,  u"rock"_s, u"sunr"_s, u"punj"_s,
                            u"bbop"_s,  u"swing"_s,  u"smooth"_s, u"jfm"_s,  u"late"_s, u"milano"_s};
/// How many favourites the imported folder holds in the mocks, most of them not drawn.
constexpr int kImportedCount = 27;
/// What the mocks find to import: Shortwave's stations, and those of a file already kept.
constexpr int kImportedAlready = 4;
/// How much louder the mocks have Jazz Cellar play than the other stations.
constexpr int kJazzLoudness = 20;
const QStringList kRecent{u"gold"_s, u"lofi"_s, u"news"_s, u"tide"_s, u"punj"_s, u"rock"_s};
const QStringList kPopularIndia{u"dhun"_s, u"punj"_s, u"raag"_s, u"sunr"_s, u"gold"_s, u"city"_s};
const QStringList kPopularIndiaFirst{u"gold"_s, u"dhun"_s, u"punj"_s, u"raag"_s, u"sunr"_s, u"city"_s};
const QStringList kTrending{u"sol"_s, u"attic"_s, u"vinyl"_s, u"nord"_s, u"indie"_s, u"bbop"_s};
const QStringList kTopVoted{u"raag"_s, u"sol"_s, u"jazz"_s, u"vinyl"_s, u"tide"_s, u"city"_s};

// The searches the mocks draw: "jazz", narrowed to 192 kbps, and to AAC; what the online list adds.
const QStringList kJazz{u"jazz"_s, u"bbop"_s, u"smooth"_s, u"late"_s, u"swing"_s, u"milano"_s, u"jfm"_s, u"harlem"_s};
const QStringList kJazzHigh{u"jazz"_s, u"late"_s, u"smooth"_s, u"milano"_s, u"kyoto"_s};
const QStringList kJazzAac{u"jazz"_s, u"late"_s, u"swing"_s, u"kyoto"_s, u"berl"_s, u"lis"_s, u"sao"_s, u"mtl"_s};
const QStringList kJazzOnline{u"lis"_s, u"cph"_s, u"sao"_s};
constexpr int kJazzCount = 1284;
constexpr int kJazzAacCount = 312;
constexpr int kHighBitrate = 192;

struct ChoiceRow
{
    const char16_t* key;
    const char16_t* label;
    int count;
};

constexpr std::array kCountries{
    ChoiceRow{u"IN", u"India", 4180},          ChoiceRow{u"US", u"United States", 9420},
    ChoiceRow{u"DE", u"Germany", 5310},        ChoiceRow{u"GB", u"United Kingdom", 2760},
    ChoiceRow{u"FR", u"France", 2410},         ChoiceRow{u"BR", u"Brazil", 2150},
    ChoiceRow{u"JP", u"Japan", 640},           ChoiceRow{u"ES", u"Spain", 1980},
    ChoiceRow{u"IT", u"Italy", 1720},          ChoiceRow{u"CA", u"Canada", 1530},
};
constexpr std::array kLanguages{
    ChoiceRow{u"hindi", u"Hindi", 3900},      ChoiceRow{u"english", u"English", 21000},
    ChoiceRow{u"spanish", u"Spanish", 7400},  ChoiceRow{u"german", u"German", 5200},
    ChoiceRow{u"french", u"French", 2600},    ChoiceRow{u"punjabi", u"Punjabi", 610},
    ChoiceRow{u"tamil", u"Tamil", 540},       ChoiceRow{u"portuguese", u"Portuguese", 2300},
    ChoiceRow{u"japanese", u"Japanese", 520}, ChoiceRow{u"arabic", u"Arabic", 1400},
};
constexpr std::array kFormats{
    ChoiceRow{u"MP3", u"MP3", 41000}, ChoiceRow{u"AAC", u"AAC", 15200}, ChoiceRow{u"Opus", u"Opus", 1900},
    ChoiceRow{u"Vorbis", u"Vorbis", 1200}, ChoiceRow{u"FLAC", u"FLAC", 160},
};
constexpr int kCountryCount = 234;
constexpr int kLanguageCount = 159;
constexpr int kStyleCount = 300;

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

/// RADIOBOX_DEBUG_HARD_TEXT=1: the stations named in long words and other scripts, and their
/// songs, for checking clipping, elision and right to left text.
bool hardText()
{
    static const bool hard = qEnvironmentVariableIsSet("RADIOBOX_DEBUG_HARD_TEXT");
    return hard;
}

struct HardRow
{
    const char16_t* key;
    const char16_t* name;
    const char16_t* country;
    const char16_t* artist;
    const char16_t* title;
};

constexpr std::array kHard{
    HardRow{u"jazz", u"Jazz Cellar Late Night Sessions, Live from the Left Bank of Paris, Every Night 24h",
            u"Saint Vincent and the Grenadines", u"Camille Darcy Trio with the Orchestre National de Lyon",
            u"Blue Hour in Lyon (Live at the Cellar, Second Set, Recorded on a Rainy Tuesday Night in November "
            u"with the Whole Band and a Few Friends Who Came Along), Including the Long Piano Introduction, the "
            u"Bass Solo, the Drum Break and the Encore That Nobody Expected, Remastered for the Radio in 2026"},
    HardRow{u"gold", u"बॉलीवुड गोल्ड रेडियो दिल्ली", u"India", u"लता मंगेशकर", u"लग जा गले"},
    HardRow{u"lofi", u"東京ローファイ・ハーバー放送局", u"Japan", u"海斗", u"紙の灯籠と雨の夜"},
    HardRow{u"nord", u"إذاعة نجوم إف إم القاهرة", u"Egypt", u"فيروز", u"Shatt Iskandaria شط اسكندرية"},
    HardRow{u"vinyl", u"רדיו גלי ישראל 88", u"Israel", u"עומר אדם", u"תל אביב בלילה"},
    HardRow{u"news", u"中央人民广播电台 中国之声", u"The United Kingdom Of Great Britain And Northern Ireland",
            u"新闻", u"整点新闻"},
    HardRow{u"dhun", u"สถานีวิทยุคลื่นความคิด กรุงเทพ", u"Thailand", u"บอดี้สแลม", u"ความเชื่อ"},
    HardRow{u"sol", u"சூரியன் எஃப்எம் சென்னை 93.5", u"India", u"அனிருத்", u"வாத்தி கம்மிங்"},
    HardRow{u"indie", u"🎧 Indie Shelf 🎸🔥 Berlin", u"Germany", u"Die Ärzte 🎤", u"Schrei nach Liebe 💔"},
    HardRow{u"tide", u"Z\u0308e\u0301phyr De\u0301e\u0301p Ti\u0301de\u0301 Ra\u0308\u0323dio\u0301", u"Netherlands",
            u"Ma\u0301re\u0303a\u0308", u"Lo\u0300w\u0301 Ti\u0303de"},
    HardRow{u"raag", u"Raag Sagar راگ ساگر रागसागर", u"India", u"Pandit Jasraj", u"Raag Darbari دربار"},
    HardRow{u"city", u"도쿄 시티 팝 라디오", u"Japan", u"竹内まりや", u"プラスティック・ラブ"},
};

/// RADIOBOX_DEMO_LOGOS=<folder>: the stations' logos, <key>.png there (the store pictures use
/// DOCS/mocks/rb/img/logos); without it they show their lettered tiles.
QString demoLogo(const QString& key)
{
    static const QString folder = qEnvironmentVariable("RADIOBOX_DEMO_LOGOS");
    if (folder.isEmpty()) {
        return {};
    }
    const QString file = folder + u'/' + key + u".png"_s;
    return QFileInfo::exists(file) ? file : QString();
}

const HardRow* hardRow(QStringView key)
{
    if (!hardText()) {
        return nullptr;
    }
    for (const HardRow& row : kHard) {
        if (key == QStringView(row.key)) {
            return &row;
        }
    }
    return nullptr;
}

Song songOf(const QString& key)
{
    if (const HardRow* hard = hardRow(key)) {
        return {.artist = QString::fromUtf16(hard->artist), .title = QString::fromUtf16(hard->title), .coverFile = {}, .coverFrom = {}};
    }
    if (key == u"gold") {
        return {.artist = u"Meera Kapoor, Arjun Sethi"_s, .title = u"Chaand Si Raat"_s, .coverFile = {}, .coverFrom = {}};
    }
    if (key == u"lofi") {
        return {.artist = u"Kaito"_s, .title = u"Paper Lanterns"_s, .coverFile = {}, .coverFrom = {}};
    }
    return {.artist = u"Camille Darcy Trio"_s, .title = u"Blue Hour in Lyon"_s, .coverFile = {}, .coverFrom = {}};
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
    // The first part of the list that comes with the app, while the rest is put in.
    return m_settingUp ? 1000 : kStationCount;
}

void FakeCatalogue::setSettingUp(bool settingUp)
{
    m_settingUp = settingUp;
    Q_EMIT changed();
}

QString FakeCatalogue::homeCountry() const
{
    for (const ChoiceRow& row : kCountries) {
        if (QString::fromUtf16(row.key) == m_homeCode) {
            return QString::fromUtf16(row.label);
        }
    }
    return {};
}

void FakeCatalogue::setHomeCountryCode(const QString& code)
{
    m_homeCode = code;
    Q_EMIT changed();
}

QString FakeCatalogue::homeCountryCode() const
{
    return m_homeCode;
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

Stations FakeCatalogue::topVoted(int count) const
{
    return stations(kTopVoted, count);
}

QList<Choice> FakeCatalogue::choices(ChoiceKind kind, int count) const
{
    QList<Choice> out;
    const auto add = [&out, count](const auto& rows) {
        for (const ChoiceRow& row : rows) {
            if (count >= 0 && out.size() >= count) {
                break;
            }
            out << Choice{.key = QString::fromUtf16(row.key), .label = QString::fromUtf16(row.label), .count = row.count};
        }
    };
    switch (kind) {
    case ChoiceKind::Country:
        add(kCountries);
        break;
    case ChoiceKind::Language:
        add(kLanguages);
        break;
    case ChoiceKind::Format:
        add(kFormats);
        break;
    case ChoiceKind::Style:
        for (const Style& style : topStyles(count < 0 ? static_cast<int>(kStyles.size()) : count)) {
            out << Choice{.key = style.name.toLower(), .label = style.name, .count = 0};
        }
        break;
    }
    return out;
}

int FakeCatalogue::choiceCount(ChoiceKind kind) const
{
    switch (kind) {
    case ChoiceKind::Country:
        return kCountryCount;
    case ChoiceKind::Language:
        return kLanguageCount;
    case ChoiceKind::Style:
        return kStyleCount;
    case ChoiceKind::Format:
        break;
    }
    return static_cast<int>(kFormats.size());
}

QStringList FakeCatalogue::keysFor(const SearchQuery& query) const
{
    const bool jazz = query.text.trimmed().compare(u"jazz", Qt::CaseInsensitive) == 0 && query.country.isEmpty() &&
                      query.language.isEmpty() && query.style.isEmpty();
    if (jazz) {
        if (query.format == u"AAC") {
            return kJazzAac;
        }
        return query.minBitrate >= kHighBitrate ? kJazzHigh : kJazz;
    }
    QStringList keys;
    const QString text = query.text.trimmed();
    for (const Row& row : kRows) {
        const Station s = FakeData::station(QString::fromUtf16(row.key));
        const bool matches =
            (text.isEmpty() || s.name.contains(text, Qt::CaseInsensitive) || s.styles.contains(text, Qt::CaseInsensitive) ||
             s.country.contains(text, Qt::CaseInsensitive)) &&
            (query.style.isEmpty() || s.styles.contains(query.style, Qt::CaseInsensitive)) &&
            (query.country.isEmpty() || s.country == query.country ||
             std::any_of(kCountries.cbegin(), kCountries.cend(),
                         [&](const ChoiceRow& c) { return query.country == c.key && s.country == c.label; })) &&
            (query.format.isEmpty() || s.codec == query.format) && s.bitrate >= query.minBitrate;
        if (matches && !kJazzOnline.contains(s.id)) {
            keys << s.id;
        }
    }
    if (query.sort == Sort::Name) {
        std::sort(keys.begin(), keys.end(),
                  [](const QString& a, const QString& b) { return FakeData::station(a).name < FakeData::station(b).name; });
    }
    return keys;
}

Stations FakeCatalogue::search(const SearchQuery& query, int count, int offset) const
{
    if (query.isEmpty()) {
        return {};
    }
    return stations(keysFor(query).mid(offset), count);
}

quint64 FakeCatalogue::requestSearch(const SearchQuery& query, int offset, int count, bool withCount)
{
    const quint64 ticket = ++m_ticket;
    QMetaObject::invokeMethod(
        this,
        [this, ticket, query, offset, count, withCount] {
            if (ticket > m_dropBelow) {
                Q_EMIT searchAnswered(ticket, withCount ? searchCount(query) : -1, search(query, count, offset));
            }
        },
        Qt::QueuedConnection);
    return ticket;
}

int FakeCatalogue::searchCount(const SearchQuery& query) const
{
    if (query.isEmpty()) {
        return 0;
    }
    const QStringList keys = keysFor(query);
    if (keys == kJazz) {
        return kJazzCount;
    }
    if (keys == kJazzAac) {
        return kJazzAacCount;
    }
    return static_cast<int>(keys.size());
}

void FakeCatalogue::requestSuggestions(const QString& text)
{
    QMetaObject::invokeMethod(
        this, [this, text] { Q_EMIT suggestionsAnswered(text, suggestions(text)); }, Qt::QueuedConnection);
}

QStringList FakeCatalogue::suggestions(const QString& text) const
{
    if (text.contains(u"zindgi", Qt::CaseInsensitive)) {
        return {u"radio zindagi"_s, u"lucknow"_s};
    }
    if (text.compare(u"bollywod", Qt::CaseInsensitive) == 0) {
        return {u"bollywood"_s};
    }
    return {};
}

void FakeCatalogue::searchOnline(const SearchQuery& query)
{
    m_onlineText = query.text;
}

void FakeCatalogue::cancelOnlineSearch()
{
    m_onlineText.clear();
}

void FakeCatalogue::vote(const Station& station)
{
    // Counted, as radio-browser.info answers a first vote.
    QTimer::singleShot(0, this, [this, name = station.name] { Q_EMIT voteAnswered(name, true, true); });
}

void FakeCatalogue::hide(const Station& /*station*/) {}

void FakeCatalogue::answerOnline(const QString& how)
{
    if (how == u"checking") {
        Q_EMIT onlineSearchStarted(m_onlineText);
    } else if (how == u"found") {
        Stations added = stations(kJazzOnline, static_cast<int>(kJazzOnline.size()));
        for (Station& s : added) {
            s.isNew = true;
        }
        Q_EMIT onlineSearchFinished(m_onlineText, added);
    } else {
        Q_EMIT onlineSearchUnavailable(m_onlineText);
    }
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
    , m_pinned(kPinned)
    , m_folders{{u"1"_s, u"Morning"_s, kMorning}, {u"2"_s, u"Work"_s, kWork}, {u"3"_s, u"Hindi"_s, kHindi}}
    , m_recent(kRecent)
{
}

FakeLibrary::~FakeLibrary() = default;

QStringList FakeLibrary::ordered(const QStringList& keys) const
{
    QStringList out;
    for (const QString& key : m_favourites) {
        if (m_pinned.contains(key) && keys.contains(key)) {
            out << key;
        }
    }
    for (const QString& key : m_favourites) {
        if (!m_pinned.contains(key) && keys.contains(key)) {
            out << key;
        }
    }
    return out;
}

Stations FakeLibrary::favourites() const
{
    return favouritesIn({});
}

Stations FakeLibrary::favouritesIn(const QString& folderId) const
{
    QStringList keys = m_favourites;
    if (!folderId.isEmpty()) {
        keys.clear();
        for (const FakeFolder& f : m_folders) {
            if (f.id == folderId) {
                keys = f.keys;
            }
        }
    }
    QStringList order = ordered(keys);
    if (m_imported && folderId == m_folders.constLast().id) {
        order = keys;
    }
    Stations out;
    for (const QString& key : std::as_const(order)) {
        Station s = m_own.contains(key) ? m_own.value(key) : FakeData::station(key);
        if (!s.isValid()) {
            continue;
        }
        s.pinned = m_pinned.contains(s.id);
        s.loudness = m_loudness.value(s.id, s.id == u"jazz" ? kJazzLoudness : 0);
        for (const FakeFolder& f : m_folders) {
            if (f.keys.contains(s.id)) {
                s.folderId = f.id;
            }
        }
        out << s;
    }
    return out;
}

int FakeLibrary::favouriteCount(const QString& folderId) const
{
    if (folderId.isEmpty()) {
        return static_cast<int>(m_favourites.size()) + (m_imported ? kImportedCount : 0);
    }
    for (const FakeFolder& f : m_folders) {
        if (f.id == folderId) {
            if (f.name == u"my-stations") {
                return kImportedCount;
            }
            return static_cast<int>(std::count_if(f.keys.cbegin(), f.keys.cend(),
                                                  [this](const QString& k) { return m_favourites.contains(k); }));
        }
    }
    return 0;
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
        m_removedAt.insert(station.id, static_cast<int>(m_favourites.indexOf(station.id)));
        m_favourites.removeAll(station.id);
    }
    Q_EMIT favouritesChanged();
    Q_EMIT foldersChanged();
}

void FakeLibrary::undoRemove(const Station& station)
{
    const auto at = m_removedAt.constFind(station.id);
    if (at == m_removedAt.cend() || m_favourites.contains(station.id)) {
        return;
    }
    m_favourites.insert(std::clamp(*at, 0, static_cast<int>(m_favourites.size())), station.id);
    m_removedAt.erase(at);
    Q_EMIT favouritesChanged();
    Q_EMIT foldersChanged();
}

void FakeLibrary::setPinned(const Station& station, bool pinned)
{
    m_pinned.removeAll(station.id);
    if (pinned) {
        m_pinned << station.id;
    }
    Q_EMIT favouritesChanged();
}

void FakeLibrary::moveFavourite(const Station& station, int index, const QString& folderId)
{
    const Stations shown = favouritesIn(folderId);
    if (index < 0 || index >= shown.size() || !m_favourites.contains(station.id)) {
        return;
    }
    const QString& target = shown.at(index).id;
    if (target == station.id) {
        return;
    }
    m_favourites.removeAll(station.id);
    const auto at = m_favourites.indexOf(target);
    const bool down = std::find_if(shown.cbegin(), shown.cend(), [&](const Station& s) { return s.id == station.id; }) -
                          shown.cbegin() <
                      index;
    m_favourites.insert(down ? at + 1 : at, station.id);
    Q_EMIT favouritesChanged();
}

void FakeLibrary::moveToFolder(const Station& station, const QString& folderId)
{
    for (FakeFolder& f : m_folders) {
        f.keys.removeAll(station.id);
        if (f.id == folderId) {
            f.keys << station.id;
        }
    }
    Q_EMIT favouritesChanged();
    Q_EMIT foldersChanged();
}

void FakeLibrary::sortFavourites(FavouriteOrder order)
{
    if (order == FavouriteOrder::Name) {
        std::sort(m_favourites.begin(), m_favourites.end(), [](const QString& a, const QString& b) {
            return FakeData::station(a).name.compare(FakeData::station(b).name, Qt::CaseInsensitive) < 0;
        });
    } else {
        std::stable_sort(m_favourites.begin(), m_favourites.end(), [this](const QString& a, const QString& b) {
            const auto rank = [this](const QString& k) {
                const auto at = m_recent.indexOf(k);
                return at < 0 ? m_recent.size() : at;
            };
            return rank(a) < rank(b);
        });
    }
    Q_EMIT favouritesChanged();
}

QList<Folder> FakeLibrary::folders() const
{
    QList<Folder> out;
    for (const FakeFolder& f : m_folders) {
        out << Folder{f.id, f.name, favouriteCount(f.id)};
    }
    return out;
}

QString FakeLibrary::addFolder(const QString& name)
{
    // An id never given before, though folders may have been deleted.
    int last = 0;
    for (const FakeFolder& f : std::as_const(m_folders)) {
        last = std::max(last, f.id.toInt());
    }
    if (m_removedFolder) {
        last = std::max(last, m_removedFolder->first.id.toInt());
    }
    const QString id = QString::number(last + 1);
    m_folders << FakeFolder{id, name, {}};
    Q_EMIT foldersChanged();
    return id;
}

bool FakeLibrary::renameFolder(const QString& folderId, const QString& name)
{
    for (FakeFolder& f : m_folders) {
        if (f.id == folderId && !name.trimmed().isEmpty()) {
            f.name = name.trimmed();
            Q_EMIT foldersChanged();
            return true;
        }
    }
    return false;
}

bool FakeLibrary::removeFolder(const QString& folderId)
{
    for (int i = 0; i < m_folders.size(); ++i) {
        if (m_folders.at(i).id == folderId) {
            m_removedFolder = std::pair{m_folders.takeAt(i), i};
            Q_EMIT foldersChanged();
            Q_EMIT favouritesChanged();
            return true;
        }
    }
    return false;
}

void FakeLibrary::undoRemoveFolder()
{
    if (!m_removedFolder) {
        return;
    }
    auto [folder, at] = *m_removedFolder;
    m_removedFolder.reset();
    // Its stations, as long as they are still favourites.
    folder.keys.erase(std::remove_if(folder.keys.begin(), folder.keys.end(),
                                     [this](const QString& key) { return !m_favourites.contains(key); }),
                      folder.keys.end());
    for (FakeFolder& other : m_folders) {
        for (const QString& key : std::as_const(folder.keys)) {
            other.keys.removeAll(key);
        }
    }
    m_folders.insert(std::clamp(at, 0, static_cast<int>(m_folders.size())), folder);
    Q_EMIT foldersChanged();
    Q_EMIT favouritesChanged();
}

void FakeLibrary::checkAddress(const QString& address)
{
    m_checking = address;
    if (!m_checksHeld) {
        QTimer::singleShot(0, this, &FakeLibrary::answerCheck);
    }
}

void FakeLibrary::cancelAddressCheck()
{
    m_checking.clear();
}

void FakeLibrary::answerCheck()
{
    if (m_checking.isEmpty()) {
        return;
    }
    AddressCheck check;
    check.address = m_checking;
    if (m_checking.contains(u"radiozindagi")) {
        check = AddressCheck{m_checking, true, u"MP3"_s, 128, 2, u"Radio Zindagi Lucknow"_s, u"Hindi pop"_s, FakeData::station(u"zind"_s)};
    } else if (m_checking.startsWith(u"https://stream.")) {
        // Any station of the mocks plays at its own address.
        const QString key = m_checking.section(u'.', 1, 1);
        const Station known = FakeData::station(key == u"jazzcellar" ? u"jazz"_s : key);
        if (known.isValid()) {
            check = AddressCheck{m_checking, true, known.codec, known.bitrate, 2, known.name, known.styles, known};
        }
    }
    m_checking.clear();
    Q_EMIT addressChecked(check);
}

Station FakeLibrary::addStation(const StationDetails& details)
{
    Station s = details.listedId.isEmpty() ? Station{} : FakeData::station(details.listedId);
    if (!s.isValid()) {
        s.id = u"own:"_s + QString::number(m_own.size() + 1);
        s.address = details.address;
        s.own = true;
    }
    s.name = details.name;
    s.styles = details.style;
    s.logoFile = details.picture;
    m_own.insert(s.id, s);
    m_favourites << s.id;
    if (!details.folderId.isEmpty()) {
        moveToFolder(s, details.folderId);
    }
    Q_EMIT favouritesChanged();
    Q_EMIT foldersChanged();
    return s;
}

void FakeLibrary::editStation(const Station& station, const StationDetails& details)
{
    Station s = station;
    s.name = details.name;
    s.styles = details.style;
    s.address = details.address;
    s.logoFile = details.picture;
    m_own.insert(s.id, s);
    moveToFolder(s, details.folderId);
}

void FakeLibrary::setLoudness(const Station& station, int percent)
{
    m_loudness.insert(station.id, percent);
    Q_EMIT favouritesChanged();
}

void FakeLibrary::removeStation(const Station& station)
{
    setFavourite(station, false);
    m_own.remove(station.id);
}

ImportRead FakeLibrary::readImport(const QString& path, const QString& app)
{
    ImportRead read;
    read.path = path;
    read.folderName = app.isEmpty() ? QFileInfo(path).completeBaseName() : app;
    read.stations = kImportedCount + kImportedAlready;
    read.alreadyThere = kImportedAlready;
    return read;
}

TransferResult FakeLibrary::importRead(const QString& folderId, const QString& newFolder, bool /*check*/)
{
    addImported();
    TransferResult result;
    result.count = kImportedCount;
    result.folderId = folderId.isEmpty() && !newFolder.isEmpty() ? m_folders.constLast().id : folderId;
    return result;
}

TransferResult FakeLibrary::exportFavourites(const QString& folderId, ExportFormat /*format*/, const QString& /*path*/)
{
    return TransferResult{{}, favouriteCount(folderId), folderId};
}

TransferResult FakeLibrary::backUp(const QString& /*path*/)
{
    return TransferResult{{}, favouriteCount({}), {}};
}

Stations FakeLibrary::recentlyPlayed(int count) const
{
    return stations(m_recent, count);
}

namespace {

struct Heard
{
    int day; ///< 0 today, 1 yesterday
    QTime at;
    QString title;
    QString artist;
    QString station;
};

/// The songs of the mocks, then more of the same stations' evenings.
const QList<Heard>& heard()
{
    static const QList<Heard> kHeard{
        {0, QTime(21, 42), u"Blue Hour in Lyon"_s, u"Camille Darcy Trio"_s, u"jazz"_s},
        {0, QTime(21, 37), u"Round the Corner"_s, u"Elias Brandt Quartet"_s, u"jazz"_s},
        {0, QTime(21, 31), u"Night Tram"_s, u"Ines Morel"_s, u"jazz"_s},
        {0, QTime(21, 12), u"Chaand Si Raat"_s, u"Meera Kapoor, Arjun Sethi"_s, u"gold"_s},
        {0, QTime(21, 8), u"Dil Ki Gali"_s, u"Rohan Bedi"_s, u"gold"_s},
        {0, QTime(20, 55), u"Paper Lanterns"_s, u"Kaito"_s, u"lofi"_s},
        {0, QTime(20, 51), u"Rain on Tin"_s, u"Mellow Sato"_s, u"lofi"_s},
        {0, QTime(20, 46), u"Harbour Lights"_s, u"Umi and the Gulls"_s, u"lofi"_s},
        // Jazz Cellar's songs of the night before: more than Now playing lists, for its Show all.
        {1, QTime(23, 26), u"Slow Boats"_s, u"Nadia Okafor"_s, u"jazz"_s},
        {1, QTime(23, 20), u"Rue des Martyrs"_s, u"Camille Darcy Trio"_s, u"jazz"_s},
        {1, QTime(23, 15), u"Low Light Waltz"_s, u"Theo Lindqvist"_s, u"jazz"_s},
        {1, QTime(22, 58), u"Blue Note Morning"_s, u"Sam Achebe Quintet"_s, u"jazz"_s},
        {1, QTime(22, 51), u"Copper Kettle"_s, u"The Hollis Five"_s, u"jazz"_s},
        {1, QTime(22, 20), u"Evening Bulletin"_s, u"Newsline 24"_s, u"news"_s},
        {1, QTime(21, 58), u"Low Tide"_s, u"Marea"_s, u"tide"_s},
        {1, QTime(21, 44), u"Salt Air"_s, u"Marea"_s, u"tide"_s},
        {1, QTime(19, 20), u"Gidha Night"_s, u"Jassi Brar"_s, u"punj"_s},
    };
    return kHeard;
}

/// What the mocks count, more than the rows the fake keeps.
constexpr int kSongsHeard = 214;
constexpr int kStationsPlayed = 36;

struct Played
{
    int day;
    QTime at;
    int minutes; ///< 0 while it still plays
    QString station;
};

const QList<Played>& played()
{
    static const QList<Played> kPlayed{
        {0, QTime(21, 15), 0, u"jazz"_s},  {0, QTime(21, 0), 15, u"gold"_s},  {0, QTime(20, 40), 20, u"lofi"_s},
        {1, QTime(22, 10), 15, u"news"_s}, {1, QTime(21, 30), 70, u"tide"_s}, {1, QTime(19, 2), 30, u"punj"_s},
        {1, QTime(18, 40), 5, u"rock"_s},
    };
    return kPlayed;
}

QDateTime dayAt(int daysAgo, QTime at)
{
    return QDateTime(QDate::currentDate().addDays(-daysAgo), at);
}

bool matches(const QString& search, const QStringList& texts)
{
    const QString all = texts.join(u' ');
    const QStringList words = search.split(u' ', Qt::SkipEmptyParts);
    return std::all_of(words.cbegin(), words.cend(),
                       [&all](const QString& w) { return all.contains(w, Qt::CaseInsensitive); });
}

} // namespace

QList<SongPlay> FakeLibrary::songHistory(const QString& search, const QString& stationId) const
{
    QList<SongPlay> out;
    if (m_songsCleared) {
        return out;
    }
    for (const Heard& h : heard()) {
        const Station st = FakeData::station(h.station);
        const Song song = hardRow(h.station) != nullptr ? songOf(h.station) : Song{h.artist, h.title, {}, {}};
        if (matches(search, {song.title, song.artist, st.name}) && (stationId.isEmpty() || st.id == stationId)) {
            out << SongPlay{song, st, dayAt(h.day, h.at)};
        }
    }
    return out;
}

quint64 FakeLibrary::requestHistoryDays(bool songs, const QString& search, const QString& stationId)
{
    const quint64 ticket = ++m_historyTicket;
    QList<HistoryDay> days;
    const auto count = [&days](const QDate& day) {
        if (days.isEmpty() || days.constLast().day != day) {
            days.append(HistoryDay{day, 0});
        }
        ++days.last().count;
    };
    if (songs) {
        for (const SongPlay& play : songHistory(search, stationId)) {
            count(play.playedAt.date());
        }
    } else {
        for (const StationPlay& play : stationHistory(search)) {
            count(play.startedAt.date());
        }
    }
    QMetaObject::invokeMethod(
        this, [this, ticket, days] { Q_EMIT historyDaysAnswered(ticket, days); }, Qt::QueuedConnection);
    return ticket;
}

quint64 FakeLibrary::requestHistoryPage(bool songs, const QString& search, int offset, int count,
                                        const QString& stationId)
{
    const quint64 ticket = ++m_historyTicket;
    const QList<SongPlay> songPage = songs ? songHistory(search, stationId).mid(offset, count) : QList<SongPlay>();
    const QList<StationPlay> stationPage = songs ? QList<StationPlay>() : stationHistory(search).mid(offset, count);
    QMetaObject::invokeMethod(
        this, [this, ticket, songPage, stationPage] { Q_EMIT historyPageAnswered(ticket, songPage, stationPage); },
        Qt::QueuedConnection);
    return ticket;
}

int FakeLibrary::songHistoryCount(const QString& search, const QString& stationId) const
{
    if (m_songsCleared) {
        return 0;
    }
    return search.trimmed().isEmpty() && stationId.isEmpty() ? kSongsHeard
                                                             : static_cast<int>(songHistory(search, stationId).size());
}

QList<StationPlay> FakeLibrary::stationHistory(const QString& search) const
{
    QList<StationPlay> out;
    if (m_stationsCleared) {
        return out;
    }
    for (const Played& p : played()) {
        const Station st = FakeData::station(p.station);
        if (matches(search, {st.name, st.country, st.styles})) {
            out << StationPlay{st, dayAt(p.day, p.at), p.minutes * 60};
        }
    }
    return out;
}

int FakeLibrary::stationHistoryCount() const
{
    return m_stationsCleared ? 0 : kStationsPlayed;
}

void FakeLibrary::clearSongHistory()
{
    m_songsCleared = true;
    Q_EMIT historyChanged();
}

void FakeLibrary::clearStationHistory()
{
    m_stationsCleared = true;
    m_recent.clear();
    Q_EMIT historyChanged();
}

TransferResult FakeLibrary::exportSongs(const QString& /*path*/, bool /*csv*/, const QString& search,
                                        const QString& stationId)
{
    return TransferResult{{}, static_cast<int>(songHistory(search, stationId).size()), {}};
}

// ---- Recordings ----

namespace {

constexpr qint64 kKilo = 1000;
constexpr qint64 kMega = kKilo * kKilo;
/// The whole recordings that make up the mocks' "18 files · 96 MB" with the five songs.
constexpr int kWholeRecordings = 13;
constexpr qint64 kWholeBytes = (96 * kMega) - (24 * kMega);

Recording songFile(const QString& file, const QString& station, int seconds, qint64 bytes, int daysAgo, QTime at)
{
    return Recording{u"/home/asha/Music/Radiobox/"_s + file, FakeData::station(station), seconds, bytes,
                     dayAt(daysAgo, at), false};
}

} // namespace

FakeRecordings::FakeRecordings(QObject* parent)
    : Recordings(parent)
{
    m_list = {
        songFile(u"Elias Brandt Quartet - Round the Corner.m4a"_s, u"jazz"_s, (5 * 60) + 8, 7400 * kKilo, 0,
                 QTime(21, 37)),
        songFile(u"Ines Morel - Night Tram.m4a"_s, u"jazz"_s, (4 * 60) + 41, 6800 * kKilo, 0, QTime(21, 31)),
        songFile(u"Meera Kapoor, Arjun Sethi - Chaand Si Raat.m4a"_s, u"gold"_s, (4 * 60) + 2, 3900 * kKilo, 0,
                 QTime(21, 12)),
        songFile(u"Kaito - Paper Lanterns.mp3"_s, u"lofi"_s, (2 * 60) + 58, 2800 * kKilo, 1, QTime(23, 4)),
        songFile(u"Mellow Sato - Rain on Tin.mp3"_s, u"lofi"_s, (3 * 60) + 15, 3100 * kKilo, 1, QTime(23, 1)),
    };
    for (int i = 0; i < kWholeRecordings; ++i) {
        Recording whole = songFile(u"Newsline 24 %1.mp3"_s.arg(i + 1), u"news"_s, 15 * 60,
                                   kWholeBytes / kWholeRecordings, 2 + i, QTime(22, 10));
        whole.whole = true;
        m_list << whole;
    }
}

FakeRecordings::~FakeRecordings() = default;

qint64 FakeRecordings::totalBytes() const
{
    qint64 total = 0;
    for (const Recording& r : m_list) {
        total += r.bytes;
    }
    return total;
}

QString FakeRecordings::folder() const
{
    return u"/home/asha/Music/Radiobox"_s;
}

bool FakeRecordings::remove(const QString& path)
{
    for (int i = 0; i < m_list.size(); ++i) {
        if (m_list.at(i).path == path) {
            m_removed.append({i, m_list.takeAt(i)});
            Q_EMIT changed();
            return true;
        }
    }
    return false;
}

bool FakeRecordings::undoRemove()
{
    if (m_removed.isEmpty()) {
        return false;
    }
    const auto [at, recording] = m_removed.takeLast();
    m_list.insert(std::min(at, static_cast<int>(m_list.size())), recording);
    Q_EMIT changed();
    return true;
}

void FakeRecordings::clear()
{
    m_list.clear();
    Q_EMIT changed();
}

void FakeLibrary::clear()
{
    m_favourites.clear();
    m_recent.clear();
    for (FakeFolder& f : m_folders) {
        f.keys.clear();
    }
    Q_EMIT favouritesChanged();
    Q_EMIT foldersChanged();
    Q_EMIT historyChanged();
}

void FakeLibrary::addImported()
{
    QString id;
    for (const FakeFolder& f : m_folders) {
        if (f.name == u"my-stations") {
            id = f.id;
        }
    }
    if (id.isEmpty()) {
        id = addFolder(u"my-stations"_s);
    }
    for (FakeFolder& f : m_folders) {
        if (f.id == id) {
            f.keys = kImported;
        }
    }
    m_imported = true;
    Q_EMIT favouritesChanged();
    Q_EMIT foldersChanged();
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
    const qsizetype at = favouriteStep(favourites, m_state.station.id, by);
    if (at >= 0) {
        play(favourites.at(at));
    }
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
    if (!recording) {
        // As the real one says once the files are written.
        Q_EMIT recordingSaved(m_state.station.name, 3, 0);
    }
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
            const HardRow* hard = hardRow(key);
            s.name = QString::fromUtf16(hard != nullptr ? hard->name : row.name);
            s.country = QString::fromUtf16(hard != nullptr ? hard->country : row.country);
            s.styles = QString::fromUtf16(row.styles);
            s.codec = QString::fromUtf16(row.codec);
            s.bitrate = row.bitrate;
            s.hue = row.hue;
            s.answering = !kNotAnswering.contains(key);
            s.address = key == u"jazz" ? u"https://stream.jazzcellar.example/live.aac"_s
                                       : u"https://stream."_s + key + u".example/live"_s;
            s.homepage = u"https://"_s + key + u".example"_s;
            s.logoFile = demoLogo(key);
            return s;
        }
    }
    return {};
}

QStringList FakeData::barStates()
{
    return {u"nothing"_s, u"stopped"_s,   u"connecting"_s, u"playing"_s,   u"nosong"_s, u"reconnecting"_s,
            u"error"_s,   u"recording"_s, u"sleep"_s,      u"equalizer"_s, u"rec-wait"_s, u"saving"_s, u"muted"_s};
}

bool FakeData::apply(const QString& name)
{
    if (name == u"home:first-start") {
        m_library.clear();
        m_catalogue.setFirstStart(true);
        m_player.setState(PlayingState{});
        return true;
    }
    if (name == u"fav:empty") {
        m_library.clear();
        PlayingState s = playing(u"news"_s, false);
        s.phase = PlayingState::Phase::Stopped;
        m_player.setState(s);
        return true;
    }
    if (name == u"hist:empty") {
        m_library.clearSongHistory();
        PlayingState s = playing(u"news"_s, false);
        s.phase = PlayingState::Phase::Stopped;
        m_player.setState(s);
        return true;
    }
    if (name == u"setup" || name == u"setup:done") {
        // The first start's two seconds while the list that comes with the app is put in.
        m_catalogue.setSettingUp(name == u"setup");
        return true;
    }
    if (name == u"rec:empty") {
        m_recordings.clear();
        return true;
    }
    if (name == u"fav:imported") {
        m_library.addImported();
        return true;
    }
    if (name.startsWith(u"online:")) {
        const QString how = name.mid(7);
        if (how != u"checking" && how != u"found" && how != u"offline") {
            return false;
        }
        m_catalogue.answerOnline(how);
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
    } else if (bar == u"rec-wait") {
        s.recording = true;
        s.recordingWaits = true;
        s.recordedSeconds = 3;
    } else if (bar == u"saving") {
        // Another station chosen: it connects while the recording of the one before is saved.
        const Song saving = s.song;
        s = playing(u"gold"_s, false);
        s.phase = PlayingState::Phase::Connecting;
        s.savingRecording = station(u"jazz"_s).name;
        s.savingSong = saving;
    } else if (bar == u"muted") {
        s.muted = true;
    } else if (bar != u"playing") {
        return false;
    }
    m_player.setState(s);
    return true;
}

} // namespace radiobox::ui::model
