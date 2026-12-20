// What happens to the listener's own data when things go wrong: damaged, newer, locked or
// unwritable files, backups that are cut short or hostile, imports of every kind, recordings a
// crash left behind, and the upgrade from each schema version.

#include "catalogue_test_data.h"
#include "core/db/connection.h"
#include "core/db/trouble.h"
#include "core/settings/settings.h"
#include "core/settings/settings_keys.h"
#include "services/catalogue/catalogue_schema.h"
#include "services/library/backup.h"
#include "services/library/history.h"
#include "services/library/importer.h"
#include "services/library/library.h"
#include "services/library/station_formats.h"
#include "services/player/recording_file.h"
#include "services/player/recordings_index.h"

#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRandomGenerator>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <memory>

using namespace Qt::StringLiterals;
using namespace radiobox::services::library;
using radiobox::core::Settings;
using radiobox::core::db::Connection;
using radiobox::core::db::Trouble;
using radiobox::services::RecordingInfo;
using radiobox::services::RecordingsIndex;
using formats::ImportedStation;
using formats::ImportResult;
using testdata::station;
namespace recordingfile = radiobox::services::recordingfile;
namespace keys = radiobox::core::keys;

class TestUserData : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    int m_files = 0;

    QString newPath(const QString& name = u"library"_s)
    {
        return m_dir.filePath(u"%1-%2.sqlite"_s.arg(name).arg(++m_files));
    }

    static bool write(const QString& path, const QByteArray& data)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    }

    static QStringList names(const QList<LibraryStation>& list)
    {
        QStringList result;
        for (const LibraryStation& s : list) {
            result << s.name;
        }
        return result;
    }

    static QStringList importedNames(const QList<ImportedStation>& list)
    {
        QStringList result;
        for (const ImportedStation& s : list) {
            result << s.name;
        }
        return result;
    }

    static QStringList filesIn(const QString& folder)
    {
        QStringList result;
        QDirIterator it(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            result << QDir(folder).relativeFilePath(it.next());
        }
        result.sort();
        return result;
    }

    // A library with a folder, a pinned favourite, a song and a played station.
    static void fill(Library& lib)
    {
        const qint64 folder = lib.addFolder(u"Work"_s);
        const qint64 a = lib.addFavourite(station(u"a"_s, u"Alpha"_s), folder);
        const qint64 b = lib.addFavourite(station(u"b"_s, u"Bravo"_s));
        lib.setPinned(b, true);
        lib.history().addSong(a, u"Alpha"_s, u"Artist"_s, u"Title"_s);
        lib.history().stoppedPlaying(lib.history().startedPlaying(b), QDateTime::currentDateTimeUtc());
    }

    static RecordingInfo recording(const QString& path, const QString& title)
    {
        RecordingInfo info;
        info.path = path;
        info.title = title;
        return info;
    }

    static void checkFilled(const Library& lib)
    {
        QCOMPARE(names(lib.favourites()), (QStringList{u"Bravo"_s, u"Alpha"_s}));
        QVERIFY(lib.favourites().at(0).pinned);
        QCOMPARE(lib.folders().value(0).name, u"Work"_s);
        QCOMPARE(lib.history().songCount(), 1);
        QCOMPARE(lib.history().stations().size(), 1);
    }

