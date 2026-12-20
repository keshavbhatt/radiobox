#include "ui/player/equalizer_panel.h"

#include "tk/ui/buttons.h"
#include "tk/ui/choices.h"
#include "tk/ui/fields.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "tk/ui/tokens.h"
#include "ui/model/player_tools.h"
#include "ui/player/player_parts.h"
#include "ui/player/player_text.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui::player {

namespace {

// In px at the base text size, as the mock draws the panel.
constexpr int kWidth = 400;
constexpr int kPresetWidth = 140;
constexpr int kBandGap = 6;
/// The panel's foot stands this far above the window's.
constexpr int kAboveFoot = 100;

} // namespace

EqualizerPanel::EqualizerPanel(model::PlayerTools& tools, QWidget* parent)
    : QWidget(parent, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
    , m_tools(tools)
    , m_presets(new QComboBox(this))
    , m_on(new Switch(tr("Use the equalizer"), {}, this))
    , m_loudness(new Switch(tr("Same loudness on every station"), tr("Evens out quiet and loud stations."), this))
    , m_reset(button(tr("Reset"), tk::ui::Kind::Flat, Size::Default, {}, this))
    , m_close(button(tr("Close"), tk::ui::Kind::Default, Size::Default, {}, this))
{
    setObjectName(u"equalizerPanel"_s);
    setAccessibleName(tr("Equalizer"));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_DeleteOnClose);

    auto* column = new QVBoxLayout(this);
    column->setSpacing(gap::groups());
    auto* top = new QHBoxLayout;
    top->setSpacing(gap::related());
    QLabel* title = label(tr("Equalizer"), Role::Heading, Tone::Text, this);
    top->addWidget(title, 1);
    m_presets->setObjectName(u"presets"_s);
    m_presets->setAccessibleName(tr("Ready-made sound"));
    m_presets->setPlaceholderText(tr("Custom"));
    m_presets->setFixedWidth(scaled(kPresetWidth));
    styleComboPopup(m_presets);
    top->addWidget(m_presets);
    column->addLayout(top);
    m_on->setObjectName(u"useEqualizer"_s);
    column->addWidget(m_on);

    auto* bands = new QHBoxLayout;
    bands->setSpacing(scaled(kBandGap));
    for (int i = 0; i < model::kBandCount; ++i) {
        auto* band = new QVBoxLayout;
        band->setSpacing(scaled(kBandGap));
        auto* gain = new NumberLabel({}, Role::Small, this);
        setTone(gain, Tone::Muted);
        gain->setAlignment(Qt::AlignCenter);
        const QString hertz = bandText(model::kBandHertz.at(static_cast<size_t>(i)));
        auto* slider = new BandSlider(this);
        slider->setObjectName(u"band%1"_s.arg(i));
        slider->setAccessibleName(tr("%1 Hz").arg(hertz));
        slider->setToolTip(tk::ui::plainTip(tr("%1 Hz").arg(hertz)));
        QLabel* name = label(hertz, Role::Small, Tone::Muted, this);
        name->setAlignment(Qt::AlignCenter);
        band->addWidget(gain);
        band->addWidget(slider, 0, Qt::AlignHCenter);
        band->addWidget(name);
        bands->addLayout(band);
        if (i + 1 < model::kBandCount) {
            bands->addStretch(1);
        }
        m_bands << slider;
        m_gains << gain;
        connect(slider, &BandSlider::valueChanged, this, [this, i](int db) {
            if (m_tools.equalizer().bands.at(static_cast<size_t>(i)) != db) {
                m_tools.setBand(i, db);
            }
        });
    }
    column->addLayout(bands);
    m_loudness->setObjectName(u"sameLoudness"_s);
    column->addWidget(m_loudness);
    auto* foot = new QHBoxLayout;
    m_reset->setToolTip(tr("Every band back to 0"));
    m_close->setToolTip(tipWithKey(tr("Close the equalizer"), QKeySequence(Qt::Key_Escape)));
    foot->addWidget(m_reset);
    foot->addStretch(1);
    foot->addWidget(m_close);
    column->addLayout(foot);

    // Tab goes as the panel reads, not in the order its parts were made.
    QList<QWidget*> order{m_presets, m_on};
    for (BandSlider* band : std::as_const(m_bands)) {
        order << band;
    }
    order << m_loudness << m_reset << m_close;
    for (qsizetype i = 1; i < order.size(); ++i) {
        setTabOrder(order.at(i - 1), order.at(i));
    }

    connect(m_presets, &QComboBox::activated, this, [this](int index) { m_tools.applyPreset(m_presets->itemText(index)); });
    connect(m_on, &Switch::toggled, this, [this](bool on) { m_tools.setEqualizerOn(on); });
    connect(m_loudness, &Switch::toggled, this, [this](bool on) { m_tools.setSameLoudness(on); });
    connect(m_reset, &QPushButton::clicked, this, [this] { m_tools.resetEqualizer(); });
    connect(m_close, &QPushButton::clicked, this, &QWidget::close);
    connect(&m_tools, &model::PlayerTools::equalizerChanged, this, &EqualizerPanel::refresh);
    connect(notifier(), &StyleNotifier::scaleChanged, this, &EqualizerPanel::fitMargins);
    connect(notifier(), &StyleNotifier::changed, this, qOverload<>(&QWidget::update));
    fitMargins();
    refresh();
}

