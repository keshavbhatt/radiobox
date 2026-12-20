// The library behind Favourites, through the adapter the window uses: folders, pins, order,
// stations added by address and edited, removal and its undo, import, export and backup; and
// the address check against a local server that answers as a radio stream does.

#include "app/adapters/address_checker.h"
#include "app/adapters/catalogue_adapter.h"
#include "app/adapters/convert.h"
#include "app/adapters/library_adapter.h"
#include "app/adapters/recordings_adapter.h"
#include "core/db/connection.h"
#include "services/catalogue/catalogue.h"
#include "core/settings/settings.h"
#include "services/library/history.h"
#include "services/library/library.h"
#include "services/player/recording_file.h"
#include "services/player/recordings_index.h"

#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace radiobox;

namespace model = ui::model;

namespace {

/// Answers every request with `head` and then a little audio, as an Icecast server does.
class FakeStream : public QTcpServer
{
public:
    explicit FakeStream(QByteArray head)
        : m_head(std::move(head))
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket* socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                    socket->readAll();
                    socket->write(m_head + "\r\n" + QByteArray(4096, '\x55'));
                    socket->flush();
                });
            }
        });
        listen(QHostAddress::LocalHost);
    }

    [[nodiscard]] QString address(const QString& path = u"/live"_s) const
    {
        return u"http://127.0.0.1:%1%2"_s.arg(serverPort()).arg(path);
    }

private:
    QByteArray m_head;
};

model::AddressCheck checkOf(app::AddressChecker& checker, const QString& address)
{
    QSignalSpy checked(&checker, &app::AddressChecker::checked);
    checker.check(address);
    if (!checked.wait(5000)) {
        return {};
    }
    return checked.first().first().value<model::AddressCheck>();
}

QStringList names(const model::Stations& stations)
{
    QStringList out;
    for (const model::Station& s : stations) {
        out << s.name;
    }
    return out;
}

} // namespace

