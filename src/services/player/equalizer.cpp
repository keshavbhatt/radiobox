#include "services/player/equalizer.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace radiobird::services {

namespace {

struct BuiltIn
{
    QStringView name;
    Equalizer::Gains gains;
};

constexpr std::array kBuiltIn{
    BuiltIn{.name = u"Flat", .gains = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
    BuiltIn{.name = u"Bass boost", .gains = {6, 5, 4, 2, 0, 0, 0, 0, 0, 0}},
    BuiltIn{.name = u"Treble boost", .gains = {0, 0, 0, 0, 0, 1, 2, 4, 5, 6}},
    BuiltIn{.name = u"Vocal", .gains = {-2, -2, -1, 1, 3, 4, 3, 1, 0, -1}},
    BuiltIn{.name = u"Rock", .gains = {5, 4, 2, -1, -2, -1, 1, 3, 4, 4}},
    BuiltIn{.name = u"Jazz", .gains = {3, 4, 2, 0, -1, 0, 1, 2, 3, 2}},
    BuiltIn{.name = u"Classical", .gains = {4, 3, 2, 1, -1, -1, 0, 2, 3, 4}},
    BuiltIn{.name = u"Pop", .gains = {-1, 1, 3, 4, 3, 0, -1, -1, 0, 1}},
    BuiltIn{.name = u"Electronic", .gains = {5, 4, 1, 0, -2, 1, 0, 2, 4, 5}},
};

constexpr int kJsonVersion = 1;

double clampGain(double db)
{
    if (!std::isfinite(db)) {
        return 0.0;
    }
    // Half-decibel steps: finer is not heard, and stored values stay short.
    return std::clamp(std::round(db * 2.0) / 2.0, Equalizer::kMinGainDb, Equalizer::kMaxGainDb);
}

QJsonArray toArray(const Equalizer::Gains& gains)
{
    QJsonArray out;
    for (const double db : gains) {
        out.append(db);
    }
    return out;
}

bool fromArray(const QJsonValue& value, Equalizer::Gains& gains)
{
    const QJsonArray array = value.toArray();
    if (array.size() != Equalizer::kBandCount) {
        return false;
    }
    for (int i = 0; i < Equalizer::kBandCount; ++i) {
        gains.at(static_cast<size_t>(i)) = clampGain(array.at(i).toDouble());
    }
    return true;
}

} // namespace

Equalizer::Equalizer(QObject* parent)
    : QObject(parent)
    , m_preset(kBuiltIn.front().name.toString())
{}

Equalizer::~Equalizer() = default;

void Equalizer::setEnabled(bool enabled)
{
    if (enabled == m_enabled) {
        return;
    }
    m_enabled = enabled;
    Q_EMIT enabledChanged(enabled);
    Q_EMIT changed();
}

double Equalizer::gain(int band) const
{
    return band >= 0 && band < kBandCount ? m_gains.at(static_cast<size_t>(band)) : 0.0;
}

void Equalizer::setGain(int band, double db)
{
    if (band < 0 || band >= kBandCount) {
        return;
    }
    const double clamped = clampGain(db);
    double& slot = m_gains.at(static_cast<size_t>(band));
    if (clamped == slot) {
        return;
    }
    slot = clamped;
    Q_EMIT gainChanged(band, clamped);
    if (!m_preset.isEmpty()) {
        m_preset.clear();
        Q_EMIT presetChanged(m_preset);
    }
    Q_EMIT changed();
}

void Equalizer::reset()
{
    applyPreset(kBuiltIn.front().name.toString());
}

QStringList Equalizer::builtInPresetNames()
{
    QStringList out;
    for (const BuiltIn& preset : kBuiltIn) {
        out.append(preset.name.toString());
    }
    return out;
}

bool Equalizer::isBuiltIn(const QString& name)
{
    return std::ranges::any_of(kBuiltIn, [&name](const BuiltIn& preset) {
        return preset.name.compare(name, Qt::CaseInsensitive) == 0;
    });
}

QStringList Equalizer::presetNames() const
{
    QStringList out = builtInPresetNames();
    for (const UserPreset& preset : m_userPresets) {
        out.append(preset.name);
    }
    return out;
}

void Equalizer::setAll(const Gains& gains, const QString& preset)
{
    const bool gainsMoved = gains != m_gains;
    const bool presetMoved = preset != m_preset;
    m_gains = gains;
    m_preset = preset;
    if (gainsMoved) {
        Q_EMIT gainsChanged();
    }
    if (presetMoved) {
        Q_EMIT presetChanged(m_preset);
    }
    if (gainsMoved || presetMoved) {
        Q_EMIT changed();
    }
}

bool Equalizer::applyPreset(const QString& name)
{
    for (const BuiltIn& preset : kBuiltIn) {
        if (preset.name == name) {
            setAll(preset.gains, name);
            return true;
        }
    }
    for (const UserPreset& preset : std::as_const(m_userPresets)) {
        if (preset.name == name) {
            setAll(preset.gains, name);
            return true;
        }
    }
    return false;
}

bool Equalizer::savePreset(const QString& name)
{
    const QString clean = name.simplified();
    if (clean.isEmpty() || isBuiltIn(clean)) {
        return false;
    }
    auto it = std::ranges::find(m_userPresets, clean, &UserPreset::name);
    if (it != m_userPresets.end()) {
        it->gains = m_gains;
    } else {
        m_userPresets.append(UserPreset{.name = clean, .gains = m_gains});
        Q_EMIT presetsChanged();
    }
    if (m_preset != clean) {
        m_preset = clean;
        Q_EMIT presetChanged(m_preset);
    }
    Q_EMIT changed();
    return true;
}

bool Equalizer::removePreset(const QString& name)
{
    if (m_userPresets.removeIf([&name](const UserPreset& preset) { return preset.name == name; }) == 0) {
        return false;
    }
    Q_EMIT presetsChanged();
    if (m_preset == name) {
        m_preset.clear();
        Q_EMIT presetChanged(m_preset);
    }
    Q_EMIT changed();
    return true;
}

QByteArray Equalizer::toJson() const
{
    QJsonArray presets;
    for (const UserPreset& preset : m_userPresets) {
        presets.append(QJsonObject{{u"name"_s, preset.name}, {u"bands"_s, toArray(preset.gains)}});
    }
    const QJsonObject root{
        {u"version"_s, kJsonVersion},       {u"enabled"_s, m_enabled},       {u"preset"_s, m_preset},
        {u"bands"_s, toArray(m_gains)},     {u"userPresets"_s, presets},
    };
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

bool Equalizer::fromJson(const QByteArray& json)
{
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        return false;
    }
    const QJsonObject root = document.object();

    Gains gains{};
    if (root.contains(u"bands") && !fromArray(root.value(u"bands"), gains)) {
        return false;
    }
    QList<UserPreset> presets;
    for (const QJsonValue& value : root.value(u"userPresets").toArray()) {
        UserPreset preset{.name = value.toObject().value(u"name").toString().simplified(), .gains = {}};
        if (!preset.name.isEmpty() && !isBuiltIn(preset.name) &&
            fromArray(value.toObject().value(u"bands"), preset.gains) &&
            std::ranges::find(presets, preset.name, &UserPreset::name) == presets.end()) {
            presets.append(preset);
        }
    }
    QString preset = root.value(u"preset").toString();
    if (!preset.isEmpty() && !isBuiltIn(preset) &&
        std::ranges::find(presets, preset, &UserPreset::name) == presets.end()) {
        preset.clear();
    }

    const bool presetsMoved = presets.size() != m_userPresets.size() ||
                              !std::ranges::equal(presets, m_userPresets, [](const auto& a, const auto& b) {
                                  return a.name == b.name && a.gains == b.gains;
                              });
    m_userPresets = presets;
    if (presetsMoved) {
        Q_EMIT presetsChanged();
    }
    setAll(gains, preset);
    setEnabled(root.value(u"enabled").toBool(false));
    return true;
}

} // namespace radiobird::services
