#pragma once

// The app as a person starts it, for the journey tests: the look, the window on the real station
// list, library and player (or the invented stations with `demo`), the desk's hooks, and the
// welcome on a first start, as app/window_start.cpp does. Its files live in a throwaway home that
// journey_main.cpp sets up before anything reads the environment.

#include "app/adapters/real_data.h"
#include "core/settings/settings.h"
#include "ui/model/fake_data.h"
#include "ui/model/fake_options.h"
#include "ui/model/fake_player_tools.h"
#include "ui/shell/main_window.h"

#include <memory>

namespace journey {

class App
{
public:
    /// `firstStart`: the profile has never been opened (the welcome shows).
    explicit App(bool demo, bool firstStart = false);
    ~App();
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    [[nodiscard]] radiobird::ui::MainWindow& window() const { return *m_window; }
    [[nodiscard]] radiobird::core::Settings& settings() { return m_settings; }
    [[nodiscard]] bool demo() const { return m_fake != nullptr; }
    /// The favourites kept now: none on a fresh profile, the invented list's own on the demo.
    [[nodiscard]] int favouriteCount() const;
    /// Takes every favourite away, so a journey starts from a list it knows: the demo's own
    /// favourites and pins would change what a pin or a count does.
    void forgetFavourites();
    [[nodiscard]] radiobird::app::RealData* real() const { return m_real.get(); }

    /// The station list copied into the profile, if the run was given one.
    static bool hasCatalogue();
    /// Starts again from an empty profile (settings, library, recordings), keeping the station list.
    static void wipeProfile();

private:
    radiobird::core::Settings m_settings;
    std::unique_ptr<radiobird::ui::model::FakeData> m_fake;
    std::unique_ptr<radiobird::ui::model::FakePlayerTools> m_fakeTools;
    std::unique_ptr<radiobird::ui::model::FakeOptions> m_fakeOptions;
    std::unique_ptr<radiobird::app::RealData> m_real;
    std::unique_ptr<radiobird::ui::MainWindow> m_window;
};

/// Where pictures go (RADIOBIRD_JOURNEY_SHOTS), empty for none.
QString shotsDir();
/// "real" or "demo", from RADIOBIRD_JOURNEY_DATA (both when unset and a list was given).
bool wantsReal();
/// The keyboard only (RADIOBIRD_JOURNEY_INPUT=keys), or the pointer with the keyboard.
bool keysOnly();

} // namespace journey