class TstUiLibrary : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    std::unique_ptr<services::catalogue::Catalogue> m_catalogue;

    model::Station addOwn(app::LibraryAdapter& adapter, const QString& name, const QString& folder = {})
    {
        return adapter.addStation(model::StationDetails{u"https://%1.example/live"_s.arg(name.toLower()), name,
                                                        folder, u"Jazz"_s, {}, {}});
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        // The bin a deleted recording goes to is the test's own, never the desktop's.
        qputenv("XDG_DATA_HOME", m_dir.filePath(u"data"_s).toUtf8());
        QStandardPaths::setTestModeEnabled(true);
        m_catalogue = std::make_unique<services::catalogue::Catalogue>();
        m_catalogue->directory()->setServers({QUrl(u"http://127.0.0.1:9"_s)});
        m_catalogue->setAutoRefresh(false);
        m_catalogue->setSearchOnline(false);
        m_catalogue->setReportPlays(false);
    }

    void favouritesViewIsKept()
    {
        const QString file = m_dir.filePath(u"view.conf"_s);
        {
            core::Settings settings(file);
            QVERIFY(!settings.favouritesAsList());
            settings.setFavouritesAsList(true);
        }
        core::Settings again(file);
        QVERIFY(again.favouritesAsList());
    }

    void foldersPinsAndOrder()
    {
        services::library::Library library;
        QVERIFY(library.open(m_dir.filePath(u"order.sqlite"_s)));
        app::LibraryAdapter adapter(library, *m_catalogue);
        QSignalSpy folders(&adapter, &model::Library::foldersChanged);

        const QString work = adapter.addFolder(u"Work"_s);
        QVERIFY(!work.isEmpty());
        QVERIFY(folders.count() > 0);
        const model::Station a = addOwn(adapter, u"Alpha"_s);
        const model::Station b = addOwn(adapter, u"Bravo"_s, work);
        const model::Station c = addOwn(adapter, u"Charlie"_s);
        QCOMPARE(adapter.favouriteCount({}), 3);
        QCOMPARE(adapter.favouriteCount(work), 1);
        QCOMPARE(names(adapter.favouritesIn(work)), QStringList{u"Bravo"_s});
        QCOMPARE(adapter.folders().size(), 1);
        QCOMPARE(adapter.folders().first().name, u"Work"_s);
        QCOMPARE(adapter.folders().first().count, 1);

        adapter.moveToFolder(a, work);
        QCOMPARE(adapter.favouriteCount(work), 2);
        adapter.moveToFolder(a, {});
        QCOMPARE(adapter.favouriteCount(work), 1);

        adapter.moveFavourite(c, 0, {});
        QCOMPARE(names(adapter.favourites()).first(), u"Charlie"_s);
        adapter.setPinned(b, true);
        QCOMPARE(names(adapter.favourites()).first(), u"Bravo"_s);
        QVERIFY(adapter.favourites().first().pinned);

        adapter.sortFavourites(model::FavouriteOrder::Name);
        QCOMPARE(names(adapter.favourites()), (QStringList{u"Bravo"_s, u"Alpha"_s, u"Charlie"_s}));
        library.close();
    }

    void editsRemovesAndUndoes()
    {
        services::library::Library library;
        QVERIFY(library.open(m_dir.filePath(u"edit.sqlite"_s)));
        app::LibraryAdapter adapter(library, *m_catalogue);
        const QString morning = adapter.addFolder(u"Morning"_s);
        const model::Station own = addOwn(adapter, u"Delta"_s);
        QVERIFY(own.own);

        adapter.editStation(own, model::StationDetails{u"https://delta.example/new"_s, u"Delta FM"_s, morning,
                                                       u"Blues"_s, {}, {}});
        const model::Station edited = adapter.favouritesIn(morning).value(0);
        QCOMPARE(edited.name, u"Delta FM"_s);
        QCOMPARE(edited.address, u"https://delta.example/new"_s);
        QCOMPARE(edited.folderId, morning);

        adapter.setLoudness(edited, 20);
        QCOMPARE(adapter.favourites().first().loudness, 20);

        const model::Station kept = addOwn(adapter, u"Echo"_s);
        adapter.setFavourite(kept, false);
        QVERIFY(!adapter.isFavourite(kept.id));
        adapter.undoRemove(kept);
        QVERIFY(adapter.isFavourite(kept.id));

        adapter.removeStation(edited);
        QCOMPARE(names(adapter.favourites()), QStringList{u"Echo"_s});
        library.close();
    }

    void exportsAndImports()
    {
        services::library::Library from;
        QVERIFY(from.open(m_dir.filePath(u"from.sqlite"_s)));
        app::LibraryAdapter source(from, *m_catalogue);
        addOwn(source, u"Foxtrot"_s);
        addOwn(source, u"Golf"_s);
        const QString list = m_dir.filePath(u"my-stations.m3u"_s);
        const model::TransferResult saved = source.exportFavourites({}, model::ExportFormat::M3u, list);
        QVERIFY2(saved.ok(), qPrintable(saved.error));
        QCOMPARE(saved.count, 2);
        QVERIFY(QFile::exists(list));
        const QString backup = m_dir.filePath(u"radiobox-backup.json"_s);
        QVERIFY(source.backUp(backup).ok());

        services::library::Library to;
        QVERIFY(to.open(m_dir.filePath(u"to.sqlite"_s)));
        app::LibraryAdapter target(to, *m_catalogue);
        addOwn(target, u"Golf"_s);
        const model::ImportRead read = target.readImport(list);
        QVERIFY2(read.error.isEmpty(), qPrintable(read.error));
        QVERIFY(!read.backup);
        QCOMPARE(read.stations, 2);
        QCOMPARE(read.alreadyThere, 1);
        QCOMPARE(read.folderName, u"my-stations"_s);
        const model::TransferResult imported = target.importRead({}, read.folderName, false);
        QVERIFY(imported.ok());
        QCOMPARE(imported.count, 1);
        QVERIFY(!imported.folderId.isEmpty());
        QCOMPARE(target.favouriteCount(imported.folderId), 1);
        QCOMPARE(target.folders().first().name, u"my-stations"_s);

        const model::ImportRead whole = target.readImport(backup);
        QVERIFY(whole.backup);
        QVERIFY(target.importRead({}, {}, false).ok());
        QCOMPARE(names(target.favourites()), (QStringList{u"Foxtrot"_s, u"Golf"_s}));

        QFile broken(m_dir.filePath(u"broken.opml"_s));
        QVERIFY(broken.open(QIODevice::WriteOnly));
        broken.write("not a list");
        broken.close();
        QVERIFY(!target.readImport(broken.fileName()).error.isEmpty());
        from.close();
        to.close();
    }

    void aChosenPictureIsKeptInTheLibrary()
    {
        services::library::Library library;
        QVERIFY(library.open(m_dir.filePath(u"pictures.sqlite"_s)));
        app::LibraryAdapter adapter(library, *m_catalogue);
        const QString folder = m_dir.filePath(u"library-pictures"_s);
        adapter.setPictureFolder(folder);
        const QString chosen = m_dir.filePath(u"chosen.png"_s);
        QImage image(64, 64, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(chosen));
        const model::Station added = adapter.addStation(
            model::StationDetails{u"https://india.example/live"_s, u"India"_s, {}, {}, chosen, {}});
        const QString kept = added.logoFile;
        QVERIFY2(kept.startsWith(folder + u'/'), qPrintable(kept));
        QVERIFY(QFile::remove(chosen));
        QVERIFY(!QImage(kept).isNull());
        // A backup carries it, and a restore keeps it in the restoring library's folder.
        const QString backup = m_dir.filePath(u"pictures-backup.json"_s);
        QVERIFY(adapter.backUp(backup).ok());
        QFile file(backup);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject pictures = QJsonDocument::fromJson(file.readAll()).object().value(u"pictures"_s).toObject();
        QCOMPARE(pictures.size(), 1);
        library.close();
    }

    void keepsSongsAndStations()
    {
        services::library::Library library;
        QVERIFY(library.open(m_dir.filePath(u"history.sqlite"_s)));
        app::LibraryAdapter adapter(library, *m_catalogue);
        const model::Station own = addOwn(adapter, u"Hotel"_s);
        const qint64 id = app::convert::libraryIdOf(own.id);
        QVERIFY(id != 0);
        const QDateTime now = QDateTime::currentDateTimeUtc();
        const qint64 entry = library.history().startedPlaying(id, now.addSecs(-900));
        library.history().stoppedPlaying(entry, now);
        library.history().addSong(id, own.name, u"Ines Morel"_s, u"Night Tram"_s, now.addSecs(-600));
        library.history().addSong(id, own.name, u"Kaito, Umi"_s, u"Paper \"Lanterns\""_s, now.addSecs(-300));
        library.history().addSong(id, own.name, u"Old"_s, u"Song"_s, now.addDays(-40));

        const QList<model::SongPlay> songs = adapter.songHistory();
        QCOMPARE(songs.size(), 2);
        QCOMPARE(songs.first().song.title, u"Paper \"Lanterns\""_s);
        QCOMPARE(songs.first().station.name, u"Hotel"_s);
        QCOMPARE(adapter.songHistoryCount(), 2);
        QCOMPARE(adapter.songHistory(u"tram"_s).size(), 1);

        const QList<model::StationPlay> stations = adapter.stationHistory();
        QCOMPARE(stations.size(), 1);
        QCOMPARE(stations.first().seconds, 900);
        QCOMPARE(adapter.stationHistoryCount(), 1);

        const QByteArray csv = app::LibraryAdapter::songsText(songs, true);
        QVERIFY(csv.startsWith("Played,Artist,Title,Station\n"));
        QVERIFY(csv.contains(",\"Kaito, Umi\",\"Paper \"\"Lanterns\"\"\",Hotel"));
        QVERIFY(app::LibraryAdapter::songsText(songs, false).contains("Ines Morel - Night Tram  (Hotel)"));
        QVERIFY(adapter.exportSongs(m_dir.filePath(u"songs.txt"_s), false, {}).ok());
        // With a search, the songs it finds: what History shows.
        const model::TransferResult found = adapter.exportSongs(m_dir.filePath(u"tram.txt"_s), false, u"tram"_s);
        QVERIFY(found.ok());
        QCOMPARE(found.count, 1);
        QFile tram(m_dir.filePath(u"tram.txt"_s));
        QVERIFY(tram.open(QIODevice::ReadOnly));
        const QByteArray tramText = tram.readAll();
        QVERIFY(tramText.contains("Night Tram"));
        QVERIFY(!tramText.contains("Lanterns"));

        QSignalSpy changed(&adapter, &model::Library::historyChanged);
        adapter.clearSongHistory();
        QVERIFY(adapter.songHistory().isEmpty());
        adapter.clearStationHistory();
        QVERIFY(adapter.stationHistory().isEmpty());
        QVERIFY(adapter.isFavourite(own.id));
        QVERIFY(changed.count() >= 2);
        library.close();
    }

    void recordingsGoToTheBinAndBack()
    {
        QTemporaryDir music(m_dir.filePath(u"music-XXXXXX"_s));
        const QString path = music.filePath(u"Ines Morel - Night Tram.m4a"_s);
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(2048, 'x'));
        file.close();

        services::RecordingsIndex index(m_dir.filePath(u"recordings.json"_s));
        services::RecordingInfo info;
        info.path = path;
        info.stationName = u"Jazz Cellar"_s;
        info.seconds = 281.4;
        info.bytes = 2048;
        info.finishedAt = QDateTime::currentDateTimeUtc();
        index.add(info);
        core::Settings settings(m_dir.filePath(u"recordings.conf"_s));
        settings.setRecordingFolder(music.path());
        app::RecordingsAdapter recordings(index, settings);
        QCOMPARE(recordings.folder(), music.path());
        QCOMPARE(recordings.recordings().size(), 1);
        QCOMPARE(recordings.recordings().first().seconds, 281);
        QCOMPARE(recordings.totalBytes(), 2048);

        if (!recordings.remove(path)) {
            QSKIP("This system has no bin to move files to");
        }
        QVERIFY(!QFile::exists(path));
        QVERIFY(recordings.recordings().isEmpty());
        QVERIFY(recordings.undoRemove());
        QVERIFY(QFile::exists(path));
        QCOMPARE(recordings.recordings().size(), 1);
    }

    void checksAStream()
    {
        FakeStream stream("HTTP/1.0 200 OK\r\nContent-Type: audio/mpeg\r\nicy-br: 128\r\n"
                          "icy-name: Radio Zindagi Lucknow\r\nicy-genre: Hindi pop\r\n"
                          "ice-audio-info: channels=2;samplerate=44100\r\n");
        app::AddressChecker checker;
        const model::AddressCheck check = checkOf(checker, stream.address());
        QVERIFY(check.plays);
        QCOMPARE(check.codec, u"MP3"_s);
        QCOMPARE(check.bitrate, 128);
        QCOMPARE(check.channels, 2);
        QCOMPARE(check.name, u"Radio Zindagi Lucknow"_s);
        QCOMPARE(check.style, u"Hindi pop"_s);
    }

    void aPageIsNoStream()
    {
        FakeStream page("HTTP/1.0 200 OK\r\nContent-Type: text/html\r\n");
        app::AddressChecker checker;
        QVERIFY(!checkOf(checker, page.address()).plays);

        FakeStream missing("HTTP/1.0 404 Not Found\r\nContent-Type: audio/mpeg\r\n");
        QVERIFY(!checkOf(checker, missing.address()).plays);
    }

    void aSilentServerTimesOut()
    {
        QTcpServer silent;
        QVERIFY(silent.listen(QHostAddress::LocalHost));
        app::AddressChecker checker;
        checker.setTimeout(300);
        const model::AddressCheck check = checkOf(checker, u"http://127.0.0.1:%1/"_s.arg(silent.serverPort()));
        QVERIFY(!check.plays);
        QVERIFY(!check.address.isEmpty());
    }

    void readsAPlaylistFile()
    {
        FakeStream stream("HTTP/1.0 200 OK\r\nContent-Type: audio/aacp\r\nicy-br: 64\r\n");
        QFile pls(m_dir.filePath(u"station.pls"_s));
        QVERIFY(pls.open(QIODevice::WriteOnly));
        pls.write("[playlist]\nFile1=" + stream.address().toUtf8() + "\nTitle1=Somewhere\nNumberOfEntries=1\n");
        pls.close();
        app::AddressChecker checker;
        const model::AddressCheck check = checkOf(checker, pls.fileName());
        QVERIFY(check.plays);
        QCOMPARE(check.codec, u"AAC"_s);
        QCOMPARE(app::AddressChecker::codecOf(u"audio/ogg; codecs=opus"_s), u"Opus"_s);
        QCOMPARE(app::AddressChecker::codecOf(u"application/octet-stream"_s), QString());
    }
};

QTEST_GUILESS_MAIN(TstUiLibrary)
#include "tst_ui_library.moc"
