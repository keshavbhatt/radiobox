#pragma once

#include "ui/model/options.h"

#include <QHash>

namespace radiobird::ui::model {

/// The mocks' settings, kept in memory: the defaults, a list updated today at 08:10, two hidden
/// stations, and the welcome already seen (a debug step opens it).
class FakeOptions : public Options
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FakeOptions)

public:
    explicit FakeOptions(QObject* parent = nullptr);
    ~FakeOptions() override;

    [[nodiscard]] QVariant value(Option option) const override;
    void setValue(Option option, const QVariant& value) override;
    [[nodiscard]] StationListInfo stationList() const override { return m_list; }
    void updateStationList() override;
    [[nodiscard]] QList<AudioOutput> audioOutputs() const override;
    [[nodiscard]] QList<HiddenStation> hiddenStations() const override { return m_hidden; }
    void showStation(const QString& id) override;
    [[nodiscard]] QString defaultRecordingFolder() const override;
    [[nodiscard]] QString desktopCountry() const override;

    /// The list as it is while an update runs, or after one failed.
    void setStationList(const StationListInfo& info);

private:
    QHash<Option, QVariant> m_values;
    StationListInfo m_list;
    QList<HiddenStation> m_hidden;
};

} // namespace radiobird::ui::model
