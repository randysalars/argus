// argus — live system monitor and 30-day time-travel flight recorder.

#include <QDateTime>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <memory>

#include "backend.h"
#include "cli.h"
#include "flightstore.h"
#include "probe.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    // Headless CLI commands run under QCoreApplication before QGuiApplication
    // touches a Wayland or X11 display, so SSH, cron, systemd --user, and
    // coding agents work with no display server present.
    if (Cli::isHeadlessInvocation(argc, argv))
        return Cli::run(argc, argv);

    QGuiApplication app(argc, argv);
    app.setApplicationName("argus");
    app.setApplicationVersion("0.1.0");

    app.setDesktopFileName("argus");
    app.setWindowIcon(QIcon::fromTheme("argus", QIcon(":/argus.svg")));

    QQuickStyle::setStyle("Material");

    const QStringList args = app.arguments();
    const bool demoMode = args.contains("--demo") || qEnvironmentVariableIntValue("ARGUS_DEMO") == 1;

    QString customDbPath;
    QString initialHost;
    QString initialAtSpec;
    for (int i = 1; i < args.size(); ++i) {
        if (args[i] == "--db" && i + 1 < args.size())
            customDbPath = args[++i];
        else if (args[i].startsWith("--db="))
            customDbPath = args[i].mid(5);
        else if (args[i] == "--host" && i + 1 < args.size())
            initialHost = args[++i];
        else if (args[i].startsWith("--host="))
            initialHost = args[i].mid(7);
        else if (args[i] == "--at" && i + 1 < args.size())
            initialAtSpec = args[++i];
        else if (args[i].startsWith("--at="))
            initialAtSpec = args[i].mid(5);
    }

    QTemporaryDir demoDir;
    if (demoMode && customDbPath.isEmpty())
        customDbPath = demoDir.filePath("demo-flight.db");

    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    std::unique_ptr<SystemProbe> probe = demoMode
        ? std::unique_ptr<SystemProbe>(std::make_unique<DemoSystemProbe>())
        : nullptr;
    Backend backend(customDbPath, std::move(probe), demoMode, !demoMode);
    if (!initialAtSpec.isEmpty()) {
        const qint64 targetTs = Cli::parseTimestampSpec(initialAtSpec, QDateTime::currentMSecsSinceEpoch());
        backend.openIncident(initialHost, targetTs);
    } else if (!initialHost.isEmpty()) {
        backend.setActiveHost(initialHost);
    }

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS")
            ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS")
            : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
