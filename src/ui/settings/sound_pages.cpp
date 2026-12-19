#include "tk/ui/buttons.h"
#include "tk/ui/choices.h"
#include "tk/ui/fields.h"
#include "tk/ui/shared.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "ui/model/options.h"
#include "ui/settings/settings_pages.h"
#include "ui/settings/settings_parts.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QCoreApplication>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace tk::ui;
using radiobird::ui::model::Option;

namespace radiobird::ui::settings {

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("radiobird::ui::settings", text);
}

/// A segment box that stores its index in `option` and follows it.
SegmentBox* optionSegments(const QStringList& names, model::Options& options, Option option,
                           std::function<int(const QVariant&)> toIndex, std::function<QVariant(int)> toValue)
{
    auto* box = new SegmentBox(names, toIndex(options.value(option)));
    QObject::connect(box, &SegmentBox::currentChanged, &options,
                     [&options, option, toValue](int index) { options.setValue(option, toValue(index)); });
    QObject::connect(&options, &model::Options::changed, box, [box, &options, option, toIndex](Option changed) {
        if (changed == option) {
            box->setCurrent(toIndex(options.value(option)));
        }
    });
    return box;
}

/// Play through: the desktop's choice first, then every output the player knows.
void fillOutputs(QComboBox* list, const model::Options& options)
{
    const QSignalBlocker block(list);
    list->clear();
    list->addItem(tr("Same as the desktop"), u"auto"_s);
    for (const model::AudioOutput& output : options.audioOutputs()) {
        list->addItem(output.description.isEmpty() ? output.name : output.description, output.name);
    }
    const QString chosen = options.value(Option::AudioDevice).toString();
    int at = list->findData(chosen);
    if (at < 0 && chosen != u"auto") {
        // A device that is not plugged in now stays chosen, by its name.
        list->addItem(chosen, chosen);
        at = list->count() - 1;
    }
    list->setCurrentIndex(std::max(at, 0));
}

} // namespace

void fillPlayback(SettingsPage* page, model::Options& options)
{
    SettingsSection* start = page->addSection(tr("When Radiobird starts"));
    addOptionSwitch(start, options, Option::PlayLastStation, tr("Play the last station"));
    SegmentBox* loudness = optionSegments(
        {tr("As I left it"), tr("Always 50%")}, options, Option::StartAtHalfVolume,
        [](const QVariant& v) { return v.toBool() ? 1 : 0; }, [](int index) { return QVariant(index == 1); });
    loudness->setObjectName(u"startLoudness"_s);
    addOptionRow(start, tr("Loudness"), {}, loudness);

    SettingsSection* sound = page->addSection(tr("Sound"));
    Field* through = Field::combo(tr("Play through"));
    through->setObjectName(u"playThrough"_s);
    QComboBox* outputs = through->comboBox();
    fillOutputs(outputs, options);
    QObject::connect(outputs, &QComboBox::currentIndexChanged, &options, [outputs, &options](int index) {
        if (index >= 0) {
            options.setValue(Option::AudioDevice, outputs->itemData(index).toString());
        }
    });
    QObject::connect(&options, &model::Options::audioOutputsChanged, outputs,
                     [outputs, &options] { fillOutputs(outputs, options); });
    // The whole width, as the device names are long.
    sound->addRow(through, through->labelWidget()->text());
    addOptionSwitch(sound, options, Option::LoudnessLevelling, tr("Same loudness on every station"),
                    tr("Evens out quiet and loud stations."));
    addOptionSwitch(sound, options, Option::FadeBetweenStations, tr("Fade when changing station"));

    SettingsSection* slow = page->addSection(tr("Slow internet"));
    SegmentBox* buffer = optionSegments(
        {tr("Short"), tr("Normal"), tr("Long")}, options, Option::Buffer,
        [](const QVariant& v) { return std::clamp(v.toInt(), 0, 2); }, [](int index) { return QVariant(index); });
    buffer->setObjectName(u"buffer"_s);
    addOptionRow(slow, tr("Head start"), tr("A longer head start begins playing later but stutters less."), buffer);
    addOptionSwitch(slow, options, Option::LightStream, tr("Use a station's lighter quality when it has one"),
                    tr("Saves data on a metered connection."));
}

