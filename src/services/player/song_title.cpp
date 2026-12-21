#include "services/player/song_title.h"

#include <QDateTime>
#include <QRegularExpression>
#include <QStringDecoder>

#include <array>

using namespace Qt::StringLiterals;

namespace radiobox::services {

namespace {

/// Windows-1252 at 0x80 to 0x9F, where it differs from Latin-1. Zero marks the five unused
/// bytes, which are dropped.
constexpr std::array<char16_t, 32> kCp1252High{
    0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0,      0x017D, 0,      0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178,
};

QString fromCp1252(const QByteArray& bytes)
{
    QString out;
    out.reserve(bytes.size());
    for (const char c : bytes) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte >= 0x80 && byte <= 0x9F) {
            const char16_t mapped = kCp1252High.at(byte - 0x80U);
            if (mapped != 0) {
                out.append(QChar(mapped));
            }
        } else {
            out.append(QChar(static_cast<char16_t>(byte)));
        }
    }
    return out;
}

/// The bytes this text came from had it been decoded as Windows-1252; false when a character
/// has no byte there.
bool toCp1252(const QString& text, QByteArray& out)
{
    out.clear();
    out.reserve(text.size());
    for (const QChar ch : text) {
        const char16_t code = ch.unicode();
        if (code < 0x80 || (code >= 0xA0 && code <= 0xFF)) {
            out.append(static_cast<char>(code));
            continue;
        }
        // An iterator: a plain pointer only in libstdc++, not with MSVC.
        const auto it = std::ranges::find(kCp1252High, code); // NOLINT(readability-qualified-auto)
        if (code == 0 || it == kCp1252High.end()) {
            return false;
        }
        out.append(static_cast<char>(0x80 + (it - kCp1252High.begin())));
    }
    return true;
}

/// Russian, Ukrainian, Bulgarian and Serbian stations often send Windows-1251: words made of
/// bytes 0xC0 to 0xFF (and 0xA8, 0xB8, Yo) with no ASCII letter in them, where a Latin text
/// has an accented letter now and then among plain ones. Returns the text, or nothing.
QString fromCp1251(const QByteArray& bytes)
{
    const auto cyrillic = [](unsigned char byte) { return byte >= 0xC0 || byte == 0xA8 || byte == 0xB8; };
    int cyrillicWords = 0;
    int otherWords = 0;
    int inWord = 0;
    bool plain = false;
    const auto endWord = [&] {
        if (inWord >= 2 && !plain) {
            ++cyrillicWords;
        } else if (inWord > 0) {
            ++otherWords;
        }
        inWord = 0;
        plain = false;
    };
    for (const char c : bytes) {
        const auto byte = static_cast<unsigned char>(c);
        if (cyrillic(byte)) {
            ++inWord;
        } else if (byte < 0x80 && QChar::isLetter(byte)) {
            plain = true;
        } else {
            endWord();
        }
    }
    endWord();
    if (cyrillicWords == 0 || otherWords > cyrillicWords) {
        return {};
    }
    QString out;
    out.reserve(bytes.size());
    for (const char c : bytes) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte >= 0xC0) {
            out.append(QChar(static_cast<char16_t>(0x0410 + (byte - 0xC0))));
        } else if (byte == 0xA8) {
            out.append(QChar(0x0401));
        } else if (byte == 0xB8) {
            out.append(QChar(0x0451));
        } else if (byte >= 0x80) {
            out.append(fromCp1252(QByteArray(1, c)));
        } else {
            out.append(QChar(static_cast<char16_t>(byte)));
        }
    }
    return out;
}

/// Japanese stations may send Shift-JIS. Taken as it only when it reads without a fault and
/// every character it gives beyond ASCII is Japanese; and only where Qt can read Shift-JIS.
QString fromShiftJis(const QByteArray& bytes)
{
    QStringDecoder decoder("Shift_JIS", QStringDecoder::Flag::Stateless);
    if (!decoder.isValid()) {
        return {};
    }
    const QString text = decoder.decode(bytes);
    if (decoder.hasError()) {
        return {};
    }
    int japanese = 0;
    for (const QChar ch : text) {
        const char16_t code = ch.unicode();
        if (code < 0x80) {
            continue;
        }
        const bool kana = code >= 0x3000 && code <= 0x30FF;
        const bool kanji = code >= 0x4E00 && code <= 0x9FFF;
        const bool wide = code >= 0xFF01 && code <= 0xFF9F;
        if (!kana && !kanji && !wide) {
            return {};
        }
        ++japanese;
    }
    return japanese >= 2 ? text : QString();
}

