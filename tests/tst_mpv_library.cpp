#include "services/player/mpv_library.h"

#include <QRegularExpression>
#include <QTest>

using namespace Qt::StringLiterals;
using radiobird::services::MpvLibrary;

/// The player library is found and answers. Skipped where there is no libmpv.
class TestMpvLibrary : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        if (MpvLibrary::instance() == nullptr) {
            QSKIP(qPrintable(u"libmpv not found: "_s + MpvLibrary::lastError()));
        }
    }

    void opensOnce()
    {
        QCOMPARE(MpvLibrary::instance(), MpvLibrary::instance());
        QVERIFY(MpvLibrary::lastError().isEmpty());
        QVERIFY(!MpvLibrary::instance()->fileName().isEmpty());
    }

    void clientApiMatchesTheHeaders()
    {
        const unsigned long found = MpvLibrary::instance()->api().clientApiVersion();
        QCOMPARE(found >> 16U, static_cast<unsigned long>(MPV_CLIENT_API_VERSION) >> 16U);
    }

    void readsItsVersion()
    {
        const QString version = MpvLibrary::instance()->version();
        qInfo().noquote() << "libmpv" << version << "from" << MpvLibrary::instance()->fileName();
        static const QRegularExpression kVersion(u"^\\d+\\.\\d+(\\.\\d+)?$"_s);
        QVERIFY2(kVersion.match(version).hasMatch(), qPrintable(version));
    }

    void errorStrings()
    {
        const char* text = MpvLibrary::instance()->api().errorString(MPV_ERROR_SUCCESS);
        QVERIFY(text != nullptr);
        QVERIFY(qstrlen(text) > 0);
    }
};

QTEST_GUILESS_MAIN(TestMpvLibrary)
#include "tst_mpv_library.moc"
