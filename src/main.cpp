#include "AppInfo.h"
#include "Bookmarks.h"
#include "BrowserEngine.h"
#include "DohResolver.h"
#include "EventLog.h"
#include "HelpDocument.h"
#include "InterceptorProxy.h"
#include "Language.h"
#include "ProfileShredder.h"
#include "RequestFilter.h"
#include "ServoView.h"
#include "Settings.h"
#include "SingleInstance.h"
#include "TrayController.h"
#include "TrustList.h"
#include "VpnManager.h"

#include <QApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QDir>
#include <QQuickStyle>
#include <QTimer>

// QML module that holds the C++ singletons
static const char *const CORE_URI = "Vapr.Core";

/*
 * Starts Vapr: single instance check, background services, then the QML
 * user interface (intro, tray, main window and dialogs).
 *
 * Parameters:
 * - argc: Number of command line arguments.
 * - argv_ptr_ptr: Command line arguments.
 *
 * Returns: Process exit code.
 */
int main(int argc, char **argv_ptr_ptr)
{
    QApplication app(argc, argv_ptr_ptr);
    QApplication::setApplicationName(QStringLiteral("Vapr"));
    QApplication::setOrganizationName(QStringLiteral("Vapr"));
    QApplication::setApplicationDisplayName(QStringLiteral("Vapr"));
    QApplication::setQuitOnLastWindowClosed(false);
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/qt/qml/Vapr/resources/icons/vapr.svg")));

    // An address on the command line opens in the private window
    const QStringList arguments = QApplication::arguments();
    const QString address = arguments.size() > 1 ? arguments.at(1) : QString();
    SingleInstance instance;

    if (!instance.claim(address))
    {
        return 0;
    }

    // "--quit" only closes a running Vapr; with none running there is nothing to do
    if (address == QLatin1String("--quit"))
    {
        return 0;
    }

    // Profiles and engine data left behind by a crash or power loss are destroyed first
    ProfileShredder::shredLeftovers();
    ProfileShredder::shredEngineData();

    QQuickStyle::setStyle(QStringLiteral("Material"));

    AppInfo info;
    Settings settings;
    // Before everything that has texts
    Language language(&settings);
    TrustList trust(&settings);
    Bookmarks bookmarks(&settings);
    EventLog log;
    RequestFilter filter;
    DohResolver resolver;
    VpnManager vpn(&settings, &resolver, &log);
    InterceptorProxy proxy(&settings, &filter, &resolver, &vpn, &log);
    proxy.start();
    // After the proxy, which selects the resolver that finds the VPN server
    vpn.start();
    TrayController tray;

    // GStreamer (audio and video) keeps its plugin cache in the shredded session folder, not in the profile
    QDir().mkpath(ProfileShredder::sessionsRoot());
    qputenv("GST_REGISTRY", QDir::toNativeSeparators(ProfileShredder::sessionsRoot() + QStringLiteral("/gstreamer-registry.bin")).toUtf8());
    qputenv("GST_REGISTRY_FORK", "no");

    // Servo is locked to the interceptor before the first web page exists
    BrowserEngine engine(&settings, &trust, &filter, &proxy, &log);

    if (!engine.start(proxy.port()))
    {
        tray.notify(QStringLiteral("Vapr"), QObject::tr("The web engine (Servo) could not start."));
    }
    HelpDocument help;
    help.setLanguage(language.code());

    qmlRegisterSingletonInstance(CORE_URI, 1, 0, "AppInfo", &info);
    qmlRegisterSingletonInstance(CORE_URI, 1, 0, "Settings", &settings);
    qmlRegisterSingletonInstance(CORE_URI, 1, 0, "Language", &language);
    qmlRegisterSingletonInstance(CORE_URI, 1, 0, "TrustList", &trust);
    qmlRegisterSingletonInstance(CORE_URI, 1, 0, "Bookmarks", &bookmarks);
    qmlRegisterSingletonInstance(CORE_URI, 1, 0, "Vpn", &vpn);
    qmlRegisterSingletonInstance(CORE_URI, 1, 0, "EventLog", &log);
    qmlRegisterSingletonInstance(CORE_URI, 1, 0, "RequestFilter", &filter);
    qmlRegisterSingletonInstance(CORE_URI, 1, 0, "Interceptor", &proxy);
    qmlRegisterSingletonInstance(CORE_URI, 1, 0, "Engine", &engine);
    qmlRegisterSingletonInstance(CORE_URI, 1, 0, "Help", &help);
    qmlRegisterSingletonInstance(CORE_URI, 1, 0, "Tray", &tray);
    qmlRegisterType<ServoView>(CORE_URI, 1, 0, "ServoView");

    QObject::connect(&instance, &SingleInstance::activateRequested, &tray, &TrayController::openRequested);
    QObject::connect(&instance, &SingleInstance::quitRequested, &app, &QCoreApplication::quit, Qt::QueuedConnection);
    QObject::connect(&instance, &SingleInstance::openRequested, &engine, [&engine, &tray](const QString &url)
    {
        const QString error = engine.newSession(url);

        if (!error.isEmpty())
        {
            tray.notify(QStringLiteral("Vapr"), error);
        }
    });

    // Once the intro has ended and Vapr sits in the tray, the private window
    // opens (with the command line address, if one was given)
    QTimer::singleShot(2500, &engine, [&engine, &tray, address]()
    {
        // The window is already there when another start handed over an address during the intro
        if (address.isEmpty() && engine.sessionCount() > 0)
        {
            return;
        }

        const QString error = engine.newSession(address);

        if (!error.isEmpty())
        {
            tray.notify(QStringLiteral("Vapr"), error);
        }
    });

    // Exit path: close every browser window, cut every connection, zero the log
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &app, [&engine, &proxy, &vpn, &log]()
    {
        engine.shutdown();
        proxy.closeAll();
        proxy.close();
        vpn.stop();
        log.clear();
    });

    QQmlApplicationEngine *qml_ptr = new QQmlApplicationEngine;
    QObject::connect(qml_ptr, &QQmlApplicationEngine::objectCreationFailed, &app, []()
    {
        QCoreApplication::exit(-1);
    }, Qt::QueuedConnection);
    qml_ptr->loadFromModule("Vapr", "Main");

    // A new language is shown at once
    QObject::connect(&language, &Language::changed, qml_ptr, [&]()
    {
        help.setLanguage(language.code());
        qml_ptr->retranslate();
        info.retranslate();
        settings.retranslate();
        vpn.retranslate();
        tray.retranslate();
    });

    const int result = QApplication::exec();

    // Windows and web views go first, then anything left in the session folder or by older (Chromium) versions
    delete qml_ptr;
    ProfileShredder::shredLeftovers();
    ProfileShredder::shredEngineData();

    return result;
}
