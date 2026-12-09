// omakey — rebind Hyprland/Omarchy keybindings without conflicts.

#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QUrl>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSaveFile>
#include <QStandardPaths>

#include <unistd.h>
#include <cstdio>

#include "backend.h"
#include "theme.h"
#include "translator.h"

// Omarchy 4.6 draws app icons from .svg.tpl templates in the active icon set.
// Its own sets live under /usr/share/omarchy and must stay read-only; a user set
// with the same name overlays a built-in one icon by icon. Ship our template as
// that overlay for every non-original set, then ask Omarchy to redraw the icons
// so the launcher and window pick up the current theme's colours.
static void installThemedIcon() {
    QString omarchyPath = qEnvironmentVariable("OMARCHY_PATH");
    if (omarchyPath.isEmpty() && QFileInfo::exists("/usr/share/omarchy/icons"))
        omarchyPath = "/usr/share/omarchy";
    if (omarchyPath.isEmpty() || !QFileInfo::exists(omarchyPath + "/icons"))
        return;

    QString renderer = QStandardPaths::findExecutable("omarchy-theme-set-icons");
    if (renderer.isEmpty())
        renderer = omarchyPath + "/bin/omarchy-theme-set-icons";
    if (!QFileInfo::exists(renderer))
        return;

    QFile templateFile(":/icons/omakey.svg.tpl");
    if (!templateFile.open(QIODevice::ReadOnly))
        return;
    const QByteArray contents = templateFile.readAll();
    if (contents.isEmpty())
        return;

    const QString overlays = QDir::homePath() + "/.config/omarchy/icons";
    QStringList sets;
    const QDir builtIn(omarchyPath + "/icons");
    for (const QFileInfo &entry : builtIn.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (entry.fileName() != "original")
            sets << entry.fileName();
    const QDir user(overlays);
    for (const QFileInfo &entry : user.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        sets << entry.fileName();
    sets.removeDuplicates();

    bool wrote = false;
    for (const QString &set : sets) {
        QDir dir(overlays + "/" + set);
        if (!dir.exists() && !dir.mkpath("."))
            continue;
        const QString path = dir.filePath("omakey.svg.tpl");
        if (QFileInfo::exists(path))
            continue; // never overwrite a user's own template
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            continue;
        if (file.write(contents) != contents.size() || !file.commit())
            continue;
        wrote = true;
    }

    if (!wrote)
        return;
    // The renderer resolves its own sets through OMARCHY_PATH; a desktop launch
    // that only found us through the fallback above must pass it on.
    if (qEnvironmentVariableIsEmpty("OMARCHY_PATH"))
        qputenv("OMARCHY_PATH", omarchyPath.toUtf8());
    QProcess::startDetached(renderer, {});
}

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
        if (QByteArray(argv[i]) == "--uninstall") {
            qputenv("QT_QPA_PLATFORM", "offscreen");
            QGuiApplication app(argc, argv);
            const QString error = Backend::uninstall();
            if (!error.isEmpty()) {
                std::fprintf(stderr, "omakey: %s\n", qUtf8Printable(error));
                return 1;
            }
            std::fprintf(stdout, "omakey: removed the managed block, profiles, history and themed icon\n");
            std::fprintf(stdout, "omakey: exported profile files were left untouched\n");
            return 0;
        }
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

    installThemedIcon();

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

    return app.exec();
}
