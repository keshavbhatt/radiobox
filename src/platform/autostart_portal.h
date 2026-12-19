#pragma once

#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVariantMap>

#include <functional>

namespace radiobird::platform {

/// One question to the Background portal about starting with the computer, and its answer:
/// the portal may ask the user, who can say no. Deletes itself once answered.
class AutostartPortal : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(AutostartPortal)

public:
    /// Asks for starting with `commandline` on or off; `refused` runs, while `context` lives,
    /// when the answer to turning it on is no or the portal fails. False when nothing could be
    /// asked.
    static bool ask(bool on, const QStringList& commandline, QObject* context, std::function<void()> refused);

public Q_SLOTS:
    /// org.freedesktop.portal.Request.Response: 0 is a yes, `results` says what was granted.
    void onResponse(uint response, const QVariantMap& results);

private:
    AutostartPortal(bool on, QObject* context, std::function<void()> refused);
    void listen(const QString& path);
    void finish(bool granted);

    bool m_on;
    QPointer<QObject> m_context;
    std::function<void()> m_refused;
    QString m_path;
};

} // namespace radiobird::platform
