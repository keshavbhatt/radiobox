#include "ui/parts/accent_swatches.h"

#include "tk/ui/icons.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "tk/ui/tokens.h"
#include "ui/look.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QPainter>

using namespace Qt::StringLiterals;

namespace radiobox::ui {

namespace {

/// The disc, and the room round it for the ring of the chosen one: 2 px apart, 2 px wide.
constexpr int kDisc = 24;
constexpr int kSide = 32;
constexpr qreal kRing = 2.0;

class Swatch : public QAbstractButton
{
public:
    Swatch(const Accent& accent, QWidget* parent)
        : QAbstractButton(parent)
        , m_accent(accent)
    {
        setCheckable(true);
        setAutoExclusive(true);
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setObjectName(u"accent-"_s + accent.key);
        setAccessibleName(accentName(accent));
        setToolTip(tk::ui::plainTip(accent.key == u"robin"
                                        ? QCoreApplication::translate("radiobox::ui", "%1, Radiobox's own").arg(accentName(accent))
                                        : accentName(accent)));
    }

    [[nodiscard]] QSize sizeHint() const override
    {
        const int side = tk::ui::scaled(kSide);
        return {side, side};
    }
    [[nodiscard]] QSize minimumSizeHint() const override { return sizeHint(); }
    [[nodiscard]] const Accent& accent() const { return m_accent; }

protected:
    void paintEvent(QPaintEvent* /*event*/) override
    {
        const tk::ui::Tokens& t = tk::ui::tokens();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const QPointF middle = box.center();
        const qreal ring = tk::ui::scaled(kRing);
        // The chosen one ringed in the text's colour; the one the keys are on, in the focus colour.
        // The focus colour only when the keyboard brought it: a click shows the choice alone.
        const bool keyed = tk::ui::showsFocusRing(this);
        if (isChecked() || keyed) {
            p.setPen(QPen(keyed ? t.focus : t.text, ring));
            p.setBrush(Qt::NoBrush);
            const qreal r = (box.width() - ring) / 2.0;
            p.drawEllipse(middle, r, r);
        }
        const QColor disc = swatchColour(m_accent, t.dark);
        p.setPen(Qt::NoPen);
        p.setBrush(isDown() ? tk::ui::mix(disc, t.text, 0.15) : disc);
        const qreal r = tk::ui::scaled(kDisc) / 2.0;
        p.drawEllipse(middle, r, r);
        if (isChecked()) {
            // Dark ink on the light discs of the dark theme, white on the deeper ones of the light.
            const QColor ink = t.dark ? t.bg : tk::ui::color(tk::ui::Tone::White);
            const int glyph = tk::ui::size::icon();
            p.drawPixmap(QPointF(middle.x() - (glyph / 2.0), middle.y() - (glyph / 2.0)),
                         tk::ui::icons::pixmap(u"check"_s, ink, glyph, devicePixelRatioF(), 2.5));
        }
    }

private:
    Accent m_accent;
};

} // namespace

AccentSwatches::AccentSwatches(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(u"accentColours"_s);
    setAccessibleName(QCoreApplication::translate("radiobox::ui", "Accent colour"));
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    for (const Accent& accent : accents()) {
        auto* swatch = new Swatch(accent, this);
        m_swatches << swatch;
        row->addWidget(swatch);
        connect(swatch, &QAbstractButton::toggled, this, [this, swatch](bool on) {
            if (on && !signalsBlocked()) {
                Q_EMIT chosen(swatch->accent().key);
            }
        });
    }
    setCurrent(currentAccent());
    // Another theme: the discs take their other form.
    connect(tk::ui::notifier(), &tk::ui::StyleNotifier::changed, this, [this] {
        for (QAbstractButton* swatch : std::as_const(m_swatches)) {
            swatch->update();
        }
    });
}

AccentSwatches::~AccentSwatches() = default;

void AccentSwatches::setCurrent(const QString& key)
{
    const QSignalBlocker quiet(this);
    m_swatches.at(accentIndex(key))->setChecked(true);
}

} // namespace radiobox::ui
