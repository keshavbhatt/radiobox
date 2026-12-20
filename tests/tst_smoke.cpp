#include "send_to_primary.h"
#include "core/app_paths.h"
#include "core/profile.h"
#include "core/settings/settings.h"
#include "core/single_instance.h"
#include "services/services.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonObject>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace radiobox;

/// The layers below the window start and stop, in a throwaway profile under Qt's test paths.
class TestSmoke : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_sockets;

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"ktechpit"_s);
        QCoreApplication::setApplicationName(core::applicationNameFor(u"radiobox"_s, u"smoke"_s));
        QVERIFY(m_sockets.isValid());
    }

    void cleanupTestCase()
    {
        QDir(core::paths::dataDir()).removeRecursively();
        QDir(core::paths::cacheDir()).removeRecursively();
        QFile::remove(core::paths::settingsFile());
    }

    void pathsAreTheProfilesOwn()
    {
        for (const QString& path :
             {core::paths::dataDir(), core::paths::cacheDir(), core::paths::settingsFile()}) {
            QVERIFY2(path.contains(u"/ktechpit/radiobox-smoke"_s), qPrintable(path));
            QVERIFY2(path.contains(u"qttest"_s), qPrintable(path)); // .qttest, or qttest on Windows
        }
    }

    void coreAndServicesStartAndStop()
    {
        core::Settings settings;
        QCOMPARE(settings.fileName(), core::paths::settingsFile());
        settings.setVolume(42);
        settings.sync();
        QVERIFY(QFile::exists(settings.fileName()));

        {
            services::Services services;
            QVERIFY(!services.isRunning());
            QVERIFY(services.start());
            QVERIFY(services.isRunning());
            QVERIFY(QDir(core::paths::dataDir()).exists());
            QVERIFY(QDir(core::paths::cacheDir()).exists());
            QVERIFY(services.start());
            services.stop();
            QVERIFY(!services.isRunning());
            services.stop();
            QVERIFY(services.start());
        }

        const core::Settings again;
        QCOMPARE(again.volume(), 42);
    }

    void profileNames()
    {
        QVERIFY(core::isValidProfileName(u"scratch"_s));
        QVERIFY(core::isValidProfileName(u"test_2-b"_s));
        QVERIFY(!core::isValidProfileName(QString()));
        QVERIFY(!core::isValidProfileName(u"-x"_s));
        QVERIFY(!core::isValidProfileName(u"../home"_s));
        QVERIFY(!core::isValidProfileName(u"a b"_s));
        QVERIFY(!core::isValidProfileName(QString(65, u'a')));
        QCOMPARE(core::applicationNameFor(u"radiobox"_s, QString()), u"radiobox"_s);
        QCOMPARE(core::applicationNameFor(u"radiobox"_s, u"scratch"_s), u"radiobox-scratch"_s);
        QVERIFY(core::instanceKeyFor(u"radiobox-scratch"_s).contains(u"radiobox-scratch"_s));
    }

    void laterStartsTalkToTheFirst()
    {
        const QString key = m_sockets.filePath(u"radiobox.instance"_s);
        core::SingleInstance first(key);
        QVERIFY(first.isPrimary());
        QVERIFY(!first.isSecondary());
        QSignalSpy received(&first, &core::SingleInstance::commandReceived);

        const core::SingleInstance second(key);
        QVERIFY(second.isSecondary());
        QVERIFY(!second.isPrimary());
        QVERIFY(sendFromASecondStart(second, QJsonObject{{u"command"_s, u"activate"_s}}));
        QTRY_COMPARE(received.count(), 1);
        QCOMPARE(received.first().first().toJsonObject().value(u"command"_s).toString(), u"activate"_s);

        // A line that is not a JSON object is dropped; the next one still arrives.
        QLocalSocket raw;
        raw.connectToServer(key);
        QVERIFY(raw.waitForConnected(2000));
        raw.write("not json\n[1,2]\n{\"command\":\"play\",\"url\":\"https://example.org/a\"}\n");
        // Not waited for here: on Windows the line leaves only as the first start reads it.
        QTRY_COMPARE(received.count(), 2);
        QCOMPARE(received.last().first().toJsonObject().value(u"command"_s).toString(), u"play"_s);
        raw.disconnectFromServer();
    }

    void firstStartAgainAfterTheFirstEnds()
    {
        const QString key = m_sockets.filePath(u"again.instance"_s);
        {
            const core::SingleInstance first(key);
            QVERIFY(first.isPrimary());
        }
        const core::SingleInstance next(key);
        QVERIFY(next.isPrimary());
    }
};

QTEST_GUILESS_MAIN(TestSmoke)
#include "tst_smoke.moc"