bool decodeUtf8(const QByteArray& bytes, QString& out)
{
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    out = decoder.decode(bytes);
    return !decoder.hasError();
}

/// Letters and digits only, lower case: "Jazz Cellar FM!" -> "jazzcellarfm".
QString letters(const QString& text)
{
    QString out;
    for (const QChar ch : text.toCaseFolded()) {
        if (ch.isLetterOrNumber()) {
            out.append(ch);
        }
    }
    return out;
}

QString tidy(QString text)
{
    for (QChar& ch : text) {
        if (ch.category() == QChar::Other_Control || ch == QChar::Nbsp) {
            ch = u' ';
        }
    }
    text = text.simplified();
    // A title sent as a web form sends it, plus signs for spaces: "Elton+John+-+Rocket+Man".
    if (!text.contains(u' ') && text.count(u'+') >= 2) {
        text.replace(u'+', u' ');
    }
    // Quotes round the whole text, and a stray "StreamTitle=" a few servers leave in.
    static const QRegularExpression kWrapper(u"^(?:StreamTitle=)?(['\"])(.*)\\1;?$"_s);
    const QRegularExpressionMatch wrapped = kWrapper.match(text);
    if (wrapped.hasMatch()) {
        text = wrapped.captured(2).trimmed();
    }
    return text;
}

bool isFillerWords(const QString& text)
{
    static const QRegularExpression kFiller(
        u"^(?:"
        "advert(?:isement|ising)?s?|commercials?(?: break)?|ad ?breaks?|ads?|spots?|jingles?|"
        "station ?id|sweepers?|promos?|sponsor(?:ed)?|pre-?roll|interstitial|break|"
        "unknown(?: artist| title| track)?|untitled|no title|not available|n/?a|none|null|undefined|"
        "track|stream(?:ing)?|live(?: stream)?|on ?air|now playing|nothing playing|please wait|"
        "loading|auto ?dj|offline|radio|music|title|artist(?: - title)?|-+|\\.+|\\d+"
        ")$"_s,
        QRegularExpression::CaseInsensitiveOption);
    return kFiller.match(text).hasMatch();
}

bool isAddress(const QString& text)
{
    static const QRegularExpression kAddress(
        u"(?:https?://|www\\.|^[\\w.-]+\\.(?:com|net|org|fm|de|uk|in|io|ru|it|fr|nl|pl|es|br|au|ca|info|radio|"
        "online|live|music)(?:/\\S*)?$)"_s,
        QRegularExpression::CaseInsensitiveOption);
    return kAddress.match(text).hasMatch();
}

/// The station's name, alone or dressed up ("JAZZ CELLAR FM", "Jazz Cellar Radio").
bool isStationName(const QString& text, const QString& stationName)
{
    const QString name = letters(stationName);
    const QString said = letters(text);
    if (name.isEmpty() || said.isEmpty()) {
        return false;
    }
    if (said == name) {
        return true;
    }
    // A few letters round the name, as "FM", "Radio" or "Live".
    return said.contains(name) && said.size() <= name.size() + 6;
}

/// iHeart-style titles: Artist - text="Title" song_spot="M" MediaBaseId="..." ...
bool parseTagged(const QString& text, SongInfo& song)
{
    static const QRegularExpression kTagged(u"^(.*?)\\s*-?\\s*text=\"([^\"]*)\"(.*)$"_s);
    const QRegularExpressionMatch match = kTagged.match(text);
    if (!match.hasMatch()) {
        return false;
    }
    song.artist = match.captured(1).trimmed();
    song.title = match.captured(2).trimmed();
    static const QRegularExpression kSpot(u"song_spot=\"([A-Za-z])\""_s);
    const QRegularExpressionMatch spot = kSpot.match(match.captured(3));
    // M is music; T (talk) and F (feature, adverts) are not songs.
    if (spot.hasMatch() && spot.captured(1).compare(u"M"_s, Qt::CaseInsensitive) != 0) {
        song.artist.clear();
        song.title.clear();
    }
    return true;
}

