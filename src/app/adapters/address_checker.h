#pragma once

#include "ui/model/sources.h"

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

namespace radiobird::services {
class StreamResolver;
} // namespace radiobird::services

namespace radiobird::app {

/// Finds out whether an address the user typed plays: a playlist file is opened first, then
/// the stream is asked for its headers only (kind, bitrate, the name and style a station
/// sends), and the connection is dropped. One check at a time.
class AddressChecker : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(AddressChecker)

public:
    explicit AddressChecker(QObject* parent = nullptr);
    ~AddressChecker() override;

    void check(const QString& address);
    void cancel();
    /// How long a stream may take to answer, in ms.
    void setTimeout(int ms) { m_timer.setInterval(ms); }

    /// The codec a stream's Content-Type names, as Radiobird writes it; empty when it is not
    /// sound.
    [[nodiscard]] static QString codecOf(const QString& contentType);

Q_SIGNALS:
    void checked(const radiobird::ui::model::AddressCheck& check);

private:
    void ask(const QUrl& stream);
    void readHeaders();
    void finish(bool plays);

    QNetworkAccessManager* m_network;
    services::StreamResolver* m_resolver;
    QPointer<QNetworkReply> m_reply;
    QTimer m_timer;
    ui::model::AddressCheck m_check;
    bool m_busy = false;
};

} // namespace radiobird::app
