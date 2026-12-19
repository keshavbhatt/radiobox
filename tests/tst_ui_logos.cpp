// Stations' logos: fetched a few at a time, the ones in sight only, stopped when they scroll away,
// kept on disk, and a logo that cannot be had not asked for again.

#include "app/adapters/logo_fetcher.h"
#include "catalogue_fake_directory.h"
#include "tk/ui/style.h"
#include "ui/look.h"
#include "ui/model/sources.h"
#include "ui/pages/page.h"
#include "ui/parts/recycle_list.h"
#include "ui/parts/rows.h"
#include "ui/parts/station_art.h"

#include <QBuffer>
#include <QFile>
#include <QImage>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

using namespace Qt::StringLiterals;
using namespace radiobird;

namespace {

constexpr int kStations = 500;
constexpr int kAtOnce = 4;

QString addressOf(int index)
{
    return u"https://logo.example/%1.png"_s.arg(index);
}

/// Logos that answer only when told to, and remember what was asked.
class HeldLogos : public ui::model::Logos
{
public:
    using Logos::Logos;

    void fetch(const QString& address) override
    {
        asked << address;
        open << address;
        most = std::max(most, static_cast<int>(open.size()));
    }
    void cancel(const QString& address) override
    {
        cancelled << address;
        open.removeAll(address);
    }
    void answer(const QString& address, const QString& file)
    {
        open.removeAll(address);
        if (file.isEmpty()) {
            Q_EMIT failed(address);
        } else {
            Q_EMIT fetched(address, file);
        }
    }

    QStringList asked;
    QStringList open;
    QStringList cancelled;
    int most = 0;
};

/// A page to hold a list of rows.
class ListPage : public ui::Page
{
public:
    using Page::body;
    using Page::Page;
};

/// The station index whose logo an address is.
int indexOf(const QString& address)
{
    return address.section(u'/', -1).section(u'.', 0, 0).toInt();
}

} // namespace

class TstUiLogos : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;

