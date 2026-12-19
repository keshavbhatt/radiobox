#include "core/settings/settings.h"
#include "services/player/equalizer.h"
#include "services/player/sound_chain.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace radiobird;
using namespace radiobird::services;

/// The equalizer's presets and stored form, the filter text mpv gets, and loudness levelling.
class TestPlayerSound : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void startsFlatAndOff()
    {
        const Equalizer eq;
        QVERIFY(!eq.isEnabled());
        QCOMPARE(eq.preset(), u"Flat"_s);
        for (const double db : eq.gains()) {
            QCOMPARE(db, 0.0);
        }
        QCOMPARE(Equalizer::builtInPresetNames(),
                 (QStringList{u"Flat"_s, u"Bass boost"_s, u"Treble boost"_s, u"Vocal"_s, u"Rock"_s, u"Jazz"_s,
                              u"Classical"_s, u"Pop"_s, u"Electronic"_s}));
    }

    void presetsAndHandSetBands()
    {
        Equalizer eq;
        QSignalSpy preset(&eq, &Equalizer::presetChanged);
        QSignalSpy gains(&eq, &Equalizer::gainsChanged);
        QVERIFY(eq.applyPreset(u"Jazz"_s));
        QCOMPARE(eq.preset(), u"Jazz"_s);
        QCOMPARE(eq.gain(0), 3.0);
        QCOMPARE(gains.count(), 1);
        QVERIFY(!eq.applyPreset(u"No such sound"_s));

        QSignalSpy band(&eq, &Equalizer::gainChanged);
        eq.setGain(4, 20.0);
        QCOMPARE(eq.gain(4), Equalizer::kMaxGainDb);
        QCOMPARE(band.count(), 1);
        QCOMPARE(eq.preset(), QString());
        eq.setGain(3, 1.26);
        QCOMPARE(eq.gain(3), 1.5);
        eq.setGain(-1, 3.0);
        eq.setGain(Equalizer::kBandCount, 3.0);
        QCOMPARE(band.count(), 2);

        eq.reset();
        QCOMPARE(eq.preset(), u"Flat"_s);
        QCOMPARE(eq.gain(4), 0.0);
        QCOMPARE(preset.count(), 3);
    }

    void userPresets()
    {
        Equalizer eq;
        eq.setGain(0, 5.0);
        QVERIFY(!eq.savePreset(u"jazz"_s));
        QVERIFY(!eq.savePreset(u"   "_s));
        QVERIFY(eq.savePreset(u"  Late   night "_s));
        QCOMPARE(eq.preset(), u"Late night"_s);
        QCOMPARE(eq.presetNames().last(), u"Late night"_s);
        eq.reset();
        QVERIFY(eq.applyPreset(u"Late night"_s));
        QCOMPARE(eq.gain(0), 5.0);
        QVERIFY(eq.removePreset(u"Late night"_s));
        QCOMPARE(eq.preset(), QString());
        QVERIFY(!eq.removePreset(u"Late night"_s));
    }

    void jsonRoundTrip()
    {
        Equalizer eq;
        eq.applyPreset(u"Rock"_s);
        eq.setGain(9, -3.5);
        eq.savePreset(u"Mine"_s);
        eq.applyPreset(u"Bass boost"_s);
        eq.savePreset(u"Second"_s);
        eq.setEnabled(true);
        const QByteArray json = eq.toJson();

        const QJsonObject root = QJsonDocument::fromJson(json).object();
        QCOMPARE(root.value(u"version").toInt(), 1);
        QCOMPARE(root.value(u"preset").toString(), u"Second"_s);
        QCOMPARE(root.value(u"bands").toArray().size(), 10);

        Equalizer copy;
        QSignalSpy changed(&copy, &Equalizer::changed);
        QVERIFY(copy.fromJson(json));
        QVERIFY(changed.count() > 0);
        QCOMPARE(copy.toJson(), json);
        QVERIFY(copy.isEnabled());
        QCOMPARE(copy.presetNames().mid(9), (QStringList{u"Mine"_s, u"Second"_s}));
        QVERIFY(copy.applyPreset(u"Mine"_s));
        QCOMPARE(copy.gain(9), -3.5);
        const QByteArray mine = copy.toJson();

        // Broken or foreign text changes nothing; odd values are cleaned.
        QVERIFY(!copy.fromJson("not json"));
        QVERIFY(!copy.fromJson("[1,2]"));
        QVERIFY(!copy.fromJson(R"({"bands":[1,2,3]})"));
        QCOMPARE(copy.toJson(), mine);
        QVERIFY(copy.fromJson(R"({"bands":[99,-99,0,0,0,0,0,0,0,0],"preset":"Gone","future":1,)"
                              R"("userPresets":[{"name":"Rock","bands":[0,0,0,0,0,0,0,0,0,0]}]})"));
        QCOMPARE(copy.gain(0), 12.0);
        QCOMPARE(copy.gain(1), -12.0);
        QCOMPARE(copy.preset(), QString());
        QCOMPARE(copy.presetNames().size(), 9);
        QVERIFY(!copy.isEnabled());
    }

    void storedThroughSettings()
    {
        QTemporaryDir dir;
        core::Settings settings(dir.filePath(u"radiobird.conf"_s));
        QVERIFY(settings.equalizer().isEmpty());
        Equalizer eq;
        eq.applyPreset(u"Vocal"_s);
        eq.setEnabled(true);
        settings.setEqualizer(eq.toJson());
        settings.sync();

        const core::Settings again(dir.filePath(u"radiobird.conf"_s));
        Equalizer loaded;
        QVERIFY(loaded.fromJson(again.equalizer()));
        QCOMPARE(loaded.preset(), u"Vocal"_s);
        QVERIFY(loaded.isEnabled());
    }

    void filterChain()
    {
        Equalizer::Gains gains{};
        gains.at(0) = 3.0;
        gains.at(9) = -2.5;
        QCOMPARE(SoundChain::filterChain(false, gains, false), QString());
        QCOMPARE(SoundChain::filterChain(false, gains, true), u"@rbmeter:lavfi=[ebur128=metadata=1:peak=none]"_s);
        const QString eq = SoundChain::filterChain(true, gains, false, 44100);
        QVERIFY(eq.startsWith(u"@rbeq:lavfi=[equalizer@rbeq0=f=32:t=o:w=1:g=3.0,"_s));
        QVERIFY(eq.endsWith(u"equalizer@rbeq9=f=16000:t=o:w=1:g=-2.5]"_s));
        QCOMPARE(eq.count(u"equalizer@"_s), 10);
        // Bands the sample rate cannot carry are left out: FFmpeg refuses them.
        QCOMPARE(SoundChain::filterChain(true, gains, false, 32000).count(u"equalizer@"_s), 9);
        const QString low = SoundChain::filterChain(true, gains, false, 22050);
        QCOMPARE(low.count(u"equalizer@"_s), 9);
        QVERIFY(low.endsWith(u"equalizer@rbeq8=f=8000:t=o:w=1:g=0.0]"_s));
        // Not known yet: only what 16 kHz carries.
        QCOMPARE(SoundChain::filterChain(true, gains, false).count(u"equalizer@"_s), 8);
        QVERIFY(SoundChain::bandFits(9, 48000));
        QVERIFY(!SoundChain::bandFits(9, 0));
        // The meter hears the station before the equalizer.
        QVERIFY(SoundChain::filterChain(true, gains, true).startsWith(u"@rbmeter"_s));
    }

    void levelling()
    {
        LoudnessLeveller leveller;
        leveller.start();
        QCOMPARE(leveller.gainDb(), 0.0);
        // Not trusted before it settles, nor for silence.
        QCOMPARE(leveller.update(-8.0, 1.0, 1.0), 0.0);
        QCOMPARE(leveller.update(-120.0, 10.0, 1.0), 0.0);
        // A loud station (-8 LUFS) comes down to -16, at 2 dB a second.
        QCOMPARE(leveller.update(-8.0, 4.0, 0.5), -1.0);
        double gain = 0.0;
        for (int i = 0; i < 20; ++i) {
            gain = leveller.update(-8.0, 5.0 + i, 1.0);
        }
        QCOMPARE(gain, -8.0);
        QCOMPARE(leveller.measuredLufs(), -8.0);
        // A very quiet one is raised at most 8 dB; a very loud one lowered at most 12.
        QCOMPARE(LoudnessLeveller::gainFor(-40.0), LoudnessLeveller::kMaxGainDb);
        QCOMPARE(LoudnessLeveller::gainFor(5.0), LoudnessLeveller::kMinGainDb);
        // A station measured before starts at its gain at once.
        leveller.start(-12.0);
        QCOMPARE(leveller.gainDb(), -4.0);
        QVERIFY(std::isnan(leveller.measuredLufs()));
    }
};

QTEST_GUILESS_MAIN(TestPlayerSound)
#include "tst_player_sound.moc"
