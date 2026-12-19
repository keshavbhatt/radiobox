// Against the real radio-browser servers: run only with RADIOBIRD_NETWORK_TESTS=1. It sends the
// anonymous requests the app sends (discovery, a search, a station by its id, the full list) and
// never counts a play or a vote.

#include "services/catalogue/catalogue.h"
#include "services/catalogue/catalogue_reader.h"
#include "services/catalogue/directory_client.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace radiobird::services::catalogue;

namespace {

// A line of /proc/self/status, in kB.
qint64 status(const QByteArray& field)
{
    QFile file(u"/proc/self/status"_s);
    if (!file.open(QIODevice::ReadOnly)) {
        return -1;
    }
    for (const QByteArray& line : file.readAll().split('\n')) {
        if (line.startsWith(QByteArray(field + ':'))) {
            return line.mid(field.size() + 1).trimmed().split(' ').value(0).toLongLong();
        }
    }
    return -1;
}

} // namespace

class TestCatalogueNetwork : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    StationList m_found;

private Q_SLOTS:
    void initTestCase()
    {
        if (qEnvironmentVariable("RADIOBIRD_NETWORK_TESTS") != u"1"_s) {
            QSKIP("set RADIOBIRD_NETWORK_TESTS=1 to talk to radio-browser.info");
        }
        QCoreApplication::setApplicationName(u"radiobird"_s);
        QCoreApplication::setApplicationVersion(u"0.1.0"_s);
    }

    void init()
    {
        // Qt's HTTP/2 reading a connection the server closed: a request sent over HTTP/2.
        QTest::failOnWarning(QRegularExpression(u"device not open"_s));
    }

    void discoveryAndSearch()
    {
        DirectoryClient client;
        QList<QUrl> servers;
        client.withServers([&servers](const QList<QUrl>& found) { servers = found; });
        QTRY_VERIFY_WITH_TIMEOUT(!servers.isEmpty(), 15000);
        qInfo() << "servers:" << servers << "user agent:" << client.userAgent();

        QSignalSpy received(&client, &DirectoryClient::stationsReceived);
        StationQuery query;
        query.text = u"jazz"_s;
        query.sort = Sort::Popular;
        QElapsedTimer timer;
        timer.start();
        client.search(query, 20);
        QVERIFY(received.wait(20000));
        m_found = received.first().at(1).value<StationList>();
        qInfo("search \"jazz\": %lld stations in %lld ms", static_cast<long long>(m_found.size()),
              static_cast<long long>(timer.elapsed()));
        QVERIFY(!m_found.isEmpty());
        QVERIFY(m_found.first().isValid());
        QCOMPARE(client.reach(), DirectoryClient::Reach::Online);

        const QString uuid = m_found.first().uuid;
        client.stationsByUuid({uuid});
        QVERIFY(received.wait(20000));
        const auto byId = received.last().at(1).value<StationList>();
        QCOMPARE(byId.size(), 1);
        QCOMPARE(byId.first().uuid, uuid);
    }

    void fullRefresh()
    {
        Catalogue catalogue;
        catalogue.setAutoRefresh(false);
        QSignalSpy ready(&catalogue, &Catalogue::ready);
        catalogue.start(m_dir.filePath(u"catalogue.sqlite"_s), m_dir.filePath(u"no.seed"_s));
        QVERIFY(ready.wait(10000));
        const qint64 before = status("VmRSS");
        QSignalSpy finished(&catalogue, &Catalogue::refreshFinished);
        QElapsedTimer timer;
        timer.start();
        catalogue.refreshNow();
        QVERIFY(finished.wait(300000));
        QVERIFY(finished.first().at(0).toBool());
        const int count = catalogue.reader().stationCount();
        qInfo("full refresh: %d stations shown in %lld ms; memory %lld kB before, peak %lld kB; file %lld "
              "bytes",
              count, static_cast<long long>(timer.elapsed()), static_cast<long long>(before),
              static_cast<long long>(status("VmHWM")),
              static_cast<long long>(QFileInfo(m_dir.filePath(u"catalogue.sqlite"_s)).size()));
        QVERIFY(count > 30000);
        QVERIFY(!catalogue.reader()
                     .search([] {
                         StationQuery q;
                         q.text = u"radio"_s;
                         return q;
                     }())
                     .isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestCatalogueNetwork)
#include "tst_catalogue_network.moc"
