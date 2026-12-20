#include "catalogue_test_data.h"
#include "core/db/connection.h"
#include "services/library/backup.h"
#include "services/library/history.h"
#include "services/library/importer.h"
#include "services/library/library.h"
#include "services/library/other_apps.h"
#include "services/library/station_formats.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <memory>

using namespace Qt::StringLiterals;
using namespace radiobox::services::library;
using formats::ImportedStation;
using formats::ImportResult;
using testdata::station;

class TestImportFormats : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    static QString sample(const QString& name)
    {
        return QStringLiteral(RADIOBOX_TEST_DATA) + u"/import/"_s + name;
    }

    static QStringList names(const QList<ImportedStation>& list)
    {
        QStringList result;
        for (const ImportedStation& s : list) {
            result << s.name;
        }
        return result;
    }

    // Makes an SQLite file from one of the .sql samples, the way the other app would have it.
    bool makeDatabase(const QString& sql, const QString& path)
    {
        QFile file(sample(sql));
        if (!file.open(QIODevice::ReadOnly)) {
            return false;
        }
        QDir().mkpath(QFileInfo(path).absolutePath());
        radiobox::core::db::Connection c;
        if (!c.open(path)) {
            return false;
        }
        for (const QString& statement : QString::fromUtf8(file.readAll()).replace(u"\r\n"_s, u"\n"_s).split(u";\n"_s)) {
            QString code;
            for (const QString& line : statement.split(u'\n')) {
                if (!line.trimmed().startsWith(u"--"_s)) {
                    code += line + u'\n';
                }
            }
            if (!code.trimmed().isEmpty() && !c.exec(code.trimmed())) {
                return false;
            }
        }
        return true;
    }

    std::unique_ptr<Library> library(const QString& name)
    {
        auto l = std::make_unique<Library>();
        if (!l->open(m_dir.filePath(name))) {
            return nullptr;
        }
        return l;
    }

