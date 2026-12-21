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
#include <QPainter>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <memory>

using namespace Qt::StringLiterals;
using namespace radiobox;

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

/// A logo of `side` px: a mark in `ink` in its middle, on a see-through ground or on `ground`.
QImage logoImage(const QColor& ink, const QColor& ground = Qt::transparent, int side = 96)
{
    QImage image(side, side, QImage::Format_ARGB32);
    image.fill(ground);
    QPainter painter(&image);
    painter.fillRect(QRect(side / 4, side / 3, side / 2, side / 3), ink);
    return image;
}

/// The art of a station whose logo is the file `file`, grabbed.
QImage artOf(const QString& file, int side = 64)
{
    ui::model::Station station;
    station.id = file;
    station.name = u"Logo"_s;
    station.logoFile = file;
    ui::StationArt art(side);
    art.resize(art.sizeHint());
    // The station's tile, shown until the file is read: the logo is in once the art differs.
    // (Its initials alone can make the centre differ from the edge, with a system's fonts.)
    ui::model::Station bare = station;
    bare.logoFile.clear();
    art.setStation(bare);
    const QImage tile = art.grab().toImage();
    art.setStation(station);
    art.grab();
    // The file is read away from the window's thread.
    QImage shot;
    for (int i = 0; i < 250; ++i) {
        QTest::qWait(20);
        shot = art.grab().toImage();
        if (shot != tile) {
            break;
        }
    }
    return shot;
}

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

    // A logo's edge is read once from its pixels: a white or black mark cut out, or a square
    // whose own ground is white or black.
    void aLogosEdgeIsReadFromItsPixels()
    {
        const ui::LogoEdge whiteCut = ui::logoEdgeOf(logoImage(Qt::white));
        QVERIFY(whiteCut.cutOut);
        QCOMPARE(whiteCut.light, 100);
        QCOMPARE(whiteCut.dark, 0);
        const ui::LogoEdge blackCut = ui::logoEdgeOf(logoImage(Qt::black));
        QVERIFY(blackCut.cutOut);
        QCOMPARE(blackCut.dark, 100);
        const ui::LogoEdge whiteSquare = ui::logoEdgeOf(logoImage(Qt::red, Qt::white));
        QVERIFY(!whiteSquare.cutOut);
        QCOMPARE(whiteSquare.light, 100);
        const ui::LogoEdge colour = ui::logoEdgeOf(logoImage(Qt::white, QColor(0x1d, 0x6f, 0xb8)));
        QVERIFY(!colour.cutOut);
        QCOMPARE(colour.light, 0);
        QCOMPARE(colour.dark, 0);
        QCOMPARE(ui::LogoEdge::fromText(whiteCut.toText()), whiteCut);
        QCOMPARE(ui::LogoEdge::fromText(blackCut.toText()), blackCut);
        QVERIFY(!ui::LogoEdge::fromText(u"cut 80 80"_s).has_value());
        QVERIFY(!ui::LogoEdge::fromText(u"<b>"_s).has_value());

        using ui::LogoBacking;
        QCOMPARE(ui::logoBacking(whiteCut, false), LogoBacking::Plate);
        QCOMPARE(ui::logoBacking(whiteCut, true), LogoBacking::Ground);
        QCOMPARE(ui::logoBacking(blackCut, true), LogoBacking::Plate);
        QCOMPARE(ui::logoBacking(blackCut, false), LogoBacking::Ground);
        QCOMPARE(ui::logoBacking(whiteSquare, false), LogoBacking::Hairline);
        QCOMPARE(ui::logoBacking(whiteSquare, true), LogoBacking::Ground);
        QCOMPARE(ui::logoBacking(ui::logoEdgeOf(logoImage(Qt::red, Qt::black)), true), LogoBacking::Hairline);
        QCOMPARE(ui::logoBacking(colour, false), LogoBacking::Ground);
        QCOMPARE(ui::logoBacking(colour, true), LogoBacking::Ground);
    }

    // A white logo shows in the light theme and a black one in the dark: each on a plate of the
    // other theme's ground, and a logo whose own white ground meets the light ground gets a
    // hairline. Every mark stays readable against what is round it.
    void whiteAndBlackLogosShowInBothThemes()
    {
        const QString white = m_dir.filePath(u"white-cut.png"_s);
        const QString black = m_dir.filePath(u"black-cut.png"_s);
        const QString square = m_dir.filePath(u"white-square.png"_s);
        QVERIFY(logoImage(Qt::white).save(white));
        QVERIFY(logoImage(Qt::black).save(black));
        QVERIFY(logoImage(Qt::red, Qt::white).save(square));
        const auto contrastAtCentre = [](const QImage& shot) {
            return tk::ui::contrast(shot.pixelColor(shot.width() / 2, shot.height() / 2),
                                    shot.pixelColor(shot.width() / 2, shot.height() / 8));
        };
        for (const tk::ui::Theme theme : {tk::ui::Theme::Light, tk::ui::Theme::Dark}) {
            tk::ui::setTheme(theme);
            const bool dark = theme == tk::ui::Theme::Dark;
            const QColor ground = tk::ui::tokens().panel;
            for (const QString& file : {white, black}) {
                const QImage shot = artOf(file);
                const QColor round = shot.pixelColor(shot.width() / 2, shot.height() / 8);
                const bool plate = (file == white) != dark;
                QVERIFY2(plate ? round != ground : round == ground, qPrintable(file + round.name()));
                QVERIFY2(contrastAtCentre(shot) >= 3.0,
                         qPrintable(file + u" in "_s + (dark ? u"dark"_s : u"light"_s)));
            }
            // The hairline: at the tile's edge, in the border's colour where the logo is white.
            const QImage shot = artOf(square);
            const QColor edge = shot.pixelColor(shot.width() / 2, 0);
            if (dark) {
                QCOMPARE(edge, QColor(Qt::white));
            } else {
                QCOMPARE(edge, tk::ui::tokens().border);
            }
        }
        tk::ui::setTheme(tk::ui::Theme::Dark);
    }

    // A logo with fewer pixels than its tile shows is drawn sharp in the middle, on a light in its
    // own colours (the station's, for a grey one), never stretched to a blur.
    void aSmallLogoIsDrawnSharpOnItsColours()
    {
        QCOMPARE(ui::framedLogoSide(QSize(96, 96), 64), 0);
        QCOMPARE(ui::framedLogoSide(QSize(48, 48), 64), 0);
        QCOMPARE(ui::framedLogoSide(QSize(32, 32), 64), 0);
        QCOMPARE(ui::framedLogoSide(QSize(31, 31), 64), 32);
        // The owner's station on Now playing at 125%: a 192 px logo fills the 375 px picture; one
        // of 150 is drawn in the middle, at half the picture, never below its own size.
        QCOMPARE(ui::framedLogoSide(QSize(192, 192), 375), 0);
        QCOMPARE(ui::framedLogoSide(QSize(150, 150), 375), 187);
        QCOMPARE(ui::framedLogoSide(QSize(64, 32), 240), 120);
        QCOMPARE(ui::framedLogoSide(QSize(48, 48), 240), 96);
        QCOMPARE(ui::framedLogoSide(QSize(200, 200), 240), 0);

        QImage orange(32, 32, QImage::Format_RGB32);
        orange.fill(Qt::white);
        QPainter(&orange).fillRect(QRect(8, 8, 16, 16), QColor::fromHsv(25, 230, 255));
        const ui::LogoColours colours = ui::logoColoursOf(orange);
        QVERIFY(colours.colourful);
        QVERIFY2(std::abs(colours.hue - 25) <= 8, qPrintable(QString::number(colours.hue)));
        QImage grey(32, 32, QImage::Format_RGB32);
        grey.fill(Qt::lightGray);
        QPainter(&grey).fillRect(QRect(8, 8, 16, 16), Qt::darkGray);
        QVERIFY(!ui::logoColoursOf(grey).colourful);

        const QString small = m_dir.filePath(u"small-orange.png"_s);
        const QString greySmall = m_dir.filePath(u"small-grey.png"_s);
        QVERIFY(orange.save(small));
        QVERIFY(grey.save(greySmall));
        for (const tk::ui::Theme theme : {tk::ui::Theme::Light, tk::ui::Theme::Dark}) {
            tk::ui::setTheme(theme);
            const QImage shot = artOf(small, 120);
            // The logo whole and sharp in the middle: its white ground round its orange mark.
            const QColor middle = shot.pixelColor(shot.width() / 2, shot.height() / 2);
            QVERIFY2(std::abs(middle.hsvHue() - 25) <= 4 && middle.hsvSaturation() > 200, qPrintable(middle.name()));
            QCOMPARE(shot.pixelColor((shot.width() / 2) - 28, shot.height() / 2), QColor(Qt::white));
            // Round it, a light in the logo's colour, not white and not the page's ground.
            const QColor round = shot.pixelColor(shot.width() / 10, shot.height() / 2);
            QVERIFY2(round != QColor(Qt::white) && round != tk::ui::tokens().panel, qPrintable(round.name()));
            QVERIFY2(round.hsvSaturation() > 60 && std::abs(round.hsvHue() - 25) <= 20, qPrintable(round.name()));
            // A grey logo is shown on the station's own colours.
            const QImage greyShot = artOf(greySmall, 120);
            const QColor greyRound = greyShot.pixelColor(greyShot.width() / 10, greyShot.height() / 2);
            QVERIFY2(greyRound.hsvSaturation() > 60, qPrintable(greyRound.name()));
        }
        tk::ui::setTheme(tk::ui::Theme::Dark);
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
        // Kept with how its edge meets the tile, worked out once.
        const QImage keptRed(fetched.last().value(1).toString());
        QCOMPARE(ui::LogoEdge::fromText(keptRed.text(ui::kLogoEdgeKey.toString())), ui::logoEdgeOf(red));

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
