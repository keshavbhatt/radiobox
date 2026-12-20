#include "ui/sheets/station_sheet.h"

#include "tk/ui/buttons.h"
#include "tk/ui/fields.h"
#include "tk/ui/icons.h"
#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "tk/ui/text.h"
#include "ui/parts/controls.h"
#include "ui/parts/station_art.h"

#include <QComboBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStandardPaths>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui {

namespace {

constexpr int kSheetWidth = 500;
/// How long typing pauses before the address is checked, in ms.
constexpr int kTypingPause = 600;
constexpr int kPicture = 48;
constexpr int kLoudnessWidth = 200;
constexpr int kLoudnessStep = 5;

QString loudnessText(int percent)
{
    return percent > 0 ? u"+%1%"_s.arg(percent) : u"%1%"_s.arg(percent);
}

} // namespace

StationSheet::StationSheet(model::Library& library, QWidget* parent)
    : Sheet(tr("Add a station"), parent)
    , m_library(library)
    , m_editing(false)
{
    build();
}

StationSheet::StationSheet(model::Library& library, const model::Station& station, QWidget* parent)
    : Sheet(tr("Edit station"), parent)
    , m_library(library)
    , m_station(station)
    , m_editing(true)
    , m_picture(station.logoFile)
{
    build();
}

StationSheet::~StationSheet()
{
    if (m_state == Check::Checking) {
        m_library.cancelAddressCheck();
    }
}

QLineEdit* StationSheet::address() const
{
    return m_address->lineEdit();
}

QLineEdit* StationSheet::name() const
{
    return m_name->lineEdit();
}

QLineEdit* StationSheet::style() const
{
    return m_style->lineEdit();
}

QComboBox* StationSheet::folder() const
{
    return m_folder->comboBox();
}

