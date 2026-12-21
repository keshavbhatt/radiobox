#include "core/settings/settings.h"
#include "core/settings/settings_keys.h"

#include <QJsonObject>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <memory>

using namespace Qt::StringLiterals;
using radiobox::core::Settings;
namespace keys = radiobox::core::keys;

class TestSettings : public QObject
{
    Q_OBJECT

private:
    [[nodiscard]] QString file() const { return m_dir.filePath(u"radiobox.conf"_s); }
    [[nodiscard]] std::unique_ptr<Settings> open() const { return std::make_unique<Settings>(file()); }

    QTemporaryDir m_dir;

private Q_SLOTS:
    void init()
    {
        QVERIFY(m_dir.isValid());
        QFile::remove(file());
    }

    void everyKeyHasOneDefault()
    {
        for (const QStringView key : keys::kAll) {
            QVERIFY2(Settings::defaultValue(key).isValid(), qPrintable(key.toString()));
            QCOMPARE(std::count(keys::kAll.begin(), keys::kAll.end(), key), 1);
        }
        QVERIFY(!Settings::defaultValue(u"no/such/key").isValid());
    }

    void defaultsWithoutAFile()
    {
        const auto settings = open();
        // Dark at first (owner, 2026-12-21).
        QCOMPARE(settings->theme(), Settings::Theme::Dark);
        QCOMPARE(settings->volume(), 80);
        QVERIFY(settings->showOtherApps());
        QVERIFY(settings->whatsNewSeen().isEmpty());
    }

    void valuesSurviveARestart()
    {
        {
            const auto settings = open();
            settings->setTheme(Settings::Theme::Light);
            settings->setVolume(35);
            settings->setShowOtherApps(false);
            settings->setWhatsNewSeen(u"0.1.0"_s);
            settings->sync();
        }
        const auto settings = open();
        QCOMPARE(settings->theme(), Settings::Theme::Light);
        QCOMPARE(settings->volume(), 35);
        QVERIFY(!settings->showOtherApps());
        QCOMPARE(settings->whatsNewSeen(), u"0.1.0"_s);
    }

    void windowGeometryComesBackWhole()
    {
        QByteArray geometry(64, '\0');
        for (int i = 0; i < geometry.size(); ++i) {
            geometry[i] = static_cast<char>(i * 7);
        }
        {
            const auto settings = open();
            QVERIFY(settings->windowGeometry().isEmpty());
            settings->setWindowGeometry(geometry);
            settings->sync();
        }
        const auto settings = open();
        QCOMPARE(settings->windowGeometry(), geometry);
        // Kept in the copy of the settings, but another computer's screen is not this one's.
        const QJsonObject copy = settings->exported();
        QVERIFY(copy.contains(keys::kWindowGeometry.toString()));
        QFile::remove(file());
        const auto fresh = open();
        fresh->imported(copy);
        QVERIFY(fresh->windowGeometry().isEmpty());
    }

    void fileIsReadable()
    {
        {
            const auto settings = open();
            settings->setTheme(Settings::Theme::Light);
            settings->sync();
        }
        const QSettings raw(file(), QSettings::IniFormat);
        QCOMPARE(raw.value(keys::kTheme).toString(), u"light"_s);
    }

    void volumeIsClamped()
    {
        const auto settings = open();
        settings->setVolume(250);
        QCOMPARE(settings->volume(), Settings::kMaxVolume);
        settings->setVolume(-4);
        QCOMPARE(settings->volume(), Settings::kMinVolume);
    }

    void badStoredValuesFallBack()
    {
        {
            QSettings raw(file(), QSettings::IniFormat);
            raw.setValue(keys::kTheme, u"purple"_s);
            raw.setValue(keys::kVolume, u"loud"_s);
        }
        const auto settings = open();
        QCOMPARE(settings->theme(), Settings::Theme::Dark);
        QCOMPARE(settings->volume(), 80);
    }

    void signalsOnlyOnChange()
    {
        const auto settings = open();
        QSignalSpy volume(settings.get(), &Settings::volumeChanged);
        QSignalSpy theme(settings.get(), &Settings::themeChanged);
        QSignalSpy otherApps(settings.get(), &Settings::showOtherAppsChanged);

        settings->setVolume(80);
        settings->setTheme(Settings::Theme::Dark);
        settings->setShowOtherApps(true);
        QCOMPARE(volume.count(), 0);
        QCOMPARE(theme.count(), 0);
        QCOMPARE(otherApps.count(), 0);

        settings->setVolume(50);
        settings->setVolume(50);
        settings->setTheme(Settings::Theme::System);
        settings->setShowOtherApps(false);
        QCOMPARE(volume.count(), 1);
        QCOMPARE(volume.first().first().toInt(), 50);
        QCOMPARE(theme.count(), 1);
        QCOMPARE(theme.first().first().value<Settings::Theme>(), Settings::Theme::System);
        QCOMPARE(otherApps.count(), 1);
    }
};

QTEST_GUILESS_MAIN(TestSettings)
#include "tst_settings.moc"
