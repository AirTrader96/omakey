#pragma once

#include <QDateTime>
#include <QFileSystemWatcher>
#include <QObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTimer>
#include <QVariantList>

// omakey's one job: list Hyprland/Omarchy keybindings, let the user rebind or
// add combos with live conflict checking, and write the result as a managed
// block inside ~/.config/hypr/bindings.lua. Writing is atomic and validated
// with hyprctl reload + configerrors, rolling back on any error so a mistake
// can never leave Hyprland without a working config.
//
// The authoritative list of bindings comes from Omarchy's own keybindings
// records (the cache file behind `omarchy menu keybindings`), which resolves
// keycodes to keysyms and localizes descriptions, so the app shows exactly
// what the desktop shows.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList bindings READ bindings NOTIFY bindingsChanged)
    Q_PROPERTY(QVariantList overrides READ overrides NOTIFY overridesChanged)
    Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY profilesChanged)
    Q_PROPERTY(QVariantList backups READ backups NOTIFY backupsChanged)
    Q_PROPERTY(QString activeProfile READ activeProfile NOTIFY profilesChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

public:
    explicit Backend(const QString &bindingsFile = {}, const QString &stateFile = {}, QObject *parent = nullptr);
    ~Backend() override;

    QVariantList bindings() const { return m_bindings; }
    QVariantList overrides() const { return m_overrides; }
    QVariantList apps() const { return m_apps; }
    QVariantList profiles() const;
    QVariantList backups() const;
    QString activeProfile() const { return m_activeProfile; }
    QString status() const { return m_status; }
    bool busy() const { return m_busy; }

    Q_INVOKABLE void reload();
    Q_INVOKABLE QString conflictFor(const QString &combo, const QString &ignoreCombo = {}) const;
    Q_INVOKABLE QVariantMap conflictInfo(const QString &combo) const;
    Q_INVOKABLE QString comboForApp(const QString &appId) const;
    Q_INVOKABLE void saveOverride(const QVariantMap &entry, int index);
    Q_INVOKABLE void saveOverridePair(const QVariantMap &unbind, const QVariantMap &entry, int index);
    Q_INVOKABLE void removeOverride(int index);
    Q_INVOKABLE void resetAll();
    Q_INVOKABLE void exportProfiles(const QString &path);
    Q_INVOKABLE void importProfiles(const QString &path);
    Q_INVOKABLE void importProfilesTrusted(const QString &path);
    Q_INVOKABLE QString defaultProfilesPath() const;
    Q_INVOKABLE void restoreBackup(const QString &id);
    Q_INVOKABLE void saveProfile(const QString &name);
    Q_INVOKABLE void createProfile(const QString &name);
    Q_INVOKABLE void loadProfile(const QString &name);
    Q_INVOKABLE void deleteProfile(const QString &name);
    Q_INVOKABLE void moveProfileUp(const QString &name);
    Q_INVOKABLE void moveProfileDown(const QString &name);
    Q_INVOKABLE void cycleProfile();
    Q_INVOKABLE void ensureDefaultProfile();
    Q_INVOKABLE void startRecording();
    Q_INVOKABLE void stopRecording();

    static int cycleProfileHeadless();
    // Remove omakey's managed block, state and themed icon. Exported profile
    // files live elsewhere and are deliberately left alone.
    static QString uninstall(const QString &bindingsFile = {}, const QString &stateFile = {});

    // ---- testable pure helpers -------------------------------------------
    static QString normalizeCombo(const QString &combo);
    static QString normalizeKey(const QString &key);
    static QStringList splitCombos(const QString &chords);
    static bool isSystemKey(const QString &key);
    static QString luaString(const QString &value);
    static QString keyToXkb(const QString &canonical);
    static QString comboToXkb(const QString &canonicalCombo);
    static QVariantList parseRecords(const QString &text);
    static QString generateBlock(const QVariantList &overrides);
    static QString conflictIn(const QVariantList &bindings, const QString &canon);
    static QVariantList reconcileOverrides(const QVariantList &overrides, const QVariantMap &entry);

signals:
    void bindingsChanged();
    void overridesChanged();
    void appsChanged();
    void profilesChanged();
    void backupsChanged();
    void statusChanged();
    void busyChanged();

private:
    void loadState();
    void loadApps();
    void loadProfiles();
    void ensureManagedBlock();
    void writeSnapshot(const QVariantList &overrides);
    static void pruneSnapshots(const QString &directory, int keep);
    void writeProfiles();
    void syncActiveProfile();
    void applyOverrides(const QVariantList &overrides, bool keepPendingDelete = false);
    void notify(const QString &title, const QString &body);
    void onMenuFinished();
    void scheduleReload();
    void writeStateJson();
    bool writeBlock(QString *error);
    void startValidation();
    void finishValidation(int gen, bool ok, const QString &error);
    void revertPendingNewProfile();
    QString rollbackConfig();
    void ensureValidatedBackup();
    void updateValidatedBackup();
    void importProfilesFrom(const QString &path, bool allowLua);
    void backupProfilesFile();
    void commit();
    void setStatus(const QString &s);
    void setBusy(bool b);

    QString newestRecordsFile() const;

    QString m_bindingsFile;
    QString m_stateFile;
    QString m_profilesFile;
    QString m_snapshotsDir;
    // The History popup asks for backups() from three bindings; rebuild the
    // list only when a snapshot is added, not on every read.
    mutable QVariantList m_backupsCache;
    mutable bool m_backupsDirty = true;
    mutable QDateTime m_backupsCacheMtime;
    QVariantList m_bindings;
    QVariantList m_overrides;
    // The overrides last written to disk. The difference between this and
    // m_overrides is what a pending change would do, and what a snapshot has
    // to capture before that change is applied.
    QVariantList m_applied;
    QVariantList m_apps;
    QVariantList m_profiles;
    QString m_activeProfile;
    QString m_status;
    QString m_menuOutput;
    bool m_busy = false;

    // The write is synchronous (a local file write takes microseconds) but the
    // hyprctl validation that follows it is not: it runs on these two processes
    // so the window keeps painting while Hyprland reloads.
    QProcess m_validateReload;
    QProcess m_validateErrors;
    // A copy of bindings.lua as it was last accepted by Hyprland. Rollback
    // restores this, never an intermediate file that was written but not yet
    // validated.
    QString m_validatedBackup;
    bool m_pendingWrote = false;
    bool m_pendingRestore = false;
    // A killed or superseded process still emits finished, and its signal can
    // arrive after the next attempt has started. Each attempt carries a number
    // so a stale result is ignored instead of settling the wrong change.
    int m_validateGen = 0;
    QString m_pendingProfile;
    // A profile being created starts empty; its list entry is only added once
    // Hyprland accepts the reset, so a failed reset leaves the old profile
    // active and the list untouched.
    QString m_pendingNewProfile;
    QString m_pendingPreviousActive;
    // The profile whose deletion waits for the fallback configuration to pass
    // validation; until then it stays in m_profiles.
    QString m_pendingDeletedProfile;

    QProcess m_menuProcess;
    QTimer m_menuTimeout;
    QFileSystemWatcher m_configWatcher;
    QTimer m_reloadDebounce;
};
