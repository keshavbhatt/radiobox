#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <array>

namespace radiobird::services {

/// The ten-band equalizer as the listener sets it: gains, the chosen preset, the presets of
/// their own, and the on/off switch. It holds no player: SoundChain applies it to one.
///
/// Stored as one JSON object (Settings::equalizer(); a backup may carry it as an opaque blob):
///
///     {
///       "version": 1,
///       "enabled": true,
///       "preset": "Jazz",
///       "bands": [3, 4, 2, 0, -1, 0, 1, 2, 3, 2],
///       "userPresets": [{"name": "Late night", "bands": [2, 2, 1, 0, 0, 0, -1, -2, -2, -3]}]
///     }
///
/// "bands" are the gains in dB at 32, 64, 125, 250, 500, 1k, 2k, 4k, 8k and 16k Hz, each from
/// -12 to 12. "preset" names the preset the bands came from, empty once a band was moved by
/// hand. Unknown keys are ignored and missing ones take their defaults, so older and newer
/// versions read each other's files.
class Equalizer : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Equalizer)
    Q_PROPERTY(bool enabled READ isEnabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(QString preset READ preset NOTIFY presetChanged)
    Q_PROPERTY(QStringList presetNames READ presetNames NOTIFY presetsChanged)

public:
    static constexpr int kBandCount = 10;
    static constexpr double kMinGainDb = -12.0;
    static constexpr double kMaxGainDb = 12.0;
    static constexpr std::array<int, kBandCount> kFrequencies{32, 64, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    using Gains = std::array<double, kBandCount>;

    explicit Equalizer(QObject* parent = nullptr);
    ~Equalizer() override;

    [[nodiscard]] bool isEnabled() const { return m_enabled; }
    void setEnabled(bool enabled);

    [[nodiscard]] const Gains& gains() const { return m_gains; }
    [[nodiscard]] double gain(int band) const;
    /// Moves one band (clamped); the preset becomes empty (hand-set).
    void setGain(int band, double db);
    /// Every band back to 0: the Flat preset.
    void reset();

    /// The chosen preset's name, empty when hand-set.
    [[nodiscard]] QString preset() const { return m_preset; }
    /// The built-in presets first (Flat, Bass boost, Treble boost, Vocal, Rock, Jazz,
    /// Classical, Pop, Electronic), then the listener's own in the order saved.
    [[nodiscard]] QStringList presetNames() const;
    [[nodiscard]] static QStringList builtInPresetNames();
    [[nodiscard]] static bool isBuiltIn(const QString& name);
    /// False for an unknown name.
    bool applyPreset(const QString& name);
    /// Saves the current bands under a name of the listener's choice (replacing one of theirs
    /// with that name). False for an empty name or the name of a built-in preset.
    bool savePreset(const QString& name);
    bool removePreset(const QString& name);

    [[nodiscard]] QByteArray toJson() const;
    /// False, and nothing changed, when the text is not an equalizer object.
    bool fromJson(const QByteArray& json);

Q_SIGNALS:
    void enabledChanged(bool enabled);
    /// One band moved.
    void gainChanged(int band, double db);
    /// Several bands moved at once (a preset, a reset, a load).
    void gainsChanged();
    void presetChanged(const QString& name);
    void presetsChanged();
    /// Anything that belongs in the stored JSON changed.
    void changed();

private:
    struct UserPreset
    {
        QString name;
        Gains gains{};
    };

    void setAll(const Gains& gains, const QString& preset);

    bool m_enabled = false;
    Gains m_gains{};
    QString m_preset;
    QList<UserPreset> m_userPresets;
};

} // namespace radiobird::services
