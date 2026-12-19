#include "services/player/song_title.h"

#include <QStringDecoder>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace radiobox::services;

/// Song titles from stream metadata: decoding, splitting and what is no song at all.
class TestPlayerMetadata : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void decode_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QString>("text");
        QTest::newRow("ascii") << QByteArray("Daft Punk - One More Time") << u"Daft Punk - One More Time"_s;
        QTest::newRow("utf8") << QByteArray("Beyonc\xC3\xA9 - D\xC3\xA9j\xC3\xA0 Vu") << u"Beyonc\u00E9 - D\u00E9j\u00E0 Vu"_s;
        QTest::newRow("utf8 cyrillic") << QByteArray("\xD0\x9A\xD0\xB8\xD0\xBD\xD0\xBE - \xD0\x93\xD1\x80\xD1\x83\xD0\xBF\xD0\xBF\xD0\xB0")
                                       << u"\u041A\u0438\u043D\u043E - \u0413\u0440\u0443\u043F\u043F\u0430"_s;
        QTest::newRow("utf8 hindi") << QByteArray("\xE0\xA4\xB8\xE0\xA4\xBE\xE0\xA4\xB5\xE0\xA4\xA8")
                                    << u"\u0938\u093E\u0935\u0928"_s;
        QTest::newRow("latin1") << QByteArray("Beyonc\xE9 - D\xE9j\xE0 Vu") << u"Beyonc\u00E9 - D\u00E9j\u00E0 Vu"_s;
        QTest::newRow("latin1 german") << QByteArray("Die \xC4rzte - Sch\xF6\xDF") << u"Die \u00C4rzte - Sch\u00F6\u00DF"_s;
        QTest::newRow("latin1 all accents") << QByteArray("\xC9t\xE9 \xE0 Qu\xE9" "bec") << u"\u00C9t\u00E9 \u00E0 Qu\u00E9bec"_s;
        QTest::newRow("cp1251") << QByteArray("\xCA\xE8\xED\xEE - \xC3\xF0\xF3\xEF\xEF\xE0 \xEA\xF0\xEE\xE2\xE8")
                                << u"\u041A\u0438\u043D\u043E - \u0413\u0440\u0443\u043F\u043F\u0430 \u043A\u0440\u043E\u0432\u0438"_s;
        QTest::newRow("cp1251 with yo") << QByteArray("\xC0\xEB\xB8\xED\xE0 - Hit") << u"\u0410\u043B\u0451\u043D\u0430 - Hit"_s;
        QTest::newRow("cp1252 quotes") << QByteArray("Don\x92t Stop \x96 Live") << u"Don\u2019t Stop \u2013 Live"_s;
        QTest::newRow("double utf8") << QByteArray("Beyonc\xC3\x83\xC2\xA9") << u"Beyonc\u00E9"_s;
        QTest::newRow("double utf8 via cp1252") << QByteArray("Don\xC3\xA2\xE2\x82\xAC\xE2\x84\xA2t")
                                                << u"Don\u2019t"_s;
        QTest::newRow("empty") << QByteArray() << QString();
    }

    void decode()
    {
        QFETCH(QByteArray, bytes);
        QFETCH(QString, text);
        QCOMPARE(songtitle::decode(bytes), text);
    }

    void decodesShiftJis()
    {
        if (!QStringDecoder("Shift_JIS").isValid()) {
            QSKIP("this Qt reads no Shift-JIS");
        }
        // "Utada Hikaru" in kanji, a dash, "First Love" in katakana.
        const QByteArray bytes("\x89\x46\x91\xBD\x93\x63\x83\x71\x83\x4A\x83\x8B - \x83\x74\x83\x40\x81\x5B\x83\x58\x83\x67"
                               "\x83\x89\x83\x75");
        QCOMPARE(songtitle::decode(bytes),
                 u"\u5B87\u591A\u7530\u30D2\u30AB\u30EB - \u30D5\u30A1\u30FC\u30B9\u30C8\u30E9\u30D6"_s);
    }

    void parse_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("station");
        QTest::addColumn<QString>("artist");
        QTest::addColumn<QString>("title");

        QTest::newRow("artist title") << u"Daft Punk - One More Time"_s << u"Nordlys FM"_s << u"Daft Punk"_s
                                      << u"One More Time"_s;
        QTest::newRow("dash in artist name") << u"Jay-Z - 99 Problems"_s << QString() << u"Jay-Z"_s
                                             << u"99 Problems"_s;
        QTest::newRow("dash in title") << u"Blur - Song 2 - Live at Wembley"_s << QString() << u"Blur"_s
                                       << u"Song 2 - Live at Wembley"_s;
        QTest::newRow("en dash") << u"Ines Morel \u2013 Night Tram"_s << QString() << u"Ines Morel"_s
                                 << u"Night Tram"_s;
        QTest::newRow("tilde") << u"Kaito ~ Paper Lanterns"_s << QString() << u"Kaito"_s << u"Paper Lanterns"_s;
        // Names written as a file's name, as real stations send them: read with spaces.
        QTest::newRow("underscores") << u"FA-12-17_FULL_HOUR_TWO_broadcast - Folk Alley"_s << QString()
                                     << u"FA-12-17 FULL HOUR TWO broadcast"_s << u"Folk Alley"_s;
        QTest::newRow("underscores alone") << u"Mix_Ronisch_2024_Los_Mejores_Exitos"_s << QString() << QString()
                                           << u"Mix Ronisch 2024 Los Mejores Exitos"_s;
        QTest::newRow("one underscore stays") << u"SALEM_x - Night"_s << QString() << u"SALEM_x"_s << u"Night"_s;
        // Film or album - song, as Indian stations send it: the playlist's numbers and codes go.
        QTest::newRow("track number before a film") << u"003 SANAM TERI KASAM - SHEESHE KE GHARON MEIN"_s
                                                    << QString() << u"SANAM TERI KASAM"_s
                                                    << u"SHEESHE KE GHARON MEIN"_s;
        QTest::newRow("title song first") << u"TITLE SONG - AGAR TUM NA HOTE"_s << QString() << QString()
                                          << u"AGAR TUM NA HOTE"_s;
        QTest::newRow("title song last") << u"AGAR TUM NA HOTE - Title Song"_s << QString() << QString()
                                         << u"AGAR TUM NA HOTE"_s;
        QTest::newRow("file name with ISRC") << u"ASHA BOHSLE - 34 MAIN ALBELI PYAR JATA KAR -INH109335700.mp3"_s
                                             << QString() << u"ASHA BOHSLE"_s << u"MAIN ALBELI PYAR JATA KAR"_s;
        QTest::newRow("a number that is the title") << u"Nena - 99 Luftballons"_s << QString() << u"Nena"_s
                                                    << u"99 Luftballons"_s;
        QTest::newRow("a number in the artist") << u"50 Cent - In Da Club"_s << QString() << u"50 Cent"_s
                                                << u"In Da Club"_s;
        QTest::newRow("programme id") << u"News Radio - 2026-12-18-2200-hi-v2"_s << u"News Radio Hindi"_s << QString()
                                      << QString();
        QTest::newRow("file id alone") << u"news_0612_2200"_s << QString() << QString() << QString();
        QTest::newRow("date and time") << u"2026-12-18 22:00"_s << QString() << QString() << QString();
        QTest::newRow("a year is a title") << u"Prince - 1999"_s << QString() << u"Prince"_s << u"1999"_s;
        QTest::newRow("a dash in a word") << u"Jay-Z - Run-DMC"_s << QString() << u"Jay-Z"_s << u"Run-DMC"_s;
        QTest::newRow("slogan") << u"Listener-supported / Commercial-free"_s << QString() << QString()
                                << QString();
        // Radio Paradise between songs: the station's slogans, repeated, are not a song.
        QTest::newRow("slogans around a dash") << u"Commercial-free - Listener-supported"_s << u"Radio Paradise"_s
                                               << QString() << QString();
        QTest::newRow("title only") << u"Paper Lanterns"_s << u"Lofi Harbour"_s << QString() << u"Paper Lanterns"_s;
        QTest::newRow("spaces and quotes") << u"  'Kaito  -   Rain'  "_s << QString() << u"Kaito"_s << u"Rain"_s;
        QTest::newRow("stray StreamTitle") << u"StreamTitle='Kaito - Rain';"_s << QString() << u"Kaito"_s
                                           << u"Rain"_s;
        QTest::newRow("numeric title keeps its artist") << u"Prince - 1999"_s << QString() << u"Prince"_s
                                                        << u"1999"_s;
        QTest::newRow("station name suffix") << u"Kaito - Rain - Lofi Harbour"_s << u"Lofi Harbour"_s
                                             << u"Kaito"_s << u"Rain"_s;
        QTest::newRow("station name prefix") << u"Lofi Harbour - Kaito - Rain"_s << u"Lofi Harbour"_s
                                             << u"Kaito"_s << u"Rain"_s;
        QTest::newRow("unknown artist") << u"Unknown - Night Tram"_s << QString() << QString() << u"Night Tram"_s;
        QTest::newRow("iheart") << u"Shreya Nair - text=\"Saawan Aaya\" song_spot=\"M\" MediaBaseId=\"1\""_s
                                << QString() << u"Shreya Nair"_s << u"Saawan Aaya"_s;

        // Not songs.
        QTest::newRow("empty") << QString() << u"Jazz Cellar"_s << QString() << QString();
        QTest::newRow("station name") << u"Jazz Cellar"_s << u"Jazz Cellar"_s << QString() << QString();
        QTest::newRow("station name dressed") << u"JAZZ CELLAR FM"_s << u"Jazz Cellar"_s << QString() << QString();
        QTest::newRow("station slogan") << u"Jazz Cellar - The best jazz in Lyon"_s << u"Jazz Cellar"_s
                                        << QString() << QString();
        QTest::newRow("address") << u"www.jazzcellar.example"_s << u"Jazz Cellar"_s << QString() << QString();
        QTest::newRow("address with scheme") << u"https://radio.example.org/listen"_s << QString() << QString()
                                             << QString();
        QTest::newRow("advert") << u"Advertisement"_s << QString() << QString() << QString();
        QTest::newRow("station marks") << u"*** Werbung"_s << u"SWR3"_s << QString() << QString();
        QTest::newRow("station marks with words") << u"*** SWR3 Gedanken: R. Schneeberger"_s << u"SWR3"_s
                                                  << QString() << QString();
        QTest::newRow("plus signs for spaces") << u"Damiano+David+-+Born+With+a+Broken+Heart"_s << QString()
                                               << u"Damiano David"_s << u"Born With a Broken Heart"_s;
        QTest::newRow("a plus in a name") << u"Florence + The Machine - Dog Days"_s << QString()
                                          << u"Florence + The Machine"_s << u"Dog Days"_s;
        QTest::newRow("ad break") << u"AD BREAK"_s << QString() << QString() << QString();
        QTest::newRow("unknown both") << u"Unknown - Unknown"_s << QString() << QString() << QString();
        QTest::newRow("dash only") << u" - "_s << QString() << QString() << QString();
        QTest::newRow("digits") << u"0"_s << QString() << QString() << QString();
        QTest::newRow("iheart advert") << u"Spot - text=\"Buy now\" song_spot=\"F\""_s << QString() << QString()
                                       << QString();
        // Real titles (round 3's sweep and KEXP's history). KEXP sends "Title - Artist - Album":
        // the kind of release at the end goes here, the order is learnt (titleOrderIsLearnt).
        QTest::newRow("kexp single") << u"Will I See the Stars - urban space - SINGLE"_s << u"KEXP"_s
                                     << u"Will I See the Stars"_s << u"urban space"_s;
        QTest::newRow("kexp single, other case") << u"In Death - Modele - Single"_s << u"KEXP"_s << u"In Death"_s
                                                 << u"Modele"_s;
        QTest::newRow("an ep at the end") << u"Night Tram - Ines Morel - EP"_s << QString() << u"Night Tram"_s
                                          << u"Ines Morel"_s;
        QTest::newRow("kexp album stays until learnt") << u"Bells and Dust - La Mano Sinistra - Omelas"_s
                                                       << u"KEXP"_s << u"Bells and Dust"_s
                                                       << u"La Mano Sinistra - Omelas"_s;
        QTest::newRow("a remaster is the song's") << u"Eagles - Please Come Home for Christmas - 2013 Remaster"_s
                                                  << u"Christmas FM Non-stop!"_s << u"Eagles"_s
                                                  << u"Please Come Home for Christmas - 2013 Remaster"_s;
        QTest::newRow("a remix is the song's") << u"Kenan Do\u011Fulu - S\u0131ms\u0131k\u0131 S\u0131k\u0131 S\u0131k\u0131 - Remix"_s
                                               << u"90lar turkey"_s << u"Kenan Do\u011Fulu"_s
                                               << u"S\u0131ms\u0131k\u0131 S\u0131k\u0131 S\u0131k\u0131 - Remix"_s;
        QTest::newRow("a song called Single") << u"Prince - Single"_s << QString() << u"Prince"_s << u"Single"_s;
        QTest::newRow("a programme in three parts")
            << u"Viktor und Anna Sawatzki - Wunschbox - KW 51 2026"_s << u"Radio Segenswelle Melodia"_s
            << u"Viktor und Anna Sawatzki"_s << u"Wunschbox - KW 51 2026"_s;
    }

    void titleOrderIsLearnt()
    {
        const SongInfo sent = songtitle::parse(u"Bells and Dust - La Mano Sinistra - Omelas"_s, u"KEXP"_s);
        const SongInfo turned = songtitle::titleFirst(sent);
        QCOMPARE(turned.artist, u"La Mano Sinistra"_s);
        QCOMPARE(turned.title, u"Bells and Dust"_s);
        QCOMPARE(turned.raw, sent.raw);
        const SongInfo two = songtitle::titleFirst(songtitle::parse(u"Meri Aashiqui - Jubin Nautiyal"_s, {}));
        QCOMPARE(two.artist, u"Jubin Nautiyal"_s);
        QCOMPARE(two.title, u"Meri Aashiqui"_s);
        // A title alone is left as it is.
        const SongInfo alone{.artist = {}, .title = u"Morning Show"_s, .raw = {}};
        QCOMPARE(songtitle::titleFirst(alone), alone);

        TitleOrder order;
        using Match = TitleOrder::Match;
        order.heard(Match::TitleFirst);
        QVERIFY(!order.isTitleFirst());
        order.heard(Match::None);
        order.heard(Match::TitleFirst);
        QVERIFY(order.isTitleFirst());
        // A station whose songs are known as sent as often is not turned by a few odd ones.
        order.reset();
        for (int i = 0; i < 3; ++i) {
            order.heard(Match::AsSent);
        }
        order.heard(Match::TitleFirst);
        order.heard(Match::TitleFirst);
        QVERIFY(!order.isTitleFirst());
    }

    void parse()
    {
        QFETCH(QString, text);
        QFETCH(QString, station);
        QFETCH(QString, artist);
        QFETCH(QString, title);
        const SongInfo song = songtitle::parse(text, station);
        QCOMPARE(song.artist, artist);
        QCOMPARE(song.title, title);
    }

    void fromMetadataPrefersSeparateTags()
    {
        const QVariantMap ogg{{u"ARTIST"_s, QByteArray("Ines Morel")}, {u"TITLE"_s, QByteArray("Night Tram")}};
        const SongInfo song = songtitle::fromMetadata(ogg, u"Jazz Cellar"_s);
        QCOMPARE(song.artist, u"Ines Morel"_s);
        QCOMPARE(song.title, u"Night Tram"_s);

        const QVariantMap icy{{u"icy-title"_s, QByteArray("Beyonc\xE9 - Halo")},
                              {u"icy-name"_s, QByteArray("Test FM")}};
        const SongInfo latin = songtitle::fromMetadata(icy, u"Test FM"_s);
        QCOMPARE(latin.artist, u"Beyonc\u00E9"_s);
        QCOMPARE(latin.title, u"Halo"_s);

        QVERIFY(songtitle::fromMetadata({}, u"Test FM"_s).isEmpty());
        QCOMPARE(latin.display(), u"Beyonc\u00E9 - Halo"_s);
    }

    void repeatedShortTextBecomesFiller()
    {
        qint64 now = 0;
        RepeatedTitleFilter filter([&now] { return now; });
        const auto air = [&](const QString& text, int seconds) {
            const bool filler = filter.isFiller(text);
            now += qint64(seconds) * 1000;
            return filler;
        };
        // A slogan between songs, 20 seconds each time.
        QVERIFY(!air(u"Your hits, your town"_s, 20));
        QVERIFY(!air(u"Kaito - Rain"_s, 200));
        QVERIFY(!air(u"Your hits, your town"_s, 20));
        QVERIFY(!air(u"Ines Morel - Night Tram"_s, 180));
        QVERIFY(air(u"Your hits, your town"_s, 20));
        // A song played twice in an hour stays a song: it lasted longer than a minute.
        QVERIFY(!air(u"Kaito - Rain"_s, 200));
        // An hour on, the slogan is forgotten.
        now += 2 * 60 * 60 * 1000;
        QVERIFY(!air(u"Your hits, your town"_s, 20));
    }
};

QTEST_GUILESS_MAIN(TestPlayerMetadata)
#include "tst_player_metadata.moc"
