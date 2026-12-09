// Theme watching follows Omacut (MIT, David Heinemeier Hansson).
#include "theme.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <cmath>

namespace {

// Omarchy's default palette (Tokyo Night), used whenever a theme does not
// define a key or no theme is installed at all. Keeping the app readable on a
// bare system matters more than matching a theme that is not there.
const QHash<QString, QString> &fallbacks() {
    static const QHash<QString, QString> defaults{
        {"accent", "#FFD60A"},
        {"darker_background", "#0e0e14"},
        {"dark_background", "#13141c"},
        {"background", "#1a1b26"},
        {"lighter_background", "#24283b"},
        {"dark_foreground", "#565f89"},
        {"foreground", "#a9b1d6"},
        {"light_foreground", "#b4bee6"},
        {"bright_foreground", "#c0caf5"},
        {"selection", "#292e42"},
        {"muted", "#414868"},
        {"red", "#f7768e"},
        {"orange", "#eb927b"},
        {"yellow", "#e0af68"},
        {"green", "#9ece6a"},
        {"cyan", "#449dab"},
        {"blue", "#7aa2f7"},
        {"magenta", "#ad8ee6"},
    };
    return defaults;
}

// Every `key = "#rrggbb"` line of a colors.toml, in one pass. Themes carry
// dozens of keys and only a few matter here, so an unknown key is simply
// ignored rather than treated as an error.
QHash<QString, QString> readPalette(const QString &path) {
    QHash<QString, QString> palette;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return palette;
    static const QRegularExpression line(
        R"re(^\s*([a-z_]+)\s*=\s*["'](#[0-9a-fA-F]{6})["'])re",
        QRegularExpression::MultilineOption);
    // `mode = "light"|"dark"` is the one non-colour key the app needs: it
    // decides the widget style, not just a colour.
    static const QRegularExpression modeLine(R"re(^\s*mode\s*=\s*["'](light|dark)["'])re",
                                             QRegularExpression::MultilineOption);
    const QString text = QString::fromUtf8(file.readAll());
    auto it = line.globalMatch(text);
    while (it.hasNext()) {
        const auto match = it.next();
        palette.insert(match.captured(1), match.captured(2));
    }
    const auto mode = modeLine.match(text);
    if (mode.hasMatch())
        palette.insert("mode", mode.captured(1));
    return palette;
}

} // namespace

Theme::Theme(const QString &directory, QObject *parent, const QString &hyprctl)
    : QObject(parent),
      m_directory(directory.isEmpty() ? QDir::homePath() + "/.local/state/omarchy/current" : directory) {
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(80);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_debounce, &QTimer::timeout, this, &Theme::reload);

    // Corners follow Hyprland's effective rounding, which themes and personal
    // overrides can both set, so ask hyprctl rather than reading its config.
    // Without Hyprland the corners stay sharp, like Omarchy's default.
    m_hyprctl = !hyprctl.isEmpty() ? hyprctl
              : directory.isEmpty() && !qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE")
                  ? QStandardPaths::findExecutable("hyprctl") : QString();
    m_roundingTimeout.setSingleShot(true);
    m_roundingTimeout.setInterval(500);
    connect(&m_roundingTimeout, &QTimer::timeout, &m_roundingProcess, &QProcess::kill);
    connect(&m_roundingProcess, &QProcess::errorOccurred, this, [this] { m_roundingTimeout.stop(); });
    connect(&m_roundingProcess, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_roundingTimeout.stop();
        const auto value = QJsonDocument::fromJson(m_roundingProcess.readAllStandardOutput()).object().value("int");
        if (code != 0 || status != QProcess::NormalExit || !value.isDouble() || value.toInt(-1) < 0)
            return;
        if (value.toInt() != m_radius) {
            m_radius = value.toInt();
            emit changed();
        }
    });
    m_roundingPoll.setInterval(1000);
    connect(&m_roundingPoll, &QTimer::timeout, this, &Theme::refreshRounding);
    if (!m_hyprctl.isEmpty())
        m_roundingPoll.start();
    reload();
}

Theme::~Theme() {
    if (m_roundingProcess.state() != QProcess::NotRunning) {
        m_roundingProcess.kill();
        m_roundingProcess.waitForFinished(1000);
    }
}

void Theme::refreshRounding() {
    if (m_hyprctl.isEmpty() || m_roundingProcess.state() != QProcess::NotRunning)
        return;
    m_roundingProcess.start(m_hyprctl, {"-j", "getoption", "decoration:rounding"});
    m_roundingTimeout.start();
}

QString Theme::readColor(const QString &path, const QString &key) {
    const QHash<QString, QString> palette = readPalette(path);
    const QString value = palette.value(key);
    return value.isEmpty() ? defaultColor(key) : value;
}

QString Theme::defaultColor(const QString &key) {
    return fallbacks().value(key);
}

QString Theme::color(const QString &key) const {
    const QString value = m_colors.value(key);
    return value.isEmpty() ? fallbacks().value(key) : value;
}

// A theme says which side it is on; anything without a mode reads as dark,
// which is Omarchy's default and what the fallback palette is.
bool Theme::isDark() const {
    return m_colors.value("mode", "dark") != "light";
}

// Black or white, whichever reads on the accent (WCAG relative luminance).
QString Theme::accentForeground() const {
    const QColor c(accent());
    auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
    const double luminance = .2126 * linear(c.redF()) + .7152 * linear(c.greenF()) + .0722 * linear(c.blueF());
    return luminance > .179 ? "black" : "white";
}

void Theme::reload() {
    refreshRounding();
    const auto paths = m_watcher.files() + m_watcher.directories();
    if (!paths.isEmpty())
        m_watcher.removePaths(paths);

    // A theme switch replaces symlinks and files, so watch the parents too and
    // re-arm after every change. Watching the nearest existing ancestor means
    // installing Omarchy later works without restarting the app.
    QString ancestor = m_directory;
    while (!QFileInfo::exists(ancestor) && ancestor != "/")
        ancestor = QFileInfo(ancestor).absolutePath();
    QStringList candidates{ancestor, QFileInfo(ancestor).absolutePath(), m_directory,
                           m_directory + "/theme", m_directory + "/theme/colors.toml"};
    candidates.removeDuplicates();
    for (const auto &path : candidates)
        if (QFileInfo::exists(path))
            m_watcher.addPath(path);

    const auto palette = readPalette(m_directory + "/theme/colors.toml");
    if (palette != m_colors) {
        m_colors = palette;
        emit changed();
    }
}