/// A station's slogan sent as its title ("Listener-supported / Commercial-free"): words a
/// station says about itself, never a song's name.
bool isSlogan(const QString& text)
{
    static const QRegularExpression kSlogan(
        u"\\b(?:(?:listener|member|viewer)s?[- ]supported|commercial[- ]free|ad[- ]free|non[- ]?commercial|"
        "no (?:ads|adverts|commercials)|non[- ]?profit|24/7)\\b"_s,
        QRegularExpression::CaseInsensitiveOption);
    return kSlogan.match(text).hasMatch();
}

/// Slogans on both sides of the dash ("Commercial-free - Listener-supported", which Radio
/// Paradise sends between songs): no artist and no title, however it is split.
bool isSloganPair(const QString& artist, const QString& title)
{
    return isSlogan(artist) && isSlogan(title);
}

/// Played from a file, as some stations send it: "34 Song Name -INH109335700.mp3".
bool stripFileName(QString& text)
{
    static const QRegularExpression kExtension(u"\\.(?:mp3|m4a|aac|flac|ogg|opus|wav|wma)$"_s,
                                               QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = kExtension.match(text);
    if (!match.hasMatch()) {
        return false;
    }
    text = text.left(match.capturedStart()).trimmed();
    return true;
}

/// A song's part without what a station's playlist adds round it: an ISRC code at the end
/// ("-INH109335700"), a track number in front ("003 ", "01. "; any number when the title is a
/// file's name, but not "99 Luftballons" otherwise).
QString stripNumbers(QString part, bool fromFile)
{
    static const QRegularExpression kIsrc(u"\\s*[-_]?\\s*[A-Z]{2}[A-Z0-9]{3}\\d{7}$"_s);
    part.remove(kIsrc);
    static const QRegularExpression kPadded(u"^0\\d{0,2}(?:[.)]\\s*|\\s*[-_]\\s*|\\s+)(?=\\S)"_s);
    static const QRegularExpression kAny(u"^\\d{1,3}(?:[.)]\\s*|\\s*[-_]\\s*|\\s+)(?=\\D)"_s);
    const QRegularExpressionMatch number = (fromFile ? kAny : kPadded).match(part);
    if (number.hasMatch() && part.size() > number.capturedLength()) {
        part = part.mid(number.capturedLength());
    }
    return part.trimmed();
}

/// A programme's id, a file's name or a date sent as the title ("2026-12-18-2200-hi-v2",
/// "news_0612_final"): one word of letters, digits, dashes and underscores with a date in it, or
/// with more digits than letters split by dashes or underscores; or a date and time alone.
/// "1999" and "Jay-Z" stay songs and artists.
bool isIdentifier(const QString& text)
{
    static const QRegularExpression kDate(u"(?:19|20)\\d{2}[-_./]?[01]\\d[-_./]?[0-3]\\d"_s);
    static const QRegularExpression kWord(u"^[\\w.-]+$"_s);
    static const QRegularExpression kDateTime(u"^[\\d\\s:./_-]+$"_s);
    if (kDateTime.match(text).hasMatch()) {
        return kDate.match(text).hasMatch();
    }
    if (!kWord.match(text).hasMatch()) {
        return false;
    }
    if (kDate.match(text).hasMatch()) {
        return true;
    }
    int digits = 0;
    int letters = 0;
    for (const QChar ch : text) {
        digits += ch.isDigit() ? 1 : 0;
        letters += ch.isLetter() ? 1 : 0;
    }
    const bool split = text.contains(u'-') || text.contains(u'_');
    return split && digits >= 4 && digits >= letters;
}

/// A name written as a file's name, "Mix_Los_Mejores_Exitos", read with spaces; one underscore
/// may be part of a name ("SALEM_x") and stays.
QString spacedName(QString part)
{
    if (part.count(u'_') >= 2 && part.count(u'_') >= part.count(u' ')) {
        part.replace(u'_', u' ');
        part = part.simplified();
    }
    return part;
}

/// "Title song" or "Theme song" names no song by itself: the film's name beside it is the title.
bool isTitleSong(const QString& part)
{
    static const QRegularExpression kTitleSong(u"^(?:title|theme) (?:song|track)$"_s,
                                               QRegularExpression::CaseInsensitiveOption);
    return kTitleSong.match(part).hasMatch();
}

} // namespace

