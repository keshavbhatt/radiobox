#pragma once

#include "tk/ui/tokens.h"
#include "ui/model/playing_state.h"

#include <QColor>
#include <QImage>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QVariantAnimation>
#include <QWidget>

#include <optional>

namespace radiobox::ui::player {

/// The player in the cover's colours (Settings, Appearance; on at first, owner 2026-12-21,
/// mocks/cover-accent.html): Now playing, the playing bar while Now playing is open, the small
/// player and the visualizer full screen take their accent from the song's cover. A cover with
/// no colour of its own gives the station picture's colour, and a station picture with none
/// gives the app's accent. The rest of the app keeps the app's accent, and every change of
/// colour fades.
class CoverAccent : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(CoverAccent)

public:
    /// A fade from one colour to the next, in milliseconds, in step with the picture's own.
    static constexpr int kFadeMs = 600;
    /// A new cover within this many degrees of hue of the colour in use keeps it, so an album's
    /// covers do not make it flicker.
    static constexpr int kSameHue = 20;

    explicit CoverAccent(QObject* parent = nullptr);
    ~CoverAccent() override;

    void setEnabled(bool enabled);
    [[nodiscard]] bool isEnabled() const { return m_enabled; }
    /// The picture the player shows: the song's cover when `songPicture`, else the station's.
    void setArt(const model::Station& station, const model::Song& song, bool songPicture);
    /// A part of the player that takes the colour while `active` (the playing bar only while
    /// Now playing is open); the rest of the time it has the app's.
    void addScope(QWidget* scope, bool active = true);
    void setActive(QWidget* scope, bool active);

    /// The hue the player is in, in degrees, or none for the app's accent.
    [[nodiscard]] std::optional<int> hue() const { return m_hue; }
    /// The hue a picture gives (pictureHues: its vivid parts count most), or none for a grey one.
    [[nodiscard]] static std::optional<int> hueOf(const QImage& picture);
    /// The brand a hue gives the player: a colour of that hue, light and strong enough for the
    /// kit to work out an accent that reads in both themes.
    [[nodiscard]] static tk::ui::Brand brandOf(int hue);

private:
    struct Scope
    {
        QPointer<QWidget> widget;
        bool active = true;
        /// The brand shown now, and where a fade started: invalid for the app's.
        QColor shown;
        QColor shownDark;
        QColor from;
        QColor fromDark;
        /// The hue it is going to (none for the app's), once it has been sent anywhere.
        std::optional<int> target;
        bool sent = false;
        QVariantAnimation* fade = nullptr;
    };

    /// A fade's step `t` (0 to 1) from where the scope was to its target.
    static void step(Scope& scope, qreal t);
    /// The fade is over: a scope back at the app's colour has no colour of its own again.
    static void settle(Scope& scope);
    /// Each scope moves toward the colour it should have now.
    void follow();
    void follow(Scope& scope);
    [[nodiscard]] std::optional<int> wanted(const Scope& scope) const;

    bool m_enabled = false;
    QString m_artFor;
    std::optional<int> m_hue;
    /// What the colour was last read from, read again when a station's logo comes: drawn before
    /// its logo was in, the station's picture is its placeholder (owner, 2026-12-21: violet
    /// bars beside a red logo).
    model::Station m_station;
    model::Song m_song;
    bool m_songPicture = false;
    bool m_fromStation = false;
    bool m_againSoon = false;
    QList<Scope*> m_scopes;
};

} // namespace radiobox::ui::player