void StationSheet::build()
{
    setObjectName(u"stationSheet"_s);
    setWidthPx(kSheetWidth);
    m_address = Field::line(tr("Station address"), tr("https://... or a link to an M3U or PLS file"), this);
    m_checkLine = new StatusLine(State::Busy, tr("Checking the address..."), {}, this);
    m_listedLine = new StatusLine(State::Note, {}, {}, this);
    m_listedLine->setObjectName(u"listedLine"_s);
    m_listedLine->hide();
    m_name = Field::line(tr("Name"), {}, this);
    QStringList folders{tr("No folder")};
    QStringList folderIds{QString()};
    for (const model::Folder& f : m_library.folders()) {
        folders << f.name;
        folderIds << f.id;
    }
    m_folder = Field::combo(tr("Folder"), folders, this);
    for (int i = 0; i < folderIds.size(); ++i) {
        folder()->setItemData(i, folderIds.at(i));
    }
    m_style = Field::line(tr("Style"), tr("For example, Jazz"), this);

    body()->addWidget(m_address);
    body()->addWidget(m_checkLine);
    body()->addWidget(m_listedLine);
    body()->addWidget(m_name);
    auto* pair = new QGridLayout;
    pair->setContentsMargins(0, 0, 0, 0);
    pair->setHorizontalSpacing(gap::groups());
    pair->setColumnStretch(0, 1);
    pair->setColumnStretch(1, 1);
    pair->addWidget(m_folder, 0, 0);
    pair->addWidget(m_style, 0, 1);
    body()->addLayout(pair);

    if (m_editing) {
        auto* loudness = new QWidget(this);
        auto* row = new QHBoxLayout(loudness);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(gap::related());
        m_loudness = new LineSlider(kLoudnessWidth, loudness);
        m_loudness->setRange(-100, 100);
        m_loudness->setSingleStep(kLoudnessStep);
        m_loudness->setPageStep(kLoudnessStep * 4);
        m_loudness->setValue(m_station.loudness);
        m_loudness->setAccessibleName(tr("Loudness of this station"));
        m_loudnessWords = label(loudnessText(m_station.loudness), Role::Body, Tone::Muted, loudness);
        QPushButton* reset = button(tr("Reset"), tk::ui::Kind::Flat, Size::Small, {}, loudness);
        reset->setToolTip(tr("As loud as the other stations"));
        row->addWidget(new Icon(u"volume-1"_s, Tone::Muted, size::icon(), loudness));
        row->addWidget(m_loudness);
        row->addWidget(m_loudnessWords);
        row->addWidget(reset);
        row->addStretch(1);
        const auto tip = [this](int value) {
            m_loudnessWords->setText(loudnessText(value));
            m_loudness->setToolTip(tk::ui::plainTip(value == 0  ? tr("As loud as the other stations")
                                                    : value > 0 ? tr("%1% louder than the other stations").arg(value)
                                                                : tr("%1% quieter than the other stations").arg(-value)));
        };
        tip(m_station.loudness);
        connect(m_loudness, &QAbstractSlider::valueChanged, this, tip);
        connect(reset, &QPushButton::clicked, m_loudness, [this] { m_loudness->setValue(0); });
        auto* field = new QWidget(this);
        auto* column = new QVBoxLayout(field);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(gap::small());
        column->addWidget(label(tr("Loudness of this station"), Role::Small, Tone::Muted, field));
        column->addWidget(loudness);
        body()->addWidget(field);
    }

    auto* picture = new QWidget(this);
    auto* pictureRow = new QHBoxLayout(picture);
    pictureRow->setContentsMargins(0, 0, 0, 0);
    pictureRow->setSpacing(gap::related());
    m_art = new StationArt(kPicture, picture);
    m_noPicture = new IconTile(u"image"_s, scaled(kPicture), false, picture);
    QPushButton* choose = button(tr("Choose a picture..."), tk::ui::Kind::Default, Size::Default, u"image"_s, picture);
    pictureRow->addWidget(m_art);
    pictureRow->addWidget(m_noPicture);
    pictureRow->addWidget(choose);
    if (m_editing) {
        m_ownPicture = button(tr("Use the station's own"), tk::ui::Kind::Flat, Size::Default, {}, picture);
        pictureRow->addWidget(m_ownPicture);
        connect(m_ownPicture, &QPushButton::clicked, this, [this] {
            m_picture.clear();
            refreshPicture();
        });
    }
    pictureRow->addStretch(1);
    connect(choose, &QPushButton::clicked, this, [this] {
        const QString file = QFileDialog::getOpenFileName(
            this, titleWithApp(tr("Choose a picture")), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
            tr("Pictures (*.png *.jpg *.jpeg *.webp *.svg)"));
        if (!file.isEmpty()) {
            m_picture = file;
            refreshPicture();
        }
    });
    auto* pictureField = new QWidget(this);
    auto* pictureColumn = new QVBoxLayout(pictureField);
    pictureColumn->setContentsMargins(0, 0, 0, 0);
    pictureColumn->setSpacing(gap::small());
    pictureColumn->addWidget(label(tr("Picture"), Role::Small, Tone::Muted, pictureField));
    pictureColumn->addWidget(picture);
    body()->addWidget(pictureField);

    if (m_editing) {
        // Under the fields, not in the foot: the foot keeps its room for the reason Save is grey.
        m_remove = button(tr("Remove station"), tk::ui::Kind::Link, Size::Default, {}, this);
        auto* removeRow = new QHBoxLayout;
        removeRow->setContentsMargins(0, 0, 0, 0);
        removeRow->addWidget(m_remove);
        removeRow->addStretch(1);
        body()->addLayout(removeRow);
    }
    const FootButtons foot = setFoot(m_editing ? tr("Save") : tr("Add station"));
    connect(foot.primary, &QPushButton::clicked, this, &StationSheet::save);
    if (m_editing) {
        connect(m_remove, &QPushButton::clicked, this, [this] {
            const model::Station station = m_station;
            m_library.removeStation(station);
            finish(false);
            Q_EMIT removed(station);
        });
        address()->setText(m_station.address);
        name()->setText(m_station.name);
        style()->setText(m_station.styles);
        folder()->setCurrentIndex(std::max(0, folder()->findData(m_station.folderId)));
    } else {
        m_address->setHelp(tr("Paste the address the station's own player uses, or drop an M3U or PLS file here."));
    }

    m_pause.setSingleShot(true);
    m_pause.setInterval(kTypingPause);
    connect(&m_pause, &QTimer::timeout, this, &StationSheet::checkNow);
    connect(address(), &QLineEdit::textEdited, this, [this] {
        m_pause.start();
        setState(address()->text().trimmed().isEmpty() ? Check::None : Check::Checking);
    });
    connect(name(), &QLineEdit::textChanged, this, [this] {
        refreshPicture();
        setState(m_state);
    });
    connect(&m_library, &model::Library::addressChecked, this, &StationSheet::takeCheck);
    setCloseGuard([] { return true; });
    refreshPicture();
    if (m_editing && !m_station.address.isEmpty()) {
        checkNow();
    } else {
        setState(Check::None);
    }
}

void StationSheet::checkNow()
{
    m_pause.stop();
    const QString text = address()->text().trimmed();
    if (text.isEmpty()) {
        m_library.cancelAddressCheck();
        setState(Check::None);
        return;
    }
    setState(Check::Checking);
    m_library.checkAddress(text);
}