QList<NamePattern> namePatterns()
{
    return {{u"{artist} - {title}"_s, tr("Artist - Title")},
            {u"{title} - {artist}"_s, tr("Title - Artist")},
            {u"{station}/{artist} - {title}"_s, tr("A folder for each station")},
            {u"{date} {artist} - {title}"_s, tr("Date, then Artist - Title")}};
}

void fillRecording(SettingsPage* page, model::Options& options)
{
    SettingsSection* where = page->addSection(tr("Where"));
    const auto folderNow = [&options] {
        const QString chosen = options.value(Option::RecordingFolder).toString();
        return chosen.isEmpty() ? options.defaultRecordingFolder() : chosen;
    };
    auto* path = new PathLine(folderNow(), where);
    path->setObjectName(u"recordingFolder"_s);
    path->setCopyOnly(true);
    where->addRow(path, tr("Folder"));
    QPushButton* change = button(tr("Change folder..."), Kind::Default, Size::Default, u"folder"_s);
    change->setObjectName(u"changeFolder"_s);
    auto* holder = new QWidget(where);
    auto* line = new QHBoxLayout(holder);
    line->setContentsMargins(0, 0, 0, 0);
    line->addWidget(change);
    line->addStretch(1);
    where->addRow(holder, tr("Change folder"));
    QObject::connect(change, &QPushButton::clicked, page, [page, &options, folderNow] {
        const QString picked = QFileDialog::getExistingDirectory(page->window(), titleWithApp(tr("Recordings go to")), folderNow());
        if (!picked.isEmpty()) {
            options.setValue(Option::RecordingFolder, picked);
        }
    });
    QObject::connect(&options, &model::Options::changed, path, [path, folderNow](Option changed) {
        if (changed == Option::RecordingFolder) {
            path->setPath(folderNow());
        }
    });

    SettingsSection* how = page->addSection(tr("How"));
    auto* perSong = new QRadioButton(tr("Each song as its own file"));
    perSong->setObjectName(u"perSong"_s);
    auto* whole = new QRadioButton(tr("One file until I stop"));
    whole->setObjectName(u"wholeFile"_s);
    auto* group = new QButtonGroup(how);
    group->addButton(perSong);
    group->addButton(whole);
    const QString cutNote = tr("Cut where the station changes the title. Works on stations that send titles.");
    how->addRow(withNote(perSong, cutNote, how), perSong->text() + u' ' + cutNote);
    how->addRow(whole, whole->text());
    const auto showHow = [perSong, whole, &options] {
        (options.value(Option::RecordingPerSong).toBool() ? perSong : whole)->setChecked(true);
    };
    showHow();
    QObject::connect(perSong, &QRadioButton::toggled, &options,
                     [&options](bool on) { options.setValue(Option::RecordingPerSong, on); });

    Field* names = Field::combo(tr("Name files"));
    names->setObjectName(u"nameFiles"_s);
    QComboBox* patterns = names->comboBox();
    const QString pattern = options.value(Option::RecordingNamePattern).toString();
    for (const NamePattern& p : namePatterns()) {
        patterns->addItem(p.name, p.pattern);
    }
    if (patterns->findData(pattern) < 0) {
        // A pattern written by hand in the settings file stays, under its own words.
        patterns->addItem(pattern, pattern);
    }
    patterns->setCurrentIndex(patterns->findData(pattern));
    QObject::connect(patterns, &QComboBox::currentIndexChanged, &options, [patterns, &options](int index) {
        if (index >= 0) {
            options.setValue(Option::RecordingNamePattern, patterns->itemData(index).toString());
        }
    });
    how->addRow(names, names->labelWidget()->text());
    addOptionSwitch(how, options, Option::RecordingKeepMargin, tr("Keep a few seconds before and after each song"),
                    tr("Titles often change a little early or late."));
    addOptionSwitch(how, options, Option::RecordingSkipIncomplete, tr("Leave out songs that did not play from their start"));
    QObject::connect(&options, &model::Options::changed, how, [showHow](Option changed) {
        if (changed == Option::RecordingPerSong) {
            showHow();
        }
    });

    auto* exact = statusLine(State::Note, tr("The sound is saved exactly as the station sends it. Nothing is converted."));
    exact->setObjectName(u"savedAsSent"_s);
    page->sections().constLast()->addRow(exact, exact->text());
}

} // namespace radiobird::ui::settings