private Q_SLOTS:
    void initTestCase()
    {
        tk::ui::init(*qApp, ui::lookConfig());
        tk::ui::setAnimationsOff(true);
        QVERIFY(m_dir.isValid());
    }

    void aFewAtATimeAndOnlyThoseInSight()
    {
        HeldLogos logos;
        ui::setLogos(&logos);
        ListPage page(u"Logos"_s);
        auto* list = new ui::RecycleList(
            [](int /*kind*/, QWidget* parent) { return new ui::StationRow({}, parent); },
            [](QWidget* row, int index) {
                ui::model::Station s;
                s.id = QString::number(index);
                s.name = u"Station %1"_s.arg(index);
                s.logoAddress = addressOf(index);
                static_cast<ui::StationRow*>(row)->setStation(s);
            },
            page.widget());
        page.body()->addWidget(list);
        list->setCount(kStations);
        page.resize(1000, 700);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));

        // The first rows ask; no more than a few are fetched at once.
        QTRY_COMPARE(logos.open.size(), kAtOnce);
        QTest::qWait(50);
        QCOMPARE(logos.most, kAtOnce);
        const QMap<int, QWidget*> inSight = list->rowsInSight();
        const int firstInSight = inSight.keys().value(0);
        const auto outOfSight = std::ranges::count_if(
            logos.asked, [&inSight](const QString& address) { return !inSight.contains(indexOf(address)); });
        QCOMPARE(outOfSight, 0);

        // Far down, the fetches for rows gone from sight stop, and those in sight start.
        page.verticalScrollBar()->setValue(page.verticalScrollBar()->maximum() / 2);
        QTRY_VERIFY(logos.cancelled.size() == kAtOnce);
        QTRY_VERIFY(logos.open.size() == kAtOnce &&
                    std::ranges::all_of(logos.open, [list](const QString& address) {
                        return list->rowsInSight().contains(indexOf(address));
                    }));
        QVERIFY(std::ranges::all_of(logos.open, [firstInSight](const QString& address) {
            return indexOf(address) > firstInSight + 50;
        }));

        // A logo that arrives is painted; one that cannot be had is not asked for again.
        QImage red(64, 64, QImage::Format_RGB32);
        red.fill(Qt::red);
        const QString file = m_dir.filePath(u"red.png"_s);
        QVERIFY(red.save(file));
        const QString shown = logos.open.constFirst();
        const QString none = logos.open.constLast();
        logos.answer(shown, file);
        logos.answer(none, {});
        auto* row = qobject_cast<ui::StationRow*>(list->row(indexOf(shown)));
        QVERIFY(row != nullptr);
        auto* art = row->findChild<ui::StationArt*>();
        QVERIFY(art != nullptr);
        QTRY_VERIFY(art->grab().toImage().pixelColor(art->width() / 2, art->height() / 2) == QColor(Qt::red));
        const auto askedBefore = logos.asked.count(none);
        list->refill();
        QTest::qWait(50);
        QCOMPARE(logos.asked.count(none), askedBefore);
        ui::setLogos(nullptr);
    }

    // A server that does not answer stops holding its place after a moment: the logos after it
    // are fetched beside it, not after its time runs out. A few more, never many.
    void aSlowServerDoesNotHoldTheOthers()
    {
        HeldLogos logos;
        ui::setLogos(&logos);
        ListPage page(u"Logos"_s);
        auto* list = new ui::RecycleList(
            [](int /*kind*/, QWidget* parent) { return new ui::StationRow({}, parent); },
            [](QWidget* row, int index) {
                ui::model::Station s;
                s.id = QString::number(index);
                s.name = u"Station %1"_s.arg(index);
                s.logoAddress = addressOf(index);
                static_cast<ui::StationRow*>(row)->setStation(s);
            },
            page.widget());
        page.body()->addWidget(list);
        list->setCount(kStations);
        page.resize(1000, 700);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        QTRY_COMPARE(logos.open.size(), kAtOnce);
        const QStringList first = logos.open;
        // None answers: within two seconds the next few have started too.
        QTRY_VERIFY_WITH_TIMEOUT(logos.open.size() >= kAtOnce * 2, 2500);
        QVERIFY(logos.open.size() <= 16);
        for (const QString& address : first) {
            QVERIFY(logos.open.contains(address));
        }
        // The slow one answers at last and is painted like any other.
        QImage blue(64, 64, QImage::Format_RGB32);
        blue.fill(Qt::blue);
        const QString file = m_dir.filePath(u"blue.png"_s);
        QVERIFY(blue.save(file));
        logos.answer(first.constFirst(), file);
        auto* row = qobject_cast<ui::StationRow*>(list->row(indexOf(first.constFirst())));
        QVERIFY(row != nullptr);
        auto* art = row->findChild<ui::StationArt*>();
        QTRY_VERIFY(art->grab().toImage().pixelColor(art->width() / 2, art->height() / 2) == QColor(Qt::blue));
        ui::setLogos(nullptr);
    }

    void keptOnDiskAndNotAskedAgain()
    {
        app::LogoFetcher fetcher(m_dir.filePath(u"logos"_s));
        QSignalSpy fetched(&fetcher, &ui::model::Logos::fetched);
        QSignalSpy failed(&fetcher, &ui::model::Logos::failed);

        // Only http and https.
        fetcher.fetch(u"file:///etc/hostname"_s);
        QTRY_COMPARE(failed.size(), 1);

        // A kept logo answers from the folder.
        const QString kept = u"https://logo.example/kept.png"_s;
        QTRY_VERIFY(QFileInfo::exists(m_dir.filePath(u"logos"_s)));
        QImage blue(64, 64, QImage::Format_RGB32);
        blue.fill(Qt::blue);
        QVERIFY(blue.save(fetcher.fileOf(kept)));
        fetcher.fetch(kept);
        QTRY_COMPARE(fetched.size(), 1);
        QCOMPARE(fetched.constFirst().value(1).toString(), fetcher.fileOf(kept));

        // One known not to be had is not fetched again for a while.
        const QString gone = u"https://logo.example/gone.png"_s;
        QFile mark(QString(fetcher.fileOf(gone)).replace(u".png"_s, u".none"_s));
        QVERIFY(mark.open(QIODevice::WriteOnly));
        mark.close();
        fetcher.fetch(gone);
        QTRY_COMPARE(failed.size(), 2);

        // Fetched: the station's server learns nothing of the listener's languages.
        QImage red(64, 64, QImage::Format_RGB32);
        red.fill(Qt::red);
        QByteArray png;
        QBuffer buffer(&png);
        QVERIFY(buffer.open(QIODevice::WriteOnly) && red.save(&buffer, "PNG"));
        QList<testdata::FakeRequest> asked;
        testdata::FakeDirectory server([&asked, &png](const testdata::FakeRequest& request) {
            asked << request;
            testdata::FakeReply reply;
            reply.body = png;
            return reply;
        });
        fetcher.fetch(server.url().toString() + u"/logo.png"_s);
        QTRY_COMPARE_WITH_TIMEOUT(fetched.size(), 2, 5000);
        QCOMPARE(asked.size(), 1);
        QCOMPARE(asked.first().acceptLanguage, QByteArray("en"));

        // The formats logos come in are read whatever the address says; anything else from the
        // network is no picture, and no reader is tried on it.
        QByteArray jpeg;
        QBuffer jpegBuffer(&jpeg);
        QVERIFY(jpegBuffer.open(QIODevice::WriteOnly) && red.save(&jpegBuffer, "JPEG"));
        png = jpeg;
        fetcher.fetch(server.url().toString() + u"/logo-jpeg.png"_s);
        QTRY_COMPARE_WITH_TIMEOUT(fetched.size(), 3, 5000);
        png = QByteArray("%PDF-1.7\n") + QByteArray(4096, 'x');
        const QString pdf = server.url().toString() + u"/logo.pdf"_s;
        fetcher.fetch(pdf);
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 3, 5000);
        QCOMPARE(fetched.size(), 3);
        QVERIFY(QFile::exists(QString(fetcher.fileOf(pdf)).replace(u".png"_s, u".none"_s)));
        QCOMPARE(app::logoFormat(jpeg), QByteArray("jpeg"));
        QCOMPARE(app::logoFormat(QByteArray("  <?xml version=\"1.0\"?>\n<svg xmlns=\"http://www.w3.org/2000/svg\"/>")),
                 QByteArray("svg"));
        QCOMPARE(app::logoFormat(QByteArray("<html><body>Not found</body></html>")), QByteArray());
    }
};

QTEST_MAIN(TstUiLogos)
#include "tst_ui_logos.moc"