QString songtitle::decode(const QByteArray& bytes)
{
    QString text;
    if (!decodeUtf8(bytes, text)) {
        if (QString japanese = fromShiftJis(bytes); !japanese.isEmpty()) {
            return japanese;
        }
        if (QString russian = fromCp1251(bytes); !russian.isEmpty()) {
            return russian;
        }
        return fromCp1252(bytes);
    }
    // Valid UTF-8 whose characters, taken back to single bytes, are UTF-8 again with more than
    // plain ASCII in it: it was encoded twice.
    QByteArray once;
    QString repaired;
    if (toCp1252(text, once) && once != bytes && decodeUtf8(once, repaired) && repaired != text) {
        return repaired;
    }
    return text;
}

bool songtitle::isFiller(const QString& text, const QString& stationName)
{
    const QString clean = tidy(text);
    return clean.isEmpty() || clean.startsWith(u"***"_s) || isFillerWords(clean) || isAddress(clean) ||
           isStationName(clean, stationName) ||
           isIdentifier(clean) || (isSlogan(clean) && !clean.contains(u" - "_s)) ||
           isSloganPair(clean.section(u" - "_s, 0, 0), clean.section(u" - "_s, 1));
}

SongInfo songtitle::parse(const QString& text, const QString& stationName)
{
    SongInfo song;
    song.raw = tidy(text);
    if (song.raw.isEmpty()) {
        return song;
    }

    if (!parseTagged(song.raw, song)) {
        static const QRegularExpression kSeparator(u"\\s+[-\u2013\u2014~]\\s+"_s);
        QString said = song.raw;
        const bool fromFile = stripFileName(said);
        const QRegularExpressionMatch split = kSeparator.match(said);
        if (split.hasMatch()) {
            song.artist = stripNumbers(said.left(split.capturedStart()), false);
            song.title = stripNumbers(said.mid(split.capturedEnd()), fromFile);
            if (isSloganPair(song.artist, song.title)) {
                song.artist.clear();
                song.title.clear();
            }
            // "Artist - Title - Station": the station's name at the end goes.
            const QRegularExpressionMatch again = kSeparator.match(song.title);
            if (again.hasMatch() && isStationName(song.title.mid(again.capturedEnd()), stationName)) {
                song.title = song.title.left(again.capturedStart()).trimmed();
            }
            // "... - Single", "... - EP": the kind of release at the end names no part of the song.
            static const QRegularExpression kRelease(
                u"\\s+[-\u2013\u2014~]\\s+(?:single|ep|lp|album|maxi[- ]single)$"_s,
                QRegularExpression::CaseInsensitiveOption);
            if (const QRegularExpressionMatch release = kRelease.match(song.title);
                release.hasMatch() && release.capturedStart() > 0) {
                song.title = song.title.left(release.capturedStart()).trimmed();
            }
            // "Title song - Film" and "Film - Title song": the film's name is the song's.
            if (isTitleSong(song.artist)) {
                song.artist.clear();
            } else if (isTitleSong(song.title)) {
                song.title = song.artist;
                song.artist.clear();
            }
        } else if (isSlogan(said)) {
            song.title.clear();
        } else {
            song.title = stripNumbers(said, fromFile);
        }
    }

    if (song.title.isEmpty() && !song.artist.isEmpty()) {
        std::swap(song.title, song.artist);
    }
    // "Station - Artist - Title": the station's name in front goes.
    if (isStationName(song.artist, stationName) && song.title.contains(u" - "_s)) {
        SongInfo inner = parse(song.title, stationName);
        inner.raw = song.raw;
        return inner;
    }
    const bool artistFiller = !song.artist.isEmpty() && (isFillerWords(song.artist) || isAddress(song.artist) ||
                                                         isStationName(song.artist, stationName));
    const bool titleNoSong = song.title.isEmpty() || isAddress(song.title) ||
                             isStationName(song.title, stationName) || isIdentifier(song.title);
    // A filler word as the title counts only without a real artist: "Prince - 1999" is a song.
    const bool titleFiller = isFillerWords(song.title) && (song.artist.isEmpty() || artistFiller);
    // "*** Werbung", "*** Nachrichten": a station's own marks for what is between songs.
    const bool marked = song.raw.startsWith(u"***"_s);
    if (isFillerWords(song.raw) || marked || titleNoSong || titleFiller) {
        song.artist.clear();
        song.title.clear();
    } else if (artistFiller) {
        // "Station - Slogan" sent as a title is the station talking, not a song.
        if (isStationName(song.artist, stationName)) {
            song.title.clear();
        }
        song.artist.clear();
    }
    song.artist = spacedName(song.artist);
    song.title = spacedName(song.title);
    return song;
}

