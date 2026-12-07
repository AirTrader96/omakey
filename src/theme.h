#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QProcess>
#include <QTimer>

// Follows the active Omarchy theme live: the whole palette (not just the
// accent), Hyprland's window rounding, and whether the theme is dark or light.
// Every colour falls back to Omarchy's default Tokyo Night values when no theme
// is installed, so the app looks right on a bare system too. Tests construct it
// with a temp directory and a fake hyprctl.
class Theme : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool dark READ isDark NOTIFY changed)
    Q_PROPERTY(QString accent READ accent NOTIFY changed)
    Q_PROPERTY(QString accentForeground READ accentForeground NOTIFY changed)
    Q_PROPERTY(int radius READ radius NOTIFY changed)

    // Backgrounds, darkest to lightest.
    Q_PROPERTY(QString darkerBackground READ darkerBackground NOTIFY changed)
    Q_PROPERTY(QString darkBackground READ darkBackground NOTIFY changed)
    Q_PROPERTY(QString background READ background NOTIFY changed)
    Q_PROPERTY(QString lighterBackground READ lighterBackground NOTIFY changed)

    // Text, dimmest to brightest.
    Q_PROPERTY(QString darkForeground READ darkForeground NOTIFY changed)
    Q_PROPERTY(QString foreground READ foreground NOTIFY changed)
    Q_PROPERTY(QString lightForeground READ lightForeground NOTIFY changed)
    Q_PROPERTY(QString brightForeground READ brightForeground NOTIFY changed)

    // Semantic colours for borders and states.
    Q_PROPERTY(QString selection READ selection NOTIFY changed)
    Q_PROPERTY(QString muted READ muted NOTIFY changed)
    Q_PROPERTY(QString red READ red NOTIFY changed)
    Q_PROPERTY(QString orange READ orange NOTIFY changed)
    Q_PROPERTY(QString yellow READ yellow NOTIFY changed)
    Q_PROPERTY(QString green READ green NOTIFY changed)
    Q_PROPERTY(QString cyan READ cyan NOTIFY changed)
    Q_PROPERTY(QString blue READ blue NOTIFY changed)
    Q_PROPERTY(QString magenta READ magenta NOTIFY changed)

public:
    explicit Theme(const QString &currentDirectory = {}, QObject *parent = nullptr, const QString &hyprctl = {});
    ~Theme() override;

    bool isDark() const;
    QString accent() const { return color("accent"); }
    QString accentForeground() const;
    int radius() const { return m_radius; }

    QString darkerBackground() const { return color("darker_background"); }
    QString darkBackground() const { return color("dark_background"); }
    QString background() const { return color("background"); }
    QString lighterBackground() const { return color("lighter_background"); }

    QString darkForeground() const { return color("dark_foreground"); }
    QString foreground() const { return color("foreground"); }
    QString lightForeground() const { return color("light_foreground"); }
    QString brightForeground() const { return color("bright_foreground"); }

    QString selection() const { return color("selection"); }
    QString muted() const { return color("muted"); }
    QString red() const { return color("red"); }
    QString orange() const { return color("orange"); }
    QString yellow() const { return color("yellow"); }
    QString green() const { return color("green"); }
    QString cyan() const { return color("cyan"); }
    QString blue() const { return color("blue"); }
    QString magenta() const { return color("magenta"); }

    // Read one colour from a colors.toml, falling back to Omarchy's default.
    static QString readColor(const QString &path, const QString &key);
    static QString defaultColor(const QString &key);

signals:
    void changed();

private:
    void reload();
    void refreshRounding();

    QString color(const QString &key) const;

    QString m_directory;
    QHash<QString, QString> m_colors;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QString m_hyprctl;
    int m_radius = 0;
    QProcess m_roundingProcess;
    QTimer m_roundingPoll, m_roundingTimeout;
};