EqualizerPanel::~EqualizerPanel() = default;

void EqualizerPanel::fitMargins()
{
    const QMargins shadow = shadowMargins();
    const int pad = pad::card();
    layout()->setContentsMargins(shadow.left() + pad, shadow.top() + pad, shadow.right() + pad, shadow.bottom() + pad);
    setFixedWidth(scaled(kWidth) + shadow.left() + shadow.right());
    m_presets->setFixedWidth(scaled(kPresetWidth));
    // A switch asks for the height its words take at its present width: it is given the one it
    // will have before the panel is first laid out.
    const int inner = scaled(kWidth) - (2 * pad);
    for (Switch* option : {m_on, m_loudness}) {
        option->resize(inner, option->heightForWidth(inner));
    }
}

void EqualizerPanel::refresh()
{
    const model::EqualizerState eq = m_tools.equalizer();
    {
        const QSignalBlocker quiet(m_presets);
        if (m_presets->count() != eq.presets.size()) {
            m_presets->clear();
            m_presets->addItems(eq.presets);
        }
        // Off, it sounds flat, and says so; the chosen sound comes back with the switch.
        m_presets->setCurrentIndex(eq.on ? static_cast<int>(eq.presets.indexOf(eq.preset)) : 0);
    }
    {
        const QSignalBlocker quiet(m_on);
        m_on->setChecked(eq.on);
    }
    {
        const QSignalBlocker quiet(m_loudness);
        m_loudness->setChecked(eq.sameLoudness);
    }
    m_presets->setEnabled(eq.on);
    for (int i = 0; i < m_bands.size(); ++i) {
        // Off, the bands show flat, as they sound.
        const int db = eq.on ? eq.bands.at(static_cast<size_t>(i)) : 0;
        BandSlider* band = m_bands.at(i);
        {
            const QSignalBlocker quiet(band);
            band->setValue(db);
        }
        band->setEnabled(eq.on);
        band->setQuiet(!eq.on);
        band->setAccessibleDescription(tr("%1 dB").arg(gainText(eq.bands.at(static_cast<size_t>(i)))));
        m_gains.at(i)->setText(gainText(db));
    }
}

void EqualizerPanel::popUp(QWidget* window, int right)
{
    // As high as its parts need at its width (the notes wrap), asked again once it stands on the
    // screen, where every part knows its width; then it is placed by its foot.
    // In a low window the bands are shortened so the panel's head stays inside it; still too
    // tall, the panel comes down over the playing bar, and its head never leaves the screen.
    const auto fit = [this, window, right] {
        const QMargins shadow = shadowMargins();
        QPoint foot =
            window->mapToGlobal(QPoint(window->width() - scaled(right), window->height() - scaled(kAboveFoot)));
        const auto place = [this, &foot, &shadow] {
            layout()->activate();
            setFixedHeight(layout()->totalHeightForWidth(width()));
            move(foot.x() - width() + shadow.right(), foot.y() - height() + shadow.bottom());
        };
        const int top = window->mapToGlobal(QPoint(0, 0)).y();
        const auto over = [this, top, &shadow] { return top - (y() + shadow.top()); };
        for (BandSlider* band : std::as_const(m_bands)) {
            band->setShortenedBy(0);
        }
        place();
        if (over() > 0) {
            for (BandSlider* band : std::as_const(m_bands)) {
                band->setShortenedBy(over());
            }
            place();
        }
        if (over() > 0) {
            foot.ry() += std::min(over(), scaled(kAboveFoot));
            place();
        }
        const QScreen* screen = window->screen();
        const int screenTop = screen != nullptr ? screen->availableGeometry().top() : top;
        if (y() + shadow.top() < screenTop) {
            move(x(), screenTop - shadow.top());
        }
    };
    fit();
    show();
    fit();
    m_on->setFocus(Qt::PopupFocusReason);
}

void EqualizerPanel::paintEvent(QPaintEvent* /*event*/)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF box = QRectF(rect()).marginsRemoved(shadowMargins());
    const qreal corner = radius::card();
    paintShadow(&p, box, corner);
    p.setPen(Qt::NoPen);
    p.setBrush(tokens().elevated);
    p.drawRoundedRect(box, corner, corner);
}

void EqualizerPanel::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape) {
        close();
        return;
    }
    QWidget::keyPressEvent(event);
}

void EqualizerPanel::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    Q_EMIT closed();
}

} // namespace radiobox::ui::player