QString StationSheet::playsText(const model::AddressCheck& check)
{
    QStringList facts;
    if (!check.codec.isEmpty()) {
        facts << check.codec;
    }
    if (check.bitrate > 0) {
        facts << tr("%1 kbps").arg(check.bitrate);
    }
    if (check.channels == 2) {
        facts << tr("stereo");
    } else if (check.channels == 1) {
        facts << tr("mono");
    }
    return facts.isEmpty() ? tr("Plays.") : tr("Plays. %1.").arg(facts.join(u", "_s));
}

void StationSheet::takeCheck(const model::AddressCheck& check)
{
    if (check.address != address()->text().trimmed() || m_state != Check::Checking) {
        return;
    }
    if (!check.plays) {
        setState(Check::Fails);
        return;
    }
    m_state = Check::Plays;
    if (!m_editing && check.listed.isValid()) {
        m_listed = check.listed;
        m_listedLine->setText(tr("%1 is in the station list: it is kept as that station, with its picture, place and "
                                 "votes. The name and style can still be changed.")
                                  .arg(check.listed.name));
    }
    if (name()->text().trimmed().isEmpty()) {
        name()->setText(check.name);
    }
    if (style()->text().trimmed().isEmpty()) {
        style()->setText(check.style);
    }
    setState(Check::Plays);
    m_checkLine->setText(playsText(check));
    refreshPicture();
}

void StationSheet::setState(Check state)
{
    m_state = state;
    if (state != Check::Plays) {
        m_listed = {};
    }
    m_checkLine->setVisible(state == Check::Checking || state == Check::Plays);
    m_listedLine->setVisible(m_listed.isValid());
    if (state == Check::Checking) {
        m_checkLine->setState(State::Busy);
        m_checkLine->setText(tr("Checking the address..."));
    } else if (state == Check::Plays) {
        m_checkLine->setState(State::Success);
    }
    m_address->setError(state == Check::Fails
                            ? tr("Nothing plays at this address. Paste the address the station's own player uses.")
                            : QString());
    if (!m_editing) {
        m_address->setHelp(state == Check::None
                               ? tr("Paste the address the station's own player uses, or drop an M3U or PLS file here.")
                               : QString());
    }
    name()->setPlaceholderText(state == Check::Checking && name()->text().isEmpty()
                                   ? tr("Read from the station when it answers")
                                   : QString());
    // The reason the main button is grey, in its own words: Add station, or Save.
    const bool named = !name()->text().trimmed().isEmpty();
    QString why;
    switch (state) {
    case Check::None:
        why = !m_editing ? tr("Paste an address to add it.") : named ? QString() : tr("Give the station a name to save.");
        break;
    case Check::Checking:
        why = tr("Wait for the check to end.");
        break;
    case Check::Fails:
        why = m_editing ? tr("Correct the address to save.") : tr("Correct the address to add it.");
        break;
    case Check::Plays:
        if (!named) {
            why = m_editing ? tr("Give the station a name to save.") : tr("Give the station a name to add it.");
        }
        break;
    }
    setFootLine(State::Note, why);
    // A station already kept may be saved while its address is not checked yet.
    const bool ready = named && (m_editing ? state != Check::Fails && state != Check::Checking : state == Check::Plays);
    primaryButton()->setEnabled(ready);
}

void StationSheet::refreshPicture()
{
    // A listed station shows its own picture until another is chosen.
    model::Station shown = m_listed.isValid() ? m_listed : m_station;
    shown.name = name()->text().trimmed();
    if (!m_picture.isEmpty() || !m_listed.isValid()) {
        shown.logoFile = m_picture;
    }
    if (!shown.isValid()) {
        shown.id = shown.name;
    }
    m_art->setStation(shown);
    const bool any = !shown.name.isEmpty() || !m_picture.isEmpty();
    m_art->setVisible(any);
    m_noPicture->setVisible(!any);
}

model::StationDetails StationSheet::details() const
{
    return {address()->text().trimmed(), name()->text().trimmed(), folder()->currentData().toString(),
            style()->text().trimmed(), m_picture, m_listed.id};
}

void StationSheet::save()
{
    if (m_editing) {
        m_library.editStation(m_station, details());
        if (m_loudness != nullptr && m_loudness->value() != m_station.loudness) {
            m_library.setLoudness(m_station, m_loudness->value());
        }
        finish(true);
        return;
    }
    const model::Station station = m_library.addStation(details());
    finish(true);
    if (station.isValid()) {
        Q_EMIT added(station);
    }
}

} // namespace radiobox::ui
