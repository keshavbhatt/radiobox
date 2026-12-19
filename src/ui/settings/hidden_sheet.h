#pragma once

#include "tk/ui/overlays.h"

class QVBoxLayout;

namespace radiobird::ui::model {
class Options;
} // namespace radiobird::ui::model

namespace radiobird::ui::settings {

/// The stations the listener chose never to show, each with Show again. Opened from Settings,
/// Stations, over the Settings sheet.
class HiddenSheet : public tk::ui::Sheet
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(HiddenSheet)

public:
    explicit HiddenSheet(model::Options& options, QWidget* parent = nullptr);
    ~HiddenSheet() override;

private:
    void refresh();

    model::Options& m_options;
    QVBoxLayout* m_rows;
};

} // namespace radiobird::ui::settings
