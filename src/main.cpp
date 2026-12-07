// omakey — rebind Hyprland/Omarchy keybindings without conflicts.

#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QTimer>
#include <QUrl>
#include <QWindow>
#include <QDir>
#include <QProcess>
#include <QProcessEnvironment>

#include <unistd.h>

#include "backend.h"
#include "theme.h"
#include "translator.h"

// Spawn a detached watchdog that resets the recording submap when omakey exits.
// This is the only way to cover SIGKILL/crash, where neither aboutToQuit nor a
// signal handler can run; without it a killed omakey would leave every hotkey
// disabled (the recording submap suppresses all global binds).
static void spawnWatchdog() {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    QString sig = env.value("HYPRLAND_INSTANCE_SIGNATURE");
    if (sig.isEmpty()) {
        const QDir run(QString("/run/user/%1/hypr").arg(getuid()));
        if (run.exists()) {
            const auto inst = run.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
            if (!inst.isEmpty())
                sig = inst.first().fileName();
        }
    }
    // Pass the signature via the environment the watchdog inherits, never by
    // interpolating it into the shell string (it could contain metacharacters).
    if (!sig.isEmpty())
        qputenv("HYPRLAND_INSTANCE_SIGNATURE", sig.toUtf8());
    const QString cmd = QStringLiteral(
        "while kill -0 %1 2>/dev/null; do sleep 0.5; done; "
        "hyprctl dispatch \"hl.dsp.submap('reset')\"")
                            .arg(QCoreApplication::applicationPid());
    QProcess::startDetached("/bin/sh", {QStringLiteral("-c"), cmd});
}

int main(int argc, char *argv[]) {
    // Headless profile switch: a keybinding runs "omakey --cycle-profile" to
    // rotate to the next saved profile and show a notification, without opening
    // the window.
    for (int i = 1; i < argc; ++i) {
        if (QByteArray(argv[i]) == "--cycle-profile") {
            qputenv("QT_QPA_PLATFORM", "offscreen");
            QGuiApplication app(argc, argv);
            return Backend::cycleProfileHeadless();
        }
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName("omakey");
    app.setApplicationVersion("0.2.0");

    // Matches the window to omakey.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon.
    app.setDesktopFileName("omakey");
    app.setWindowIcon(QIcon::fromTheme("omakey"));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Backend backend;
    // Fast path: a normal close leaves the recording submap immediately.
    QObject::connect(&app, &QGuiApplication::aboutToQuit, &backend, [&backend]() {
        backend.stopRecording();
    });

    // Fallback: any abrupt exit (SIGKILL, crash) is covered by the watchdog.
    spawnWatchdog();

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    // A freshly launched Wayland window is not always focused by the
    // compositor; request activation once the event loop runs so Hyprland's
    // window-close keys (SUPER+W / SUPER+Q) act on omakey, not the previous
    // window. Without this the window only becomes active after a click.
    if (auto *window = qobject_cast<QWindow *>(engine.rootObjects().first())) {
        QTimer::singleShot(0, window, [window] {
            window->requestActivate();
            window->raise();
        });
    }

    return app.exec();
}