private Q_SLOTS:
    void initTestCase() { QVERIFY(m_dir.isValid()); }

    // The library and the catalogue as each schema version made them open in this build with
    // everything kept. A new schema version must add its own block here, made with the SQL of
    // that version as it shipped, so the step from every older version stays proven.
    void upgradeFromEveryVersion()
    {
        const QString path = newPath(u"v1"_s);
        {
            Connection c;
            QVERIFY(c.open(path));
            QVERIFY(c.execAll({
                u"CREATE TABLE stations (id INTEGER PRIMARY KEY, uuid TEXT UNIQUE, name TEXT NOT NULL, "
                "url TEXT NOT NULL, homepage TEXT NOT NULL DEFAULT '', favicon TEXT NOT NULL DEFAULT '', "
                "tags TEXT NOT NULL DEFAULT '', country TEXT NOT NULL DEFAULT '', "
                "countrycode TEXT NOT NULL DEFAULT '', language TEXT NOT NULL DEFAULT '', "
                "codec TEXT NOT NULL DEFAULT '', bitrate INTEGER NOT NULL DEFAULT 0, "
                "picture TEXT NOT NULL DEFAULT '', own INTEGER NOT NULL DEFAULT 0, "
                "edited INTEGER NOT NULL DEFAULT 0, loudness INTEGER NOT NULL DEFAULT 0, "
                "added_at INTEGER NOT NULL, removed_at INTEGER)"_s,
                u"CREATE INDEX stations_url ON stations(url)"_s,
                u"CREATE TABLE folders (id INTEGER PRIMARY KEY, name TEXT NOT NULL, position INTEGER NOT NULL)"_s,
                u"CREATE TABLE favourites (station_id INTEGER PRIMARY KEY REFERENCES stations(id) ON DELETE CASCADE, "
                "folder_id INTEGER REFERENCES folders(id) ON DELETE SET NULL, position INTEGER NOT NULL, "
                "pinned INTEGER NOT NULL DEFAULT 0, added_at INTEGER NOT NULL, removed_at INTEGER)"_s,
                u"CREATE TABLE station_history (id INTEGER PRIMARY KEY, "
                "station_id INTEGER NOT NULL REFERENCES stations(id) ON DELETE CASCADE, started_at INTEGER NOT NULL, "
                "seconds INTEGER NOT NULL DEFAULT 0)"_s,
                u"CREATE INDEX station_history_started ON station_history(started_at)"_s,
                u"CREATE INDEX station_history_station ON station_history(station_id)"_s,
                u"CREATE TABLE song_history (id INTEGER PRIMARY KEY, "
                "station_id INTEGER REFERENCES stations(id) ON DELETE SET NULL, station_name TEXT NOT NULL, "
                "artist TEXT NOT NULL DEFAULT '', title TEXT NOT NULL, played_at INTEGER NOT NULL, "
                "search_key TEXT NOT NULL DEFAULT '')"_s,
                u"CREATE INDEX song_history_played ON song_history(played_at)"_s,
                u"CREATE TABLE meta (key TEXT PRIMARY KEY, value TEXT) WITHOUT ROWID"_s,
                u"INSERT INTO stations (id, uuid, name, url, loudness, own, added_at) VALUES "
                "(1, 'u1', 'Kept One', 'https://one.example/live', 15, 0, 1700000000), "
                "(2, NULL, 'My Own', 'https://own.example/live', 0, 1, 1700000000)"_s,
                u"INSERT INTO folders (id, name, position) VALUES (1, 'Evening', 0)"_s,
                u"INSERT INTO favourites (station_id, folder_id, position, pinned, added_at) VALUES "
                "(1, 1, 0, 0, 1700000000), (2, NULL, 1, 1, 1700000000)"_s,
                u"INSERT INTO station_history (station_id, started_at, seconds) VALUES (1, 1700000000, 600)"_s,
                u"INSERT INTO song_history (station_id, station_name, artist, title, played_at, search_key) "
                "VALUES (1, 'Kept One', 'Artist', 'Song', 1700000100, ' artist song kept one ')"_s,
                u"PRAGMA user_version = 1"_s,
            }));
        }
        Library lib;
        QVERIFY(lib.open(path));
        QCOMPARE(lib.problem().trouble, Trouble::None);
        QCOMPARE(names(lib.favourites()), (QStringList{u"My Own"_s, u"Kept One"_s}));
        QCOMPARE(lib.favourites().at(1).loudness, 15);
        QCOMPARE(lib.favourites().at(1).folderId, lib.folders().value(0).id);
        QCOMPARE(lib.folders().value(0).name, u"Evening"_s);
        QCOMPARE(lib.history().songCount(), 1);
        QCOMPARE(lib.history().stations().size(), 1);
        QCOMPARE(lib.connection().userVersion(), 1);

        // The newest versions this build makes: when one moves, add its block above.
        Library fresh;
        QVERIFY(fresh.open(newPath()));
        QVERIFY2(fresh.connection().userVersion() == 1,
                 "the library has a new schema version: add a block for the old one to this test");
        QVERIFY2(radiobox::services::catalogue::schema::kVersion == 1,
                 "the catalogue has a new schema version: add a block for the old one to this test");
        Connection catalogue;
        QVERIFY(radiobox::services::catalogue::schema::open(catalogue, newPath(u"catalogue"_s)));
        QVERIFY(catalogue.exec(u"INSERT INTO hidden (uuid, name, hidden_at) VALUES ('h', 'Hidden', 1)"_s));
        const QString cataloguePath = catalogue.path();
        catalogue.close();
        Connection again;
        QVERIFY(radiobox::services::catalogue::schema::open(again, cataloguePath));
        QSqlQuery q = again.query();
        QVERIFY(q.exec(u"SELECT name FROM hidden"_s) && q.next());
        QCOMPARE(q.value(0).toString(), u"Hidden"_s);
    }

    void damagedLibraryIsSetAsideNotLost()
    {
        const QString path = newPath();
        QByteArray garbage(8192, Qt::Uninitialized);
        QRandomGenerator(7).fillRange(reinterpret_cast<quint32*>(garbage.data()), garbage.size() / 4);
        QVERIFY(write(path, garbage));
        QCOMPARE(radiobox::core::db::diagnose(path, 1), Trouble::Damaged);

        Library lib;
        QVERIFY(lib.open(path));
        QCOMPARE(lib.problem().trouble, Trouble::Damaged);
        QVERIFY(!lib.isStandIn());
        QVERIFY(lib.problem().keptAs.contains(u".damaged-"_s));
        QFile kept(lib.problem().keptAs);
        QVERIFY(kept.open(QIODevice::ReadOnly));
        QCOMPARE(kept.readAll(), garbage); // the old file, byte for byte
        fill(lib);
        checkFilled(lib);
    }

    void cutShortLibraryIsSetAside()
    {
        const QString path = newPath();
        {
            Library lib;
            QVERIFY(lib.open(path));
            for (int i = 0; i < 300; ++i) {
                lib.addFavourite(station(u"s%1"_s.arg(i), u"Station %1"_s.arg(i)));
            }
            lib.close();
        }
        QFile file(path);
        QVERIFY(file.size() > 16384);
        QVERIFY(file.resize(file.size() / 2 + 100));
        Library lib;
        QVERIFY(lib.open(path));
        QVERIFY(lib.problem().trouble == Trouble::Damaged || lib.favouriteCount() == 300);
        QVERIFY(lib.addFavourite(station(u"new"_s, u"New"_s)) > 0);
    }

    void newerLibraryIsLeftAlone()
    {
        const QString path = newPath();
        {
            Library lib;
            QVERIFY(lib.open(path));
            fill(lib);
            QVERIFY(lib.connection().exec(u"PRAGMA user_version = 9"_s));
            lib.close();
        }
        const QByteArray before = [&] {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        }();
        {
            Library lib;
            QVERIFY(lib.open(path));
            QCOMPARE(lib.problem().trouble, Trouble::Newer);
            QVERIFY(lib.isStandIn());
            QVERIFY(lib.addFavourite(station(u"c"_s, u"Charlie"_s)) > 0); // works, for this session
        }
        QFile after(path);
        QVERIFY(after.open(QIODevice::ReadOnly));
        QCOMPARE(after.readAll(), before);
    }

    void lockedLibraryIsReadFromACopy()
    {
        const QString path = newPath();
        {
            Library lib;
            QVERIFY(lib.open(path));
            fill(lib);
            lib.close();
        }
        Connection other;
        QVERIFY(other.open(path));
        QVERIFY(other.exec(u"PRAGMA locking_mode = EXCLUSIVE"_s));
        QVERIFY(other.exec(u"BEGIN EXCLUSIVE"_s));
        Library lib;
        QElapsedTimer timer;
        timer.start();
        QVERIFY(lib.open(path));
        // SQLite waits up to five seconds for the lock first.
        QVERIFY2(timer.elapsed() < 8000, "a locked file must not hold the start for long");
        QCOMPARE(lib.problem().trouble, Trouble::Busy);
        QVERIFY(lib.isStandIn());
        checkFilled(lib);
        QVERIFY(other.exec(u"ROLLBACK"_s));
    }

    void setAsideNeverOverwrites()
    {
        const QString path = newPath();
        QVERIFY(write(path, "first"));
        const QString one = radiobox::core::db::setAside(path, u"damaged");
        QVERIFY(write(path, "second"));
        const QString two = radiobox::core::db::setAside(path, u"damaged");
        QVERIFY(!one.isEmpty() && !two.isEmpty() && one != two);
        QVERIFY(QFile::exists(one) && QFile::exists(two) && !QFile::exists(path));
    }

    // A backup the app cannot use changes nothing; a hostile one writes nowhere but its folder.
    void backupsThatCannotBeUsed()
    {
        Library source;
        QVERIFY(source.open(newPath()));
        fill(source);
        const QByteArray file = backup::make(source, {}, {});

        Library lib;
        QVERIFY(lib.open(newPath()));
        fill(lib);
        const auto unchanged = [&] { checkFilled(lib); };

        backup::Restored cut = backup::restore(lib, file.left(file.size() / 2), {});
        QVERIFY(!cut.ok);
        QCOMPARE(cut.error, u"This backup is damaged or cut short, so nothing was changed."_s);
        unchanged();

        QJsonObject root = QJsonDocument::fromJson(file).object();
        root.remove(u"library"_s);
        QVERIFY(!backup::restore(lib, QJsonDocument(root).toJson(), {}).ok);
        unchanged();

        root = QJsonDocument::fromJson(file).object();
        QJsonObject tables = root.value(u"library"_s).toObject();
        tables.remove(u"favourites"_s);
        root.insert(u"library"_s, tables);
        const backup::Restored partial = backup::restore(lib, QJsonDocument(root).toJson(), {});
        QVERIFY(!partial.ok);
        QCOMPARE(partial.error, u"This backup is incomplete, so nothing was changed."_s);
        unchanged();

        root = QJsonDocument::fromJson(file).object();
        root.insert(u"version"_s, 99);
        QVERIFY(!backup::restore(lib, QJsonDocument(root).toJson(), {}).ok);
        unchanged();

        // A picture whose key climbs out of the pictures folder is not written.
        root = QJsonDocument::fromJson(file).object();
        root.insert(u"pictures"_s,
                    QJsonObject{{u"../../escaped"_s, QJsonObject{{u"name"_s, u"x.png"_s},
                                                                  {u"data"_s, QString::fromLatin1(QByteArray("png").toBase64())}}}});
        const QString pictures = m_dir.filePath(u"hostile/pictures"_s);
        QDir().mkpath(pictures);
        QVERIFY(backup::restore(lib, QJsonDocument(root).toJson(), pictures).ok);
        QCOMPARE(filesIn(m_dir.filePath(u"hostile"_s)), QStringList{});
        QVERIFY(!QFile::exists(m_dir.filePath(u"escaped-x.png"_s)));
    }

    // Every setting a backup carries comes back, except those that belong to one computer;
    // keys this version does not know are left out.
    void settingsTravelInABackup()
    {
        Settings mine(m_dir.filePath(u"mine.conf"_s));
        mine.setVolume(23);
        mine.setTheme(Settings::Theme::Dark);
        mine.setEqualizer(R"({"bands":[1,2,3]})");
        mine.setAudioDevice(u"pulse/speakers"_s);
        mine.sync();
        QJsonObject values = mine.exported();
        QCOMPARE(values.value(keys::kVolume.toString()).toVariant().toInt(), 23);
        values.insert(u"old/renamedKey"_s, u"whatever"_s);

        Settings theirs(m_dir.filePath(u"theirs.conf"_s));
        theirs.setAudioDevice(u"alsa/usb"_s);
        theirs.imported(values);
        QCOMPARE(theirs.volume(), 23);
        QCOMPARE(theirs.theme(), Settings::Theme::Dark);
        QCOMPARE(theirs.equalizer(), QByteArray(R"({"bands":[1,2,3]})"));
        QCOMPARE(theirs.audioDevice(), u"alsa/usb"_s);
        QSettings raw(theirs.fileName(), QSettings::IniFormat);
        QVERIFY(!raw.contains(u"old/renamedKey"_s));
    }

    // Each key of settings_keys.h: a fresh file answers its default, a written value survives a
    // new Settings on the same file (a restart), and nonsense in the file reads as the default.
    void everySettingSurvivesARestart()
    {
        const QString file = m_dir.filePath(u"restart.conf"_s);
        {
            QSettings raw(file, QSettings::IniFormat);
            raw.setValue(u"removed/longAgo"_s, 5); // a key an older version had
            raw.setValue(keys::kVolume.toString(), u"loud"_s);
            raw.setValue(keys::kTheme.toString(), u"Purple"_s);
            raw.setValue(keys::kTextSize.toString(), u"nan"_s);
            raw.setValue(keys::kSleepMinutes.toString(), -40);
            raw.setValue(keys::kBuffer.toString(), u"Enormous"_s);
            raw.setValue(keys::kHomeCountry.toString(), u"Germany"_s);
        }
        {
            Settings s(file);
            QVERIFY(s.volume() >= Settings::kMinVolume && s.volume() <= Settings::kMaxVolume);
            QCOMPARE(s.theme(), Settings::Theme::System);
            QCOMPARE(s.textSize(), 1.0);
            QCOMPARE(s.buffer(), Settings::Buffer::Normal);
            QVERIFY(s.sleepMinutes() >= 1);
            QVERIFY(s.homeCountry().size() == 2 || s.homeCountry().isEmpty());
            s.setVolume(140);
            QCOMPARE(s.volume(), 100);
            s.setVolume(7);
            s.setTheme(Settings::Theme::Light);
            s.setTextSize(1.25);
            s.setMuted(true);
            s.setRecordingFolder(m_dir.filePath(u"Rec"_s));
        }
        Settings again(file);
        QCOMPARE(again.volume(), 7);
        QCOMPARE(again.theme(), Settings::Theme::Light);
        QCOMPARE(again.textSize(), 1.25);
        QVERIFY(again.muted());
        QCOMPARE(again.recordingFolder(), m_dir.filePath(u"Rec"_s));
        for (const QStringView key : keys::kAll) {
            QVERIFY2(Settings::defaultValue(key).isValid(), qPrintable(key.toString()));
        }
    }

    // Files in the shapes other programs write them.
    void importSamplesFromTheWild()
    {
        // A byte order mark and Windows line ends.
        const ImportResult crlf = formats::readM3u(
            "\xEF\xBB\xBF#EXTM3U\r\n#EXTINF:-1 tvg-name=\"A, B\" group-title=\"News, Talk\",Radio \xC3\x9C\r\n"
            "http://one.example/live\r\n\r\n#EXTINF:-1,Second\r\nhttps://two.example/live\r\n");
        QCOMPARE(importedNames(crlf.stations), (QStringList{u"Radio \u00DC"_s, u"Second"_s}));
        QCOMPARE(crlf.stations[0].url, u"http://one.example/live"_s);

        // Latin-1, as old players wrote it.
        const ImportResult latin = formats::readPls(
            "[playlist]\nNumberOfEntries=1\nFile1=http://caf\xE9.example/\nTitle1=Caf\xE9 Musique\n");
        QCOMPARE(importedNames(latin.stations), QStringList{u"Caf\u00E9 Musique"_s});

        // Relative paths, local files and empty entries are left out and counted.
        const ImportResult mixed = formats::readM3u("#EXTM3U\n#EXTINF:-1,Local\nmusic/song.mp3\n"
                                                    "#EXTINF:-1,File\nfile:///home/x/a.mp3\n#EXTINF:-1,Empty\n\n"
                                                    "#EXTINF:-1,Good\nhttp://good.example/\n");
        QCOMPARE(importedNames(mixed.stations), QStringList{u"Good"_s});
        QCOMPARE(mixed.skipped, 2);

        // Radiobox's own list with a byte order mark.
        const ImportResult json = formats::readJson(
            "\xEF\xBB\xBF{\"format\":\"radiobox-stations\",\"version\":1,\"stations\":"
            "[{\"name\":\"J\",\"url\":\"http://j.example/\",\"pinned\":true,\"folder\":\"F\"}]}");
        QVERIFY2(json.error.isEmpty(), qPrintable(json.error));
        QCOMPARE(importedNames(json.stations), QStringList{u"J"_s});
        QVERIFY(json.stations[0].pinned);
        QCOMPARE(json.stations[0].folder, u"F"_s);

        QVERIFY(!formats::readJson("<html><body>Sign in to the hotel's network</body></html>").error.isEmpty());
        QVERIFY(formats::readOpml("not xml at all").stations.isEmpty());
    }

    // Radiobox's own list keeps order, folders and pins; duplicates come in once.
    void ownListRoundTripsWithFoldersAndPins()
    {
        Library source;
        QVERIFY(source.open(newPath()));
        const qint64 jazz = source.addFolder(u"Jazz"_s);
        const qint64 a = source.addFavourite(station(u"a"_s, u"Alpha"_s), jazz);
        source.addFavourite(station(u"b"_s, u"Bravo"_s));
        const qint64 c = source.addFavourite(station(u"c"_s, u"Charlie"_s), jazz);
        source.setPinned(c, true);
        QList<formats::ExportedStation> out;
        for (const LibraryStation& s : source.favourites()) {
            out.append({.station = s, .folder = s.folderId == jazz ? u"Jazz"_s : QString()});
        }
        Q_UNUSED(a);
        out.append(out.first()); // the same station twice in the file
        const ImportResult in = formats::readJson(formats::writeJson(out));
        QCOMPARE(in.stations.size(), 4);

        Library target;
        QVERIFY(target.open(newPath()));
        const importer::Summary summary =
            importer::importStations(target, in.stations, importer::Options{.folderId = 0, .keepSourceFolders = true, .lookup = {}, .lookupAddress = {}});
        QCOMPARE(summary.added, 3);
        QCOMPARE(summary.alreadyThere, 1);
        QCOMPARE(names(target.favourites()), names(source.favourites()));
        QVERIFY(target.favourites().at(0).pinned);
        QCOMPARE(target.folders().value(0).name, u"Jazz"_s);
        QCOMPARE(target.favouriteCount(target.folders().value(0).id), 2);
    }

    // A playlist from another app names its stations by address alone: one the list knows
    // comes in as that station (its picture, place and styles, and the marks a listed station
    // gets), not as one of the user's own, under the name the file gives it. One already a
    // favourite comes in once.
    void anImportedAddressTheListKnowsIsThatStation()
    {
        const radiobox::services::catalogue::Station listed = station(u"soma"_s, u"SomaFM Drone Zone"_s, u"United States"_s, u"US"_s);
        const ImportResult in = formats::readM3u("#EXTM3U\n#EXTINF:-1,Drone zone (from my old app)\n" +
                                                 listed.url.toUtf8() + "\n#EXTINF:-1,My Own\nhttp://own.example/live\n");
        QCOMPARE(in.stations.size(), 2);
        Library lib;
        QVERIFY(lib.open(newPath()));
        importer::Options options;
        options.lookupAddress = [&listed](const QString& url) -> std::optional<radiobox::services::catalogue::Station> {
            return url == listed.url ? std::optional(listed) : std::nullopt;
        };
        const importer::Summary summary = importer::importStations(lib, in.stations, options);
        QCOMPARE(summary.added, 2);
        const QList<LibraryStation> kept = lib.favourites();
        QCOMPARE(kept.size(), 2);
        QCOMPARE(kept.at(0).uuid, u"soma"_s);
        // The name in the file is the one the user knows it by.
        QCOMPARE(kept.at(0).name, u"Drone zone (from my old app)"_s);
        QVERIFY(!kept.at(0).own);
        QVERIFY(kept.at(1).own);
        // Again: both are there already.
        const importer::Summary again = importer::importStations(lib, in.stations, options);
        QCOMPARE(again.added, 0);
        QCOMPARE(again.alreadyThere, 2);
        // The same station by another spelling of its address is counted as there before the
        // import, as the import will find it.
        const ImportResult other = formats::readM3u("#EXTM3U\n#EXTINF:-1,Drone\nHTTP://www.stream.example/soma/\n");
        importer::Options spelt;
        spelt.lookupAddress = [&listed](const QString&) -> std::optional<radiobox::services::catalogue::Station> {
            return listed;
        };
        QCOMPARE(importer::countAlreadyFavourite(lib, other.stations, spelt.lookupAddress), 1);
        QCOMPARE(importer::importStations(lib, other.stations, spelt).alreadyThere, 1);
    }

    // Ten thousand stations come in whole, in one go, in order.
    void tenThousandInOneGo()
    {
        QByteArray m3u = "#EXTM3U\n";
        for (int i = 0; i < 10000; ++i) {
            m3u += "#EXTINF:-1," + QByteArray::number(i) + " Station\nhttp://s" + QByteArray::number(i) +
                   ".example/live\n";
        }
        const ImportResult in = formats::readM3u(m3u);
        QCOMPARE(in.stations.size(), 10000);
        Library lib;
        QVERIFY(lib.open(newPath()));
        int signals = 0;
        connect(&lib, &Library::favouritesChanged, this, [&signals] { ++signals; });
        QElapsedTimer timer;
        timer.start();
        const importer::Summary summary = importer::importStations(lib, in.stations, {});
        qInfo() << "10,000 stations imported in" << timer.elapsed() << "ms," << signals << "change signals";
        QCOMPARE(summary.added, 10000);
        QCOMPARE(lib.favouriteCount(), 10000);
        QCOMPARE(lib.favourites().at(9999).name, u"9999 Station"_s);
        QVERIFY(timer.elapsed() < 20000);
    }

    // Names from a station or a song never leave the recordings folder, never hide what a
    // file is, and always fit the file system.
    void recordingNamesAreSafe()
    {
        const recordingfile::Fields hostile{.artist = u"../../.."_s,
                                            .title = u"evil\u202Egpj.mp3"_s,
                                            .station = u"/etc/passwd"_s,
                                            .when = QDateTime(QDate(2026, 12, 19), QTime(21, 37))};
        const QString relative = recordingfile::expand(u"{station}/{artist} - {title}"_s, hostile);
        QVERIFY(!relative.contains(u".."_s));
        QVERIFY(!relative.startsWith(u'/'));
        QVERIFY(!relative.contains(QChar(0x202E)));
        const QString folder = m_dir.filePath(u"Recordings"_s);
        const QString path = recordingfile::uniquePath(folder, relative, u"mp3"_s);
        QVERIFY2(QFileInfo(path).absoluteFilePath().startsWith(folder + u'/'), qPrintable(path));

        const QString huge(100000, u'\u6F22');
        const QString cjk = recordingfile::safeName(huge);
        QVERIFY(cjk.toUtf8().size() <= 200);
        QVERIFY(write(recordingfile::uniquePath(folder, cjk + u" (incomplete)"_s, u"mp3"_s), "x"));
        const QString emoji = recordingfile::safeName(QString(300, u'a') + QString::fromUtf8("\xF0\x9F\x8E\xB5").repeated(80));
        QVERIFY(!emoji.back().isHighSurrogate());
        QCOMPARE(recordingfile::safeName(u"\u0001\t\n"_s), u"Recording"_s);
    }

    // A recording a crash left half written is named and listed; one another Radiobox is
    // writing, one of this run, or one written moments ago, is left alone.
    void recordingsLeftBehindAreFound()
    {
        const QString folder = m_dir.filePath(u"Left"_s);
        const QString old = folder + u"/.radiobox-recording-999999-1.mp3"_s;
        const QString fresh = folder + u"/.radiobox-recording-999998-2.mp3"_s;
        const QString live = recordingfile::tempPath(folder, 3, u"mp3"_s);
        const QString empty = folder + u"/.radiobox-recording-999997-4.ogg"_s;
        // A run in a Flatpak has the same process id every time: the last one's file is no
        // file of this run's.
        const QString samePid = folder + u"/.radiobox-recording-%1-5.mp3"_s.arg(QCoreApplication::applicationPid());
        // Another Radiobox writing now, with the same process id in its own sandbox.
        const QString other = folder + u"/.radiobox-recording-0123abcd-6.mp3"_s;
        QLockFile otherRun(recordingfile::runLockPath(folder, u"0123abcd"_s));
        QVERIFY(QDir().mkpath(folder));
        QVERIFY(otherRun.tryLock(0));
        QVERIFY(write(old, QByteArray(4096, 'a')));
        QVERIFY(write(fresh, QByteArray(4096, 'b')));
        QVERIFY(write(live, QByteArray(4096, 'c')));
        QVERIFY(write(empty, {}));
        QVERIFY(write(samePid, QByteArray(2048, 'd')));
        QVERIFY(write(other, QByteArray(1024, 'e')));
        const QDateTime hourAgo = QDateTime::currentDateTime().addSecs(-3600);
        QStringList aged{old, live, empty, samePid, other};
#ifndef Q_OS_WIN
        aged << otherRun.fileName(); // Windows keeps a held lock file shut to everyone else
#endif
        for (const QString& file : std::as_const(aged)) {
            QFile f(file);
            QVERIFY(f.open(QIODevice::ReadWrite));
            QVERIFY(f.setFileTime(hourAgo, QFileDevice::FileModificationTime));
        }
        QList<RecordingInfo> found = recordingfile::recoverLeftovers(folder);
        QCOMPARE(found.size(), 2);
        std::ranges::sort(found, {}, &RecordingInfo::bytes);
        QVERIFY(found[0].path.contains(u"Recording cut off "_s));
        QCOMPARE(found[0].bytes, 2048);
        QCOMPARE(found[1].bytes, 4096);
        QVERIFY(!found[0].complete);
        QVERIFY(QFile::exists(fresh) && QFile::exists(live) && QFile::exists(other));
        QVERIFY(!QFile::exists(old) && !QFile::exists(empty) && !QFile::exists(samePid));
        QVERIFY(recordingfile::recoverLeftovers(folder).isEmpty());
        // Once that Radiobox is gone, its file is found too.
        otherRun.unlock();
        found = recordingfile::recoverLeftovers(folder);
        QCOMPARE(found.size(), 1);
        QCOMPARE(found[0].bytes, 1024);
        QVERIFY(!QFile::exists(otherRun.fileName()));
        // This run's own names never meet another run's.
        QVERIFY(!recordingfile::runToken().isEmpty());
        QVERIFY(!live.contains(QString::number(QCoreApplication::applicationPid()) + u'-'));
    }

    // Recordings on a disk that is not plugged in stay on the list for when it is back.
    void recordingsOnAnUnpluggedDiskAreKept()
    {
        const QString list = m_dir.filePath(u"index/recordings.json"_s);
        const QString disk = m_dir.filePath(u"usb"_s);
        const QString here = m_dir.filePath(u"here/one.mp3"_s);
        QVERIFY(write(disk + u"/Radiobox/away.mp3"_s, "a"));
        QVERIFY(write(here, "h"));
        {
            RecordingsIndex index(list);
            index.load();
            index.add(recording(disk + u"/Radiobox/away.mp3"_s, u"Away"_s));
            index.add(recording(here, u"Here"_s));
        }
        QVERIFY(QDir(disk).removeRecursively()); // unplugged
        {
            RecordingsIndex index(list);
            index.load();
            QCOMPARE(index.recordings().size(), 1);
            index.add(recording(m_dir.filePath(u"here/two.mp3"_s), u"Two"_s));
        }
        QVERIFY(write(disk + u"/Radiobox/away.mp3"_s, "a")); // plugged in again
        RecordingsIndex index(list);
        index.load();
        QStringList titles;
        for (const RecordingInfo& info : index.recordings()) {
            titles << info.title;
        }
        QVERIFY2(titles.contains(u"Away"_s), qPrintable(titles.join(u", ")));
    }
};

QTEST_GUILESS_MAIN(TestUserData)
#include "tst_user_data.moc"
