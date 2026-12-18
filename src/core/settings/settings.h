#pragma once

#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringView>
#include <QVariant>

namespace radiobird::core {

/// The app's settings, typed, over one INI file (~/.config/ktechpit/radiobird.conf on Linux, the
/// profile's own file with --profile). Every key is in settings_keys.h; every default is in one
/// table in settings.cpp. A setter writes and signals only when the value changes.
class Settings : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Settings)

public:
    enum class Theme
    {
        System,
        Light,
        Dark,
    };
    Q_ENUM(Theme)

    static constexpr int kMinVolume = 0;
    static constexpr int kMaxVolume = 100;

    /// The settings file of the running application name (see core/app_paths.h).
    explicit Settings(QObject* parent = nullptr);
    /// Reads and writes `file` (tests).
    explicit Settings(const QString& file, QObject* parent = nullptr);
    ~Settings() override;

    [[nodiscard]] QString fileName() const { return m_store.fileName(); }
    void sync() { m_store.sync(); }

    /// The default of a key from settings_keys.h; invalid for an unknown key.
    [[nodiscard]] static QVariant defaultValue(QStringView key);

    [[nodiscard]] Theme theme() const;
    void setTheme(Theme theme);
    /// The "More apps from Ktechpit" strip in About and What's new.
    [[nodiscard]] bool showOtherApps() const;
    void setShowOtherApps(bool show);
    /// 0 to 100; values outside are clamped.
    [[nodiscard]] int volume() const;
    void setVolume(int volume);
    /// The version whose What's new was last shown; empty before the first.
    [[nodiscard]] QString whatsNewSeen() const;
    void setWhatsNewSeen(const QString& version);

Q_SIGNALS:
    void themeChanged(radiobird::core::Settings::Theme theme);
    void showOtherAppsChanged(bool show);
    void volumeChanged(int volume);

private:
    [[nodiscard]] QVariant read(QStringView key) const;
    void write(QStringView key, const QVariant& value);

    QSettings m_store;
};

} // namespace radiobird::core