SongInfo songtitle::fromMetadata(const QVariantMap& metadata, const QString& stationName)
{
    QByteArray artist;
    QByteArray title;
    QByteArray icy;
    for (auto it = metadata.cbegin(); it != metadata.cend(); ++it) {
        const QString key = it.key().toLower();
        if (key == u"artist") {
            artist = it.value().toByteArray();
        } else if (key == u"title") {
            title = it.value().toByteArray();
        } else if (key == u"icy-title") {
            icy = it.value().toByteArray();
        }
    }
    if (!title.isEmpty()) {
        const QString artistText = tidy(decode(artist));
        const QString titleText = tidy(decode(title));
        SongInfo song = artistText.isEmpty() ? parse(titleText, stationName)
                                             : parse(artistText + u" - "_s + titleText, stationName);
        return song;
    }
    return parse(decode(icy), stationName);
}

SongInfo songtitle::titleFirst(const SongInfo& song)
{
    if (song.artist.isEmpty() || song.title.isEmpty()) {
        return song;
    }
    SongInfo turned = song;
    static const QRegularExpression kSeparator(u"\\s+[-\u2013\u2014~]\\s+"_s);
    const QRegularExpressionMatch rest = kSeparator.match(song.title);
    turned.artist = rest.hasMatch() ? song.title.left(rest.capturedStart()).trimmed() : song.title;
    turned.title = song.artist;
    return turned;
}

void TitleOrder::heard(Match match)
{
    switch (match) {
    case Match::AsSent:
        m_asSent += 1;
        break;
    case Match::TitleFirst:
        m_titleFirst += 1;
        break;
    case Match::None:
        break;
    }
}

bool TitleOrder::isTitleFirst() const
{
    return m_titleFirst >= kSongs && m_titleFirst > m_asSent * 2;
}

void TitleOrder::reset()
{
    m_asSent = 0;
    m_titleFirst = 0;
}

RepeatedTitleFilter::RepeatedTitleFilter(Clock clock)
    : m_clock(clock ? std::move(clock) : Clock([] { return QDateTime::currentMSecsSinceEpoch(); }))
{}

bool RepeatedTitleFilter::isFiller(const QString& text)
{
    constexpr qint64 kShortMs = 60 * 1000;
    constexpr qint64 kWindowMs = 60 * 60 * 1000;
    constexpr int kTimes = 2;

    const qint64 now = m_clock();
    if (!m_current.isEmpty() && text != m_current) {
        const qint64 lasted = now - m_currentSince;
        if (lasted < kShortMs) {
            m_short[m_current].append(Airing{.at = m_currentSince, .lasted = lasted});
        }
    }
    if (text != m_current) {
        m_current = text;
        m_currentSince = now;
    }
    QList<Airing>& seen = m_short[text];
    seen.removeIf([now](const Airing& airing) { return now - airing.at > kWindowMs; });
    return seen.size() >= kTimes;
}

void RepeatedTitleFilter::reset()
{
    m_current.clear();
    m_currentSince = 0;
    m_short.clear();
}

QString songtitle::withoutVersion(const QString& title)
{
    // Words that say which version: whole words, any case.
    static const QString kVersion =
        u"(?:re-?mix(?:es|ed)?|rmx|mix|edit|re-?edit|version|remaster(?:ed)?|live|extended|club|dub|vip|"
        "bootleg|mash-?up|instrumental|acoustic|rework|reprise|demo|unplugged|mono|stereo)"_s;
    static const QRegularExpression bracketed(u"\\s*[\\(\\[][^\\)\\]]*\\b"_s + kVersion + u"\\b[^\\)\\]]*[\\)\\]]"_s,
                                              QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression dashed(u"\\s+[-\u2013\u2014]\\s+[^-\u2013\u2014]*\\b"_s + kVersion + u"\\b[^-\u2013\u2014]*$"_s,
                                           QRegularExpression::CaseInsensitiveOption);
    QString plain = title;
    plain.remove(bracketed);
    plain.remove(dashed);
    plain = plain.simplified();
    return plain.isEmpty() ? title : plain;
}

} // namespace radiobox::services
