#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

class EventLog;
class RequestFilter;
class Settings;

// What happens to a request (RequestInterceptor::decide)
enum class RequestAction
{
    Allow,      // Send it
    Block,      // Fail it before a connection is opened
    Redirect    // Load another address instead
};

// Decision about one request (RequestInterceptor::decide)
struct RequestDecision
{
    // What happens to the request
    RequestAction action = RequestAction::Allow;
    // Address to load instead (RequestAction::Redirect)
    QString redirect;
    // True when the host is an analytics tracker that gets decoy cookies
    bool decoy = false;
};

// Request policy of every Vapr tab. Servo asks it before a request is sent, so it can:
//  - upgrade plain HTTP page loads to HTTPS and block insecure sub-resources,
//  - block trackers, ads, crypto-miners and malware before a connection opens,
//  - mark known analytics trackers, which get random decoy cookies (cookie spoofing).
class RequestInterceptor : public QObject
{
    Q_OBJECT

public:
    /*
     * Creates the policy.
     *
     * Parameters:
     * - settings_ptr: User settings (decoy cookies).
     * - filter_ptr: Request filter.
     * - log_ptr: Event log.
     * - parent_ptr: Owning QObject.
     */
    RequestInterceptor(Settings *settings_ptr, RequestFilter *filter_ptr, EventLog *log_ptr, QObject *parent_ptr = nullptr);

    /*
     * Decides what happens to a request before it is sent.
     *
     * Parameters:
     * - url: Address of the request.
     * - mainFrame: True for a page load.
     *
     * Returns: The decision.
     */
    RequestDecision decide(const QString &url, bool mainFrame);

    /*
     * Returns: A fresh, uncorrelatable decoy cookie header in common analytics formats.
     */
    static QByteArray decoyCookie();

    /*
     * Returns: Fresh decoy cookies in Set-Cookie form, one per entry.
     */
    static QList<QByteArray> decoySetCookies();

private:
    // User settings
    Settings *m_settings_ptr;
    // Request filter
    RequestFilter *m_filter_ptr;
    // Event log
    EventLog *m_log_ptr;
};