private Q_SLOTS:
    void m3u()
    {
        const ImportResult r = formats::readFile(sample(u"stations.m3u"_s));
        QVERIFY(r.ok());
        QCOMPARE(r.format, u"M3U"_s);
        QCOMPARE(names(r.stations),
                 (QStringList{u"Jazz Cellar"_s, u"Radio Zindagi Lucknow"_s, u"plain.example"_s}));
        QCOMPARE(r.stations[0].favicon, u"https://img.example/cellar.png"_s);
        QCOMPARE(r.stations[0].folder, u"Jazz"_s);
        QCOMPARE(r.stations[1].uuid, u"9c62a188-6155-486c-adb9-6b1744b32cc0"_s);
        QVERIFY(r.stations[0].uuid.isEmpty());
    }

    void pls()
    {
        const ImportResult r = formats::readFile(sample(u"stations.pls"_s));
        QCOMPARE(r.format, u"PLS"_s);
        // The second title is Latin-1 in the file.
        QCOMPARE(names(r.stations), (QStringList{u"PLS One"_s, u"Café Two"_s}));
        QCOMPARE(r.stations[0].url, u"http://pls-one.example:8000/stream"_s);
    }

    void opml()
    {
        const ImportResult r = formats::readFile(sample(u"stations.opml"_s));
        QCOMPARE(r.format, u"OPML"_s);
        QCOMPARE(names(r.stations), (QStringList{u"Top Level FM"_s, u"Sunrise Bhakti"_s, u"Coffee Radio"_s}));
        QCOMPARE(r.stations[0].folder, QString());
        QCOMPARE(r.stations[1].folder, u"Morning"_s);
        QCOMPARE(r.stations[2].folder, u"Morning"_s);
        QCOMPARE(r.stations[1].uuid, u"11111111-2222-3333-4444-555555555555"_s);
        QCOMPARE(r.stations[0].favicon, u"https://top.example/logo.png"_s);
        QVERIFY(!formats::readOpml("<opml><body><outline").ok());
    }

    void json()
    {
        const ImportResult r = formats::readFile(sample(u"radio-browser.json"_s));
        QCOMPARE(r.format, u"JSON"_s);
        QCOMPARE(names(r.stations), (QStringList{u"Blasmusikradio"_s, u"Nordlys FM"_s}));
        QCOMPARE(r.stations[0].url, u"https://stream.example/blasmusik"_s); // the resolved stream
        QCOMPARE(r.stations[0].uuid, u"ffc0d701-f43b-4232-8be6-f7ff72add8ef"_s);
        QCOMPARE(r.stations[1].countryCode, u"NO"_s);
        QVERIFY(!formats::readJson("{not json").ok());
    }

    void tuner()
    {
        const ImportResult starred = other_apps::readTuner(sample(u"tuner-starred.json"_s));
        QCOMPARE(starred.format, u"Tuner"_s);
        QCOMPARE(names(starred.stations), QStringList{u"Tuner Jazz"_s});
        QCOMPARE(starred.stations[0].url, u"https://tuner-jazz.example/stream"_s);
        const ImportResult v1 = other_apps::readTuner(sample(u"tuner-favorites-v1.json"_s));
        QCOMPARE(names(v1.stations), QStringList{u"Global FM"_s});
        QCOMPARE(v1.stations[0].country, u"Switzerland"_s);
    }

    void shortwaveAndOliviaFoundOnThisComputer()
    {
        const QString home = m_dir.filePath(u"home"_s);
        const QString shortwave = home + u"/.var/app/de.haeckerfelix.Shortwave/data/shortwave/shortwave.db"_s;
        const QString olivia =
            home + u"/.local/share/org.keshavnrj.ubuntu/Olivia/storeDatabase/hjkfdsll/hjkfdsll.db"_s;
        const QString tuner = home + u"/.local/share/io.github.tuner_labs.tuner/starred.json"_s;
        QVERIFY(makeDatabase(u"shortwave.sql"_s, shortwave));
        QVERIFY(makeDatabase(u"olivia.sql"_s, olivia));
        QDir().mkpath(QFileInfo(tuner).absolutePath());
        QVERIFY(QFile::copy(sample(u"tuner-starred.json"_s), tuner));

        const QList<other_apps::Found> found = other_apps::find(home);
        QCOMPARE(found.size(), 3);
        QCOMPARE(found[0].app, u"Shortwave"_s);
        QCOMPARE(found[0].stations, 3);
        QCOMPARE(found[1].app, u"Tuner"_s);
        QCOMPARE(found[2].app, u"Olivia"_s);
        QCOMPARE(found[2].stations, 1);

        const ImportResult sw = other_apps::read(found[0]);
        QCOMPARE(sw.stations[0].name, u"Radio Zindagi"_s);
        QCOMPARE(sw.stations[0].url, u"https://zindagi.example/live"_s);
        QCOMPARE(sw.stations[0].uuid, u"9c62a188-6155-486c-adb9-6b1744b32cc0"_s);
        QVERIFY(sw.stations[1].uuid.isEmpty()); // a station made in Shortwave
        QCOMPARE(sw.stations[1].url, u"https://own.example/stream"_s);
        QVERIFY(sw.stations[2].url.isEmpty()); // kept as its id alone

        const ImportResult ol = other_apps::read(found[2]);
        QCOMPARE(ol.stations[0].name, u"Radio Paradise (320k)"_s);
        QCOMPARE(ol.stations[0].language, u"English"_s);
    }

    void importIntoFavourites()
    {
        auto lib = library(u"import.sqlite"_s);
        QVERIFY(lib);
        lib->addFavourite(station(u"9c62a188-6155-486c-adb9-6b1744b32cc0"_s, u"Radio Zindagi Lucknow"_s));
        const QString home = m_dir.filePath(u"home2"_s);
        const QString db = home + u"/.local/share/shortwave/shortwave.db"_s;
        QVERIFY(makeDatabase(u"shortwave.sql"_s, db));
        const ImportResult sw = other_apps::readShortwave(db);
        QCOMPARE(importer::countAlreadyFavourite(*lib, sw.stations), 1);

        importer::Options options;
        options.folderId = lib->addFolder(u"shortwave"_s);
        options.lookup = [](const QString& uuid) -> std::optional<radiobox::services::catalogue::Station> {
            if (uuid == u"ab12cd34-0000-4000-8000-0000000000bb"_s) {
                return station(uuid, u"Found In The Catalogue"_s);
            }
            return std::nullopt;
        };
        const importer::Summary summary = importer::importStations(*lib, sw.stations, options);
        QCOMPARE(summary.added, 2);
        QCOMPARE(summary.alreadyThere, 1);
        QCOMPARE(summary.unusable, 0);
        QCOMPARE(lib->favouriteCount(options.folderId), 2);
        QVERIFY(lib->isFavouriteUuid(u"ab12cd34-0000-4000-8000-0000000000bb"_s));

        // Folders of the source kept, made when missing.
        const ImportResult opml = formats::readFile(sample(u"stations.opml"_s));
        importer::Options keep;
        keep.keepSourceFolders = true;
        QCOMPARE(importer::importStations(*lib, opml.stations, keep).added, 3);
        const qint64 morning = lib->folderNamed(u"Morning"_s);
        QCOMPARE(lib->favouriteCount(morning), 2);
        // A second import of the same file adds nothing.
        QCOMPARE(importer::importStations(*lib, opml.stations, keep).alreadyThere, 3);
    }

    void exportRoundTrips()
    {
        auto lib = library(u"export.sqlite"_s);
        QVERIFY(lib);
        auto first = station(u"e1"_s, u"Café \"Quoted\", FM"_s);
        first.favicon = u"https://e1.example/logo.png"_s;
        const qint64 folder = lib->addFolder(u"Évening"_s);
        lib->addFavourite(first, folder);
        lib->addOwnStation({.name = u"Own One"_s,
                            .url = u"https://own1.example/live"_s,
                            .picture = {},
                            .tags = {},
                            .folderId = 0});
        const QList<formats::ExportedStation> out = importer::favouritesForExport(*lib);
        QCOMPARE(out.size(), 2);

        const QList<std::pair<QString, QByteArray>> files{
            {u"M3U"_s, formats::writeM3u(out)},
            {u"PLS"_s, formats::writePls(out)},
            {u"OPML"_s, formats::writeOpml(out, u"Radiobox favourites"_s)},
            {u"JSON"_s, formats::writeJson(out)},
        };
        for (const auto& [format, data] : files) {
            const QString path = m_dir.filePath(u"out."_s + format.toLower());
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(data);
            file.close();
            const ImportResult back = formats::readFile(path);
            QVERIFY2(back.ok(), qPrintable(format));
            QCOMPARE(back.format, format);
            QCOMPARE(back.stations.size(), 2);
            // OPML groups by folder, so look the station up by its address.
            const auto it = std::find_if(back.stations.cbegin(), back.stations.cend(),
                                         [&first](const ImportedStation& s) { return s.url == first.url; });
            QVERIFY2(it != back.stations.cend(), qPrintable(format));
            QCOMPARE(it->name, u"Café \"Quoted\", FM"_s);
            if (format != u"PLS"_s) {
                QCOMPARE(it->uuid, u"e1"_s);
                QCOMPARE(it->folder, u"Évening"_s);
                QCOMPARE(it->favicon, u"https://e1.example/logo.png"_s);
            }
        }
    }

    void fullBackupAndRestore()
    {
        auto lib = library(u"backup.sqlite"_s);
        QVERIFY(lib);
        const QString ownPictures = m_dir.filePath(u"own-pictures"_s);
        QVERIFY(QDir().mkpath(ownPictures));
        const QString picture = QDir(ownPictures).filePath(u"pic.png"_s);
        QFile pic(picture);
        QVERIFY(pic.open(QIODevice::WriteOnly));
        pic.write("not really a png");
        pic.close();
        const qint64 folder = lib->addFolder(u"Work"_s);
        const qint64 a = lib->addFavourite(station(u"a"_s, u"Alpha"_s), folder);
        const qint64 b = lib->addFavourite(station(u"b"_s, u"Bravo"_s));
        lib->setPinned(b, true);
        lib->setLoudness(a, 20);
        lib->editStation(
            a, Library::Edit{.name = {}, .url = {}, .tags = {}, .picture = picture, .homepage = {}});
        lib->history().addSong(a, u"Alpha"_s, u"Artist"_s, u"Title"_s);
        lib->history().stoppedPlaying(lib->history().startedPlaying(b), QDateTime::currentDateTimeUtc());

        backup::Extras extras;
        extras.settings = QJsonObject{{u"player/volume"_s, 55}};
        extras.equalizerPresets = QByteArray("\x00\x01opaque", 8);
        extras.hiddenStations = QJsonArray{QJsonObject{{u"uuid"_s, u"h"_s}, {u"name"_s, u"Hidden"_s}}};
        const QByteArray file = backup::make(*lib, extras, ownPictures);

        auto other = library(u"restored.sqlite"_s);
        QVERIFY(other);
        other->addFavourite(station(u"z"_s, u"Replaced"_s));
        QVERIFY(!backup::restore(*other, "{\"format\":\"something else\"}", {}).ok);
        QCOMPARE(other->favouriteCount(), 1); // a bad file changes nothing
        const backup::Restored restored = backup::restore(*other, file, m_dir.filePath(u"pictures"_s));
        QVERIFY2(restored.ok, qPrintable(restored.error));
        QCOMPARE(restored.favourites, 2);
        QCOMPARE(restored.songs, 1);
        QCOMPARE(restored.extras.settings.value(u"player/volume"_s).toInt(), 55);
        QCOMPARE(restored.extras.equalizerPresets, QByteArray("\x00\x01opaque", 8));
        QCOMPARE(restored.extras.hiddenStations.size(), 1);
        const QList<LibraryStation> favs = other->favourites();
        QCOMPARE(favs.size(), 2);
        QCOMPARE(favs[0].name, u"Bravo"_s);
        QVERIFY(favs[0].pinned);
        QCOMPARE(favs[1].loudness, 20);
        QCOMPARE(other->folders().value(0).name, u"Work"_s);
        QCOMPARE(favs[1].folderId, other->folders().value(0).id);
        QVERIFY(favs[1].picture.startsWith(m_dir.filePath(u"pictures"_s)));
        QFile restoredPicture(favs[1].picture);
        QVERIFY(restoredPicture.open(QIODevice::ReadOnly));
        QCOMPARE(restoredPicture.readAll(), QByteArray("not really a png"));
        QCOMPARE(other->history().songCount(), 1);
        QCOMPARE(other->history().stations().size(), 1);
    }

    void backupCarriesNoOtherFile()
    {
        // A file of the computer's that no backup may carry away.
        const QString secret = m_dir.filePath(u"secret.txt"_s);
        QFile file(secret);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("private words");
        file.close();
        const QString pictures = m_dir.filePath(u"lib-pictures"_s);
        QVERIFY(QDir().mkpath(pictures));
        const QByteArray secretData = QByteArray("private words").toBase64();

        // A shared backup that names the file as a station's picture, with no picture of its own.
        auto lib = library(u"shared.sqlite"_s);
        QVERIFY(lib);
        const qint64 a = lib->addFavourite(station(u"a"_s, u"Alpha"_s));
        lib->editStation(a, Library::Edit{.name = {}, .url = {}, .tags = {}, .picture = secret, .homepage = {}});
        // Made by a Radiobox that read any path: the file would be in it.
        QByteArray shared = backup::make(*lib, {}, pictures);
        QVERIFY(!shared.contains(secretData));
        QVERIFY(shared.contains(secret.toUtf8()));

        auto other = library(u"victim.sqlite"_s);
        QVERIFY(other);
        const backup::Restored restored = backup::restore(*other, shared, pictures);
        QVERIFY2(restored.ok, qPrintable(restored.error));
        QCOMPARE(other->favourites().value(0).name, u"Alpha"_s);
        QCOMPARE(other->favourites().value(0).picture, QString());
        // The next backup of the restored library carries nothing of the file either.
        const QByteArray next = backup::make(*other, {}, pictures);
        QVERIFY(!next.contains(secretData));
        QVERIFY(!next.contains(secret.toUtf8()));

        // A link in the picture folder to a file outside it is no picture of the library's.
        const QString link = QDir(pictures).filePath(u"logo.png"_s);
        QVERIFY(QFile::link(secret, link));
        lib->editStation(a, Library::Edit{.name = {}, .url = {}, .tags = {}, .picture = link, .homepage = {}});
        QVERIFY(!backup::make(*lib, {}, pictures).contains(secretData));
    }
};

QTEST_GUILESS_MAIN(TestImportFormats)
#include "tst_import_formats.moc"
