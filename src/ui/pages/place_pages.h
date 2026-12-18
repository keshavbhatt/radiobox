#pragma once

#include "ui/pages/page.h"

namespace radiobird::ui {

/// Browse, Favourites, History and Recordings: their titles, with what they hold still to come.
class PlacePage : public Page
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(PlacePage)

public:
    explicit PlacePage(const QString& title, QWidget* parent = nullptr);
    ~PlacePage() override;
};

/// Now playing, opened over any place from the playing bar: its Back button returns there.
class NowPlayingPage : public Page
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(NowPlayingPage)

public:
    explicit NowPlayingPage(QWidget* parent = nullptr);
    ~NowPlayingPage() override;

Q_SIGNALS:
    void backRequested();
};

} // namespace radiobird::ui
