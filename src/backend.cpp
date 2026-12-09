#include "backend.h"

#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>
#include <cstdio>
#include <unistd.h>

// The environment the subprocesses need: hyprctl and omarchy both talk to the
// running compositor through HYPRLAND_INSTANCE_SIGNATURE. A GUI launched from
// the launcher may not inherit it, so find the newest instance when it is
// missing, the same way omarchy's own scripts do.
static QProcessEnvironment backendEnv() {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (!env.contains("HYPRLAND_INSTANCE_SIGNATURE")) {
        const QDir run(QString("/run/user/%1/hypr").arg(getuid()));
        if (run.exists()) {
            const auto instances = run.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
            if (!instances.isEmpty())
                env.insert("HYPRLAND_INSTANCE_SIGNATURE", instances.first().fileName());
        }
    }
    return env;
}

// Atomically replace `dest` with `tmp`. QFile::rename refuses to overwrite an
// existing destination in Qt 6, so use POSIX rename(), which does it atomically.
static bool atomicReplace(const QString &tmp, const QString &dest) {
    const QByteArray t = QFile::encodeName(tmp);
    const QByteArray d = QFile::encodeName(dest);
    return ::rename(t.constData(), d.constData()) == 0;
}

// Read a JSON object from `path`. Returns false when the file is missing,
// unreadable, or corrupt; a corrupt file is moved aside (not overwritten later)
// so a user can still recover it by hand.
static bool readJsonObject(const QString &path, QJsonObject *out) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    f.close();
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        QFile::rename(path, path + ".corrupt." + QString::number(QDateTime::currentMSecsSinceEpoch()));
        return false;
    }
    *out = doc.object();
    return true;
}

// The Omarchy language code, read the same way the Translator reads it.
static QString desktopLanguage() {
    QFile f(QDir::homePath() + "/.config/omarchy/language");
    if (f.open(QIODevice::ReadOnly)) {
        const QString code = QString::fromUtf8(f.readLine()).trimmed();
        static const QRegularExpression valid("^[a-z]{2,3}(-[A-Za-z]{2})?$");
        if (valid.match(code).hasMatch())
            return code;
    }
    return "en";
}

// Resolve an icon theme name (or absolute path) to an actual file, so QML can
// show it. Searches the active icon theme plus common fallbacks across all the
// usual categories, so a desktop entry's Icon= resolves to a real file even for
// non-hicolor themes (Yaru, Adwaita, Papirus, …) and for icons installed later.
static QString resolveIconPath(const QString &name) {
    if (name.isEmpty())
        return QString();
    if (name.startsWith('/'))
        return name;

    const QStringList exts{"svg", "png", "xpm"};
    const QStringList sizes{"scalable", "256x256", "128x128", "96x96", "64x64", "48x48",
                            "48x48@2x", "32x32", "24x24", "22x22", "16x16"};
    const QStringList cats{"apps", "actions", "places", "categories", "devices",
                           "mimetypes", "emblems", "status", "legacy", "panel"};

    // Active theme first, then common fallbacks (order matters: first hit wins).
    QStringList roots;
    const QString theme = QIcon::themeName();
    const QStringList searchPaths = QIcon::themeSearchPaths();
    if (!theme.isEmpty()) {
        for (const QString &sp : searchPaths)
            roots << sp + "/" + theme;
        // Icon themes often inherit from a parent of the same family.
        if (theme.contains('-'))
            roots << "/usr/share/icons/" + theme.section('-', 0, 0);
    }
    roots << "/usr/share/icons/hicolor"
          << QDir::homePath() + "/.local/share/icons/hicolor"
          << "/usr/share/icons/Adwaita"
          << "/usr/share/icons/Yaru"
          << "/usr/share/icons/Papirus"
          << "/usr/share/pixmaps";

    for (const QString &root : roots) {
        for (const QString &size : sizes) {
            for (const QString &cat : cats) {
                for (const QString &ext : exts) {
                    const QString p = root + "/" + size + "/" + cat + "/" + name + "." + ext;
                    if (QFileInfo::exists(p))
                        return p;
                }
            }
        }
    }
    // Flat pixmaps / legacy layout as a last resort.
    for (const QString &ext : exts) {
        const QString p = "/usr/share/pixmaps/" + name + "." + ext;
        if (QFileInfo::exists(p))
            return p;
    }
    return QString();
}

Backend::Backend(const QString &bindingsFile, const QString &stateFile, QObject *parent)
    : QObject(parent),
      m_bindingsFile(bindingsFile.isEmpty() ? QDir::homePath() + "/.config/hypr/bindings.lua" : bindingsFile),
      m_stateFile(stateFile.isEmpty() ? QDir::homePath() + "/.local/state/omakey/overrides.json" : stateFile),
      m_profilesFile(QDir::homePath() + "/.local/state/omakey/profiles.json"),
      m_snapshotsDir(QFileInfo(m_stateFile.isEmpty()
                                   ? QDir::homePath() + "/.local/state/omakey/overrides.json"
                                   : m_stateFile).absolutePath() + "/snapshots") {
    m_menuProcess.setProcessEnvironment(backendEnv());
    m_menuTimeout.setSingleShot(true);
    m_menuTimeout.setInterval(20000);
    connect(&m_menuTimeout, &QTimer::timeout, &m_menuProcess, &QProcess::kill);
    connect(&m_menuProcess, &QProcess::finished, this, [this](int, QProcess::ExitStatus) {
        onMenuFinished();
    });
    // A failed launch never emits finished, so fall back to any cached records
    // here too; otherwise the UI would stay stuck on "Loading…".
    connect(&m_menuProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart) {
            m_menuOutput.clear();
            onMenuFinished();
        }
    });

    // Validation runs as two short lived hyprctl calls, chained: reload first,
    // then configerrors. A hung hyprctl must not leave the window busy forever,
    // so startValidation() schedules a one-shot watchdog that is bound to that
    // attempt's generation.
    connect(&m_validateReload, &QProcess::finished, this, [this](int, QProcess::ExitStatus status) {
        const int gen = m_validateReload.property("omakeyGen").toInt();
        if (gen != m_validateGen)
            return;
        const QString out = QString::fromUtf8(m_validateReload.readAllStandardOutput()) +
                            QString::fromUtf8(m_validateReload.readAllStandardError());
        if (status != QProcess::NormalExit || out.trimmed().toLower() != "ok") {
            finishValidation(gen, false, out.trimmed().isEmpty() ? tr("hyprctl reload failed") : out.trimmed());
            return;
        }
        m_validateErrors.setProperty("omakeyGen", gen);
        m_validateErrors.setProcessEnvironment(backendEnv());
        m_validateErrors.start("hyprctl", {"configerrors"});
    });
    connect(&m_validateReload, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart)
            finishValidation(m_validateGen, false, tr("hyprctl not found"));
    });
    connect(&m_validateErrors, &QProcess::finished, this, [this](int, QProcess::ExitStatus status) {
        const int gen = m_validateErrors.property("omakeyGen").toInt();
        if (gen != m_validateGen)
            return;
        const QString out = QString::fromUtf8(m_validateErrors.readAllStandardOutput()) +
                            QString::fromUtf8(m_validateErrors.readAllStandardError());
        if (status != QProcess::NormalExit) {
            finishValidation(gen, false, tr("hyprctl configerrors failed"));
            return;
        }
        if (!out.trimmed().isEmpty()) {
            finishValidation(gen, false, out.trimmed());
            return;
        }
        finishValidation(gen, true, QString());
    });
    connect(&m_validateErrors, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart)
            finishValidation(m_validateGen, false, tr("hyprctl not found"));
    });

    // Auto-refresh the list when the config changes underneath us — another
    // tool writes bindings.lua, a package adds a binding, or the user edits by
    // hand. The debounce coalesces bursts (a save writes several files) and
    // re-arms if a change lands while a reload is already running.
    m_reloadDebounce.setSingleShot(true);
    m_reloadDebounce.setInterval(500);
    connect(&m_reloadDebounce, &QTimer::timeout, this, &Backend::reload);

    const QString configDir = QFileInfo(m_bindingsFile).absolutePath();
    if (QFileInfo::exists(configDir))
        m_configWatcher.addPath(configDir);
    if (QFileInfo::exists(m_bindingsFile))
        m_configWatcher.addPath(m_bindingsFile);
    connect(&m_configWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &) {
        scheduleReload();
    });
    connect(&m_configWatcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &) {
        scheduleReload();
    });

    loadState();
    loadApps();
    loadProfiles();
    ensureValidatedBackup();
    ensureManagedBlock();
}

Backend::~Backend() {
    // The validation processes outlive a single call, so they have to be
    // stopped rather than left running into the destructor. Their finished()
    // handlers run synchronously from waitForFinished(), so invalidate the
    // attempt first: otherwise a killed validation is reported as a failure and
    // rollbackConfig() runs during destruction, reverting a change the user
    // just made (this is what broke the headless --cycle-profile path).
    ++m_validateGen;
    for (QProcess *p : {&m_validateReload, &m_validateErrors}) {
        if (p->state() != QProcess::NotRunning) {
            p->kill();
            p->waitForFinished(1000);
        }
    }
    if (m_menuProcess.state() != QProcess::NotRunning) {
        m_menuProcess.kill();
        m_menuProcess.waitForFinished(1000);
    }
}

// Make sure the managed block (which registers the recording submap) exists in
// bindings.lua even before the user's first save, so recording works right away.
void Backend::ensureManagedBlock() {
    QFile f(m_bindingsFile);
    if (!f.open(QIODevice::ReadOnly))
        return;
    // Match the full managed marker, not the bare "-- omakey:begin" prefix, so a
    // user's own comment cannot be mistaken for our block.
    const bool hasBlock = QString::fromUtf8(f.readAll()).contains("-- omakey:begin (managed by omakey");
    f.close();
    if (hasBlock)
        return;
    applyOverrides(m_overrides);
}

void Backend::loadApps() {
    const QString lang = desktopLanguage();
    const QStringList dirs{QDir::homePath() + "/.local/share/applications", "/usr/share/applications"};
    QStringList seen;
    for (const QString &dir : dirs) {
        QDir d(dir);
        const auto entries = d.entryInfoList({"*.desktop"}, QDir::Files, QDir::Name);
        for (const QFileInfo &fi : entries) {
            const QString id = fi.completeBaseName();
            if (seen.contains(id))
                continue;

            QFile f(fi.absoluteFilePath());
            if (!f.open(QIODevice::ReadOnly))
                continue;
            const QStringList lines = QString::fromUtf8(f.readAll()).split('\n');
            QString name, fallbackName, icon, exec;
            bool hidden = false;
            // The desktop spec uses Name[xx_YY]= (underscore), but many files use
            // the non-standard Name[xx-YY]= (hyphen); accept both.
            const QString langKey = "Name[" + lang + "]=";
            const QString langKeyU = "Name[" + QString(lang).replace('-', '_') + "]=";
            for (QString line : lines) {
                line = line.trimmed();
                // Action sections define extra menu items, not the app itself.
                if (line.startsWith('[') && line != "[Desktop Entry]")
                    break;
                if (line.startsWith("NoDisplay=true") || line.startsWith("Hidden=true")) { hidden = true; break; }
                if (line.startsWith("Name="))
                    fallbackName = line.mid(5);
                else if (line.startsWith(langKey) || line.startsWith(langKeyU))
                    name = line.mid(langKey.size());
                else if (line.startsWith("Icon="))
                    icon = line.mid(5);
                else if (line.startsWith("Exec=") && exec.isEmpty())
                    exec = line.mid(5).section(' ', 0, 0);
            }
            if (hidden)
                continue;
            if (name.isEmpty())
                name = fallbackName;
            if (name.isEmpty() || exec.isEmpty())
                continue;

            QVariantMap m;
            m.insert("id", id);
            m.insert("name", name);
            m.insert("exec", exec);
            m.insert("desktop", fi.absoluteFilePath());
            m.insert("icon", resolveIconPath(icon));
            m_apps.append(m);
            seen.append(id);
        }
    }
    std::sort(m_apps.begin(), m_apps.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("name").toString().compare(b.toMap().value("name").toString(), Qt::CaseInsensitive) < 0;
    });
    emit appsChanged();
}

void Backend::scheduleReload() {
    m_reloadDebounce.start();
}

void Backend::onMenuFinished() {
    m_menuTimeout.stop();
    m_menuOutput = QString::fromUtf8(m_menuProcess.readAllStandardOutput());

    // Prefer the records cache the menu refreshes as a side effect; it
    // carries the dispatcher and argument for each binding. Fall back to
    // the plain --print output (chords and description only) when there is
    // no cache, in which case rebinding is simply not offered.
    QString text;
    const QString recFile = newestRecordsFile();
    if (!recFile.isEmpty()) {
        QFile f(recFile);
        if (f.open(QIODevice::ReadOnly))
            text = QString::fromUtf8(f.readAll());
    }
    if (text.trimmed().isEmpty())
        text = m_menuOutput;

    m_bindings = parseRecords(text);
    emit bindingsChanged();
    setStatus(m_bindings.isEmpty() ? tr("No bindings found") : tr("%n bindings", "", m_bindings.size()));
    setBusy(false);
}

void Backend::setStatus(const QString &s) {
    if (m_status == s)
        return;
    m_status = s;
    emit statusChanged();
}

void Backend::setBusy(bool b) {
    if (m_busy == b)
        return;
    m_busy = b;
    emit busyChanged();
}

void Backend::reload() {
    if (m_busy) {
        // A reload is in flight; retry shortly so a change that arrived during
        // it is not lost.
        m_reloadDebounce.start();
        return;
    }
    setBusy(true);
    setStatus(tr("Loading…"));
    m_menuOutput.clear();

    const QString omarchy = QStandardPaths::findExecutable("omarchy");
    if (omarchy.isEmpty()) {
        // No Omarchy on PATH: still try to read an existing cache file.
        onMenuFinished();
        return;
    }
    m_menuProcess.start(omarchy, {"menu", "keybindings", "--print"});
    m_menuTimeout.start();
}

QString Backend::newestRecordsFile() const {
    const QDir dir(QDir::homePath() + "/.cache/omarchy");
    QStringList files;
    for (const QFileInfo &info : dir.entryInfoList({"keybindings-*.records"}, QDir::Files, QDir::Time))
        files << info.absoluteFilePath();
    return files.isEmpty() ? QString() : files.first();
}

void Backend::loadState() {
    QJsonObject root;
    if (readJsonObject(m_stateFile, &root))
        m_overrides = root.value("overrides").toArray().toVariantList();
    // What is on disk now, so the first change knows what it replaced.
    m_applied = m_overrides;
    emit overridesChanged();
}

void Backend::writeStateJson() {
    QDir().mkpath(QFileInfo(m_stateFile).absolutePath());
    QJsonObject root;
    root.insert("overrides", QJsonArray::fromVariantList(m_overrides));

    QFile tmp(m_stateFile + ".tmp");
    if (!tmp.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    tmp.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    tmp.close();
    atomicReplace(tmp.fileName(), m_stateFile);
}

// ---- snapshots ----------------------------------------------------------
//
// A snapshot is the overrides list as it was *before* a change. Restoring one
// re-applies that list through the same validated write path as any other
// change, so it gets the usual backup and rollback and can never leave
// Hyprland with a configuration that does not load. Files are named by
// millisecond timestamp, so "newest first" is a reverse name sort.

void Backend::pruneSnapshots(const QString &directory, int keep) {
    const QFileInfoList files =
        QDir(directory).entryInfoList({"*.json"}, QDir::Files, QDir::Name | QDir::Reversed);
    for (int i = keep; i < files.size(); ++i)
        QFile::remove(files[i].absoluteFilePath());
}

// A snapshot is written by us, but it can still be truncated by a crash or
// edited by hand. Nothing is restored unless it parses as an object with an
// overrides array; otherwise an empty/corrupt file would silently wipe every
// override instead of being rejected.
static bool readSnapshot(const QString &path, QVariantList *overrides, QString *when = nullptr) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    QJsonParseError parse{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &parse);
    f.close();
    if (parse.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    const QJsonObject root = doc.object();
    const QJsonValue value = root.value("overrides");
    if (!value.isArray())
        return false;
    *overrides = value.toArray().toVariantList();
    if (when)
        *when = root.value("when").toString();
    return true;
}

void Backend::writeSnapshot(const QVariantList &overrides) {
    QDir().mkpath(m_snapshotsDir);

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QJsonObject root;
    root.insert("when", QString::number(now));
    root.insert("overrides", QJsonArray::fromVariantList(overrides));

    // Millisecond names collide when two saves land in the same millisecond;
    // add a suffix instead of overwriting the earlier snapshot.
    QString base = m_snapshotsDir + "/" + QString::number(now);
    for (int suffix = 1; QFileInfo::exists(base + ".json"); ++suffix)
        base = m_snapshotsDir + "/" + QString::number(now) + "-" + QString::number(suffix);

    QSaveFile out(base + ".json");
    if (!out.open(QIODevice::WriteOnly))
        return;
    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (out.write(data) != data.size() || !out.commit()) {
        out.cancelWriting();
        return;
    }

    pruneSnapshots(m_snapshotsDir, 20);
    m_backupsDirty = true;
    emit backupsChanged();
}

QVariantList Backend::backups() const {
    // Another omakey process (the headless --cycle-profile keybinding) can add
    // a snapshot while this window is open, so trust the directory's mtime as
    // well as our own write flag.
    const QFileInfo dirInfo(m_snapshotsDir);
    const QDateTime dirMtime = dirInfo.exists() ? dirInfo.lastModified() : QDateTime();
    if (!m_backupsDirty && dirMtime == m_backupsCacheMtime)
        return m_backupsCache;

    QVariantList view;
    const QFileInfoList files =
        QDir(m_snapshotsDir).entryInfoList({"*.json"}, QDir::Files, QDir::Name | QDir::Reversed);
    for (const QFileInfo &fi : files) {
        QVariantList overrides;
        QString when;
        if (!readSnapshot(fi.absoluteFilePath(), &overrides, &when))
            continue;

        QVariantMap item;
        item.insert("id", fi.completeBaseName());
        item.insert("when", when);
        item.insert("count", overrides.size());
        view.append(item);
    }

    m_backupsCache = view;
    m_backupsCacheMtime = dirMtime;
    m_backupsDirty = false;
    return m_backupsCache;
}

void Backend::restoreBackup(const QString &id) {
    const QString path = m_snapshotsDir + "/" + QFileInfo(id).completeBaseName() + ".json";
    QVariantList restored;
    if (!readSnapshot(path, &restored)) {
        setStatus(tr("Error: %1").arg(tr("Backup is damaged or missing")));
        return;
    }

    // applyOverrides snapshots the state this restore replaces, so a restore is
    // itself undoable; finishValidation reports the outcome. A pending profile
    // switch or deletion must not survive into this attempt: only one of the
    // three outcomes may settle it.
    m_pendingProfile.clear();
    m_pendingDeletedProfile.clear();
    m_pendingRestore = true;
    applyOverrides(restored);
}

// ---- profiles -----------------------------------------------------------

QVariantList Backend::profiles() const {
    QVariantList view;
    for (const QVariant &v : m_profiles) {
        const QVariantMap p = v.toMap();
        QVariantMap item;
        item.insert("name", p.value("name").toString());
        item.insert("count", p.value("overrides").toList().size());
        item.insert("active", p.value("name").toString() == m_activeProfile);
        view.append(item);
    }
    return view;
}

void Backend::loadProfiles() {
    QJsonObject root;
    if (!readJsonObject(m_profilesFile, &root)) {
        emit profilesChanged();
        return;
    }
    m_activeProfile = root.value("active").toString();
    m_profiles = root.value("profiles").toArray().toVariantList();
    emit profilesChanged();
}

void Backend::writeProfiles() {
    QDir().mkpath(QFileInfo(m_profilesFile).absolutePath());
    QJsonObject root;
    root.insert("active", m_activeProfile);
    QJsonArray arr;
    for (const QVariant &v : m_profiles) {
        const QVariantMap p = v.toMap();
        QJsonObject o;
        o.insert("name", p.value("name").toString());
        o.insert("overrides", QJsonArray::fromVariantList(p.value("overrides").toList()));
        arr.append(o);
    }
    root.insert("profiles", arr);

    QFile tmp(m_profilesFile + ".tmp");
    if (!tmp.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    tmp.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    tmp.close();
    atomicReplace(tmp.fileName(), m_profilesFile);
}

void Backend::notify(const QString &title, const QString &body) {
    // Fire-and-forget so a slow notification daemon never freezes the UI.
    QProcess::startDetached("notify-send", {"--app-name=Omakey", title, body});
}

// Apply a change: snapshot what it replaces, write the file, then validate it
// without blocking. The outcome arrives in finishValidation(), which is also
// where the state file, the active profile and the status line are settled, so
// there is exactly one place that decides whether a change "happened".
void Backend::applyOverrides(const QVariantList &overrides, bool keepPendingDelete) {
    if (!keepPendingDelete)
        m_pendingDeletedProfile.clear();
    if (m_applied != overrides)
        writeSnapshot(m_applied);
    m_overrides = overrides;
    emit overridesChanged();

    // A newer change supersedes a validation still in flight: stop it so its
    // outcome cannot overwrite the one being applied now. The attempt number
    // moves first, because kill() can deliver the old finished signal while
    // waiting below, and it must not settle the change being applied.
    ++m_validateGen;
    for (QProcess *p : {&m_validateReload, &m_validateErrors}) {
        if (p->state() != QProcess::NotRunning) {
            p->kill();
            // start() refuses to run while the old process is still alive, so
            // wait for it to actually go before reusing the object.
            p->waitForFinished(1000);
        }
    }

    setBusy(true);
    setStatus(tr("Applying…"));

    QString error;
    if (!writeBlock(&error)) {
        m_overrides = m_applied;
        m_pendingProfile.clear();
        m_pendingDeletedProfile.clear();
        m_pendingRestore = false;
        m_pendingWrote = false;
        revertPendingNewProfile();
        emit overridesChanged();
        setStatus(tr("Error: %1").arg(error));
        setBusy(false);
        return;
    }
    if (!m_pendingWrote) {
        // Nothing on disk changed, so there is nothing to validate.
        finishValidation(m_validateGen, true, QString());
        return;
    }
    startValidation();
}

void Backend::startValidation() {
    ++m_validateGen;
    const int gen = m_validateGen;

    // Bound to this attempt: a queued timeout from an older attempt compares
    // its captured generation and returns instead of killing this one.
    QTimer::singleShot(15000, this, [this, gen] {
        if (gen != m_validateGen)
            return;
        // Invalidate the attempt before killing, so the killed processes'
        // finished() handlers cannot settle it a second time.
        ++m_validateGen;
        m_validateReload.kill();
        m_validateErrors.kill();
        finishValidation(gen + 1, false, tr("hyprctl did not answer"));
    });

    m_validateReload.setProperty("omakeyGen", gen);
    m_validateReload.setProcessEnvironment(backendEnv());
    m_validateReload.start("hyprctl", {"reload"});
}

// Keep a copy of bindings.lua as it was last accepted by Hyprland. Rollback
// restores that copy, never the intermediate file a superseded write left
// behind: with asynchronous validation, two saves can overlap, and the second
// backup is a copy of the first (not yet validated) write.
void Backend::ensureValidatedBackup() {
    m_validatedBackup = m_bindingsFile + ".omakey.validated";
    updateValidatedBackup();
}

void Backend::updateValidatedBackup() {
    if (m_validatedBackup.isEmpty())
        m_validatedBackup = m_bindingsFile + ".omakey.validated";

    if (!QFileInfo::exists(m_bindingsFile)) {
        QFile::remove(m_validatedBackup);
        return;
    }

    const QString tmp = m_validatedBackup + ".tmp";
    QFile::remove(tmp);
    if (QFile::copy(m_bindingsFile, tmp) && atomicReplace(tmp, m_validatedBackup))
        return;
    QFile::remove(tmp);
}

// Put the last validated file back and reload it. Only the error path pays for
// the blocking reload, so the happy path never stalls the window. The restore
// itself is copy-to-temp then rename: if the copy fails the live config is left
// untouched instead of being deleted first.
QString Backend::rollbackConfig() {
    if (!m_pendingWrote)
        return QString();

    QString error;
    if (QFileInfo::exists(m_validatedBackup)) {
        const QString tmp = m_bindingsFile + ".omakey.rollback.tmp";
        QFile::remove(tmp);
        if (!QFile::copy(m_validatedBackup, tmp)) {
            error = tr("Cannot restore %1").arg(m_bindingsFile);
        } else if (!atomicReplace(tmp, m_bindingsFile)) {
            QFile::remove(tmp);
            error = tr("Cannot restore %1").arg(m_bindingsFile);
        }
    } else if (QFileInfo::exists(m_bindingsFile)
               && !QFile::remove(m_bindingsFile)) {
        error = tr("Cannot remove %1").arg(m_bindingsFile);
    }

    if (!error.isEmpty())
        return error;

    QProcess restore;
    restore.setProcessEnvironment(backendEnv());
    restore.start("hyprctl", {"reload"});
    restore.waitForFinished(8000);
    m_pendingWrote = false;
    return QString();
}

// Undo a profile creation that never reached Hyprland. The empty profile is
// not in the list yet; only the in-memory active name changed when it was
// staged, so restoring the previous name is enough to leave every profile as
// it was.
void Backend::revertPendingNewProfile() {
    if (m_pendingNewProfile.isEmpty())
        return;
    m_pendingNewProfile.clear();
    m_activeProfile = m_pendingPreviousActive;
    m_pendingPreviousActive.clear();
    emit profilesChanged();
}

void Backend::finishValidation(int gen, bool ok, const QString &error) {
    // A killed, timed-out or superseded process still reports an outcome; only
    // the attempt that is current may settle it.
    if (gen != m_validateGen)
        return;
    // Settle this attempt for good: a late watchdog or a killed process's
    // finished() signal now carries an older generation and is ignored.
    ++m_validateGen;

    if (!ok) {
        const QString rollbackError = rollbackConfig();
        m_overrides = m_applied;
        m_pendingProfile.clear();
        m_pendingDeletedProfile.clear();
        m_pendingRestore = false;
        revertPendingNewProfile();
        emit overridesChanged();
        setStatus(rollbackError.isEmpty()
                      ? tr("Error: %1").arg(error)
                      : tr("Error: %1. Rollback failed: %2").arg(error, rollbackError));
        setBusy(false);
        return;
    }

    m_applied = m_overrides;
    m_pendingWrote = false;
    updateValidatedBackup();
    writeStateJson();

    if (!m_pendingDeletedProfile.isEmpty()) {
        const QString deleted = m_pendingDeletedProfile;
        m_pendingDeletedProfile.clear();
        for (int i = m_profiles.size() - 1; i >= 0; --i)
            if (m_profiles[i].toMap().value("name").toString() == deleted)
                m_profiles.removeAt(i);
    }

    if (!m_pendingNewProfile.isEmpty()) {
        const QString created = m_pendingNewProfile;
        m_pendingNewProfile.clear();
        m_pendingPreviousActive.clear();
        QVariantMap profile;
        profile.insert("name", created);
        profile.insert("overrides", m_overrides);
        m_profiles.append(profile);
    }

    if (!m_pendingProfile.isEmpty()) {
        const QString name = m_pendingProfile;
        m_pendingProfile.clear();
        m_activeProfile = name;
        writeProfiles();
        emit profilesChanged();
        notify("Omakey", tr("Profile switched: %1").arg(name));
    } else {
        syncActiveProfile();
    }

    setStatus(m_pendingRestore ? tr("Backup restored") : tr("Changes applied"));
    m_pendingRestore = false;
    setBusy(false);
    scheduleReload();
}

// Create the baseline profile from the user's current configuration the first
// time the Profiles UI is opened, so there is always a "Default" to return to.
// It only snapshots omakey's own overrides; bindings.lua and other tools'
// blocks are left untouched.
void Backend::ensureDefaultProfile() {
    if (!m_profiles.isEmpty())
        return;
    QVariantMap profile;
    profile.insert("name", "Default");
    profile.insert("overrides", m_overrides);
    m_profiles.append(profile);
    m_activeProfile = "Default";
    writeProfiles();
    emit profilesChanged();
}

void Backend::saveProfile(const QString &name) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return;
    QVariantMap profile;
    profile.insert("name", trimmed);
    profile.insert("overrides", m_overrides);

    bool replaced = false;
    for (int i = 0; i < m_profiles.size(); ++i) {
        if (m_profiles[i].toMap().value("name").toString() == trimmed) {
            m_profiles[i] = profile;
            replaced = true;
            break;
        }
    }
    if (!replaced)
        m_profiles.append(profile);
    m_activeProfile = trimmed;
    writeProfiles();
    emit profilesChanged();
    notify("Omakey", tr("Profile saved: %1").arg(trimmed));
}

// Create a profile that starts from Omarchy's defaults rather than copying the
// profile in use. The current profile is synced first so its settings stay
// exactly as configured; only then is the new profile's empty override list
// applied. The list entry appears after validation, so a rejected reset leaves
// the previous profile active and still in the list.
void Backend::createProfile(const QString &name) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return;

    if (m_profiles.isEmpty())
        ensureDefaultProfile();

    for (const QVariant &v : m_profiles) {
        if (v.toMap().value("name").toString() == trimmed) {
            // Names are identities; asking for one that exists switches to it
            // instead of creating a duplicate.
            loadProfile(trimmed);
            return;
        }
    }

    syncActiveProfile();
    m_pendingNewProfile = trimmed;
    m_pendingPreviousActive = m_activeProfile;
    m_pendingProfile = trimmed;
    m_pendingRestore = false;
    // Stage the new active name before applying the empty overrides so the
    // success branch writes the profile rather than syncing the old one.
    m_activeProfile = trimmed;
    applyOverrides({});
}

void Backend::loadProfile(const QString &name) {
    for (const QVariant &v : m_profiles) {
        const QVariantMap p = v.toMap();
        if (p.value("name").toString() == name) {
            // The switch is confirmed in finishValidation once Hyprland has
            // accepted the configuration, so a failed switch never shows the
            // new profile as active.
            m_pendingProfile = name;
            m_pendingRestore = false;
            applyOverrides(p.value("overrides").toList());
            return;
        }
    }
}

void Backend::deleteProfile(const QString &name) {
    int index = -1;
    for (int i = 0; i < m_profiles.size(); ++i) {
        if (m_profiles[i].toMap().value("name").toString() == name) {
            index = i;
            break;
        }
    }
    if (index < 0)
        return;
    // The baseline profile is what everything else can fall back to.
    if (name == "Default")
        return;

    const bool wasActive = (m_activeProfile == name);

    if (!wasActive) {
        m_profiles.removeAt(index);
        writeProfiles();
        emit profilesChanged();
        return;
    }

    // The active profile is going away, so its configuration must stop being
    // the live one: fall back to the profile above it (or the one that took its
    // place) and actually apply it, so the check mark and Hyprland agree. A
    // profile left "active" in name only would show no check mark at all and
    // keep bindings that belong to a profile the user just deleted.
    //
    // The deletion itself is staged: the profile stays in m_profiles until the
    // fallback configuration passes validation. If it fails, nothing was
    // removed and the list stays consistent with the file on disk.
    if (m_profiles.size() == 1) {
        m_profiles.clear();
        m_activeProfile.clear();
        writeProfiles();
        emit profilesChanged();
        // Keep the current bindings as the new baseline rather than leaving the
        // app with no profile at all.
        ensureDefaultProfile();
        return;
    }

    // With the deleted profile still in the list, the fallback is the previous
    // one, or the next one when the first profile is being deleted.
    const int fallbackIndex = index > 0 ? index - 1 : 1;
    const QVariantMap fallback = m_profiles[fallbackIndex].toMap();
    m_pendingDeletedProfile = name;
    m_pendingProfile = fallback.value("name").toString();
    m_pendingRestore = false;
    applyOverrides(fallback.value("overrides").toList(), true);
}

void Backend::moveProfileUp(const QString &name) {
    for (int i = 1; i < m_profiles.size(); ++i) {
        if (m_profiles[i].toMap().value("name").toString() == name) {
            m_profiles.swapItemsAt(i, i - 1);
            writeProfiles();
            emit profilesChanged();
            return;
        }
    }
}

void Backend::moveProfileDown(const QString &name) {
    for (int i = 0; i < m_profiles.size() - 1; ++i) {
        if (m_profiles[i].toMap().value("name").toString() == name) {
            m_profiles.swapItemsAt(i, i + 1);
            writeProfiles();
            emit profilesChanged();
            return;
        }
    }
}

// Keep the active profile's stored overrides in sync with the live m_overrides
// after the user rebinds, adds, removes, or resets a binding. Without this, a
// change made while a profile is active is not persisted into that profile, so
// switching away and back would lose it (and the count would stay stale).
void Backend::syncActiveProfile() {
    if (m_activeProfile.isEmpty())
        return;
    for (int i = 0; i < m_profiles.size(); ++i) {
        QVariantMap p = m_profiles[i].toMap();
        if (p.value("name").toString() == m_activeProfile) {
            p.insert("overrides", m_overrides);
            m_profiles[i] = p;
            writeProfiles();
            emit profilesChanged();
            return;
        }
    }
}

void Backend::cycleProfile() {
    if (m_profiles.size() < 2) {
        notify("Omakey", tr("No other profile to switch to"));
        return;
    }
    int idx = -1;
    for (int i = 0; i < m_profiles.size(); ++i) {
        if (m_profiles[i].toMap().value("name").toString() == m_activeProfile) {
            idx = i;
            break;
        }
    }
    const int next = (idx + 1) % m_profiles.size();
    loadProfile(m_profiles[next].toMap().value("name").toString());
}

QString Backend::uninstall(const QString &bindingsFile, const QString &stateFile) {
    const QString bindings = bindingsFile.isEmpty()
        ? QDir::homePath() + "/.config/hypr/bindings.lua" : bindingsFile;
    const QString state = stateFile.isEmpty()
        ? QDir::homePath() + "/.local/state/omakey/overrides.json" : stateFile;

    // Strip only our full managed marker; a user's own "-- omakey:begin"
    // comment must not be mistaken for the block.
    const QString beginMarker = "-- omakey:begin (managed by omakey";
    const QString endMarker = "-- omakey:end";
    QFile in(bindings);
    if (in.exists()) {
        if (!in.open(QIODevice::ReadOnly))
            return QStringLiteral("Cannot read %1").arg(bindings);
        const QString content = QString::fromUtf8(in.readAll());
        in.close();
        const int begin = content.indexOf(beginMarker);
        if (begin >= 0) {
            const int end = content.indexOf(endMarker, begin);
            if (end < 0)
                return QStringLiteral("Managed block in %1 has no end marker").arg(bindings);
            QString tail = content.mid(end + endMarker.length());
            if (tail.startsWith('\n'))
                tail.remove(0, 1);
            const QString updated = content.left(begin) + tail;
            QSaveFile out(bindings);
            if (!out.open(QIODevice::WriteOnly))
                return QStringLiteral("Cannot write %1").arg(bindings);
            out.write(updated.toUtf8());
            if (!out.commit())
                return QStringLiteral("Cannot replace %1").arg(bindings);
        }
    }

    // Backups and staging files next to the config belong to the app too.
    const QDir configDir(QFileInfo(bindings).absolutePath());
    const QString backupPattern = QFileInfo(bindings).fileName() + ".omakey.*";
    for (const QFileInfo &fi : configDir.entryInfoList({backupPattern}, QDir::Files))
        QFile::remove(fi.absoluteFilePath());

    // Profiles, changes, history and snapshots all live under the state dir.
    // Exported profile files are outside it and are deliberately untouched.
    QDir stateDir(QFileInfo(state).absolutePath());
    if (stateDir.exists() && !stateDir.removeRecursively())
        return QStringLiteral("Cannot remove %1").arg(stateDir.absolutePath());

    // Remove the themed icon overlay and the rendered copy/link Omarchy made.
    const QDir overlays(QDir::homePath() + "/.config/omarchy/icons");
    for (const QFileInfo &entry : overlays.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFile::remove(entry.absoluteFilePath() + "/omakey.svg.tpl");
        QDir().rmdir(entry.absoluteFilePath()); // succeeds only if now empty
    }
    QFile::remove(QDir::homePath() + "/.local/state/omarchy/current/icons/omakey.svg");
    QFile::remove(QDir::homePath() + "/.local/share/icons/hicolor/scalable/apps/omakey.svg");

    // Ask Omarchy to redraw the icon set so the shell also drops its cached
    // copy; with no omakey template left, this removes the icon everywhere.
    const QString iconTool = QStandardPaths::findExecutable("omarchy-theme-set-icons");
    if (!iconTool.isEmpty()) {
        QProcess icons;
        icons.setProcessEnvironment(backendEnv());
        icons.start(iconTool, {});
        icons.waitForFinished(5000);
    }

    // Put the restored Omarchy defaults into effect immediately.
    QProcess reload;
    reload.setProcessEnvironment(backendEnv());
    reload.start("hyprctl", {"reload"});
    reload.waitForFinished(3000);

    return QString();
}

int Backend::cycleProfileHeadless() {
    Backend backend;
    if (backend.m_profiles.size() < 2)
        return 0;

    // The switch is applied asynchronously (hyprctl reload + configerrors) and
    // is only persisted in finishValidation(). A headless run has no event loop
    // of its own, so run one here until the attempt settles; otherwise the
    // process returns, the destructor kills the validation, and the profile
    // switch is silently lost.
    QEventLoop loop;
    QObject::connect(&backend, &Backend::busyChanged, &loop, [&backend, &loop] {
        if (!backend.busy())
            loop.quit();
    });
    QTimer::singleShot(20000, &loop, &QEventLoop::quit);

    backend.cycleProfile();
    if (backend.busy())
        loop.exec();
    return 0;
}

// Enter the recording submap so Hyprland stops firing its global binds and
// passes the keys to omakey while a combination is being captured. The submap
// is registered by the managed block in bindings.lua.
void Backend::startRecording() {
    QProcess p;
    p.setProcessEnvironment(backendEnv());
    p.start("hyprctl", {"dispatch", "hl.dsp.submap('omakey_recording')"});
    p.waitForFinished(500);
}

void Backend::stopRecording() {
    QProcess p;
    p.setProcessEnvironment(backendEnv());
    p.start("hyprctl", {"dispatch", "hl.dsp.submap('reset')"});
    p.waitForFinished(500);
}

// ---- combo normalization ------------------------------------------------

QString Backend::normalizeKey(const QString &key) {
    const QString t = key.trimmed();
    if (t.isEmpty())
        return QString();
    const QString lower = t.toLower();
    // Keysyms like XF86… and the code:/mouse:/switch: names are case-sensitive
    // and must be kept exactly as written.
    if (lower.startsWith("code:") || lower.startsWith("mouse:") || lower.startsWith("switch:") ||
        lower.startsWith("xf86"))
        return t;

    const QString u = t.toUpper();
    if (u == "~" || u == "`") return "GRAVE";
    if (u == ",") return "COMMA";
    if (u == ".") return "PERIOD";
    if (u == "-") return "MINUS";
    if (u == "=") return "EQUAL";
    if (u == "/") return "SLASH";
    if (u == ";") return "SEMICOLON";
    if (u == "'") return "APOSTROPHE";
    if (u == "[") return "BRACKETLEFT";
    if (u == "]") return "BRACKETRIGHT";
    if (u == "\\") return "BACKSLASH";
    if (u == "ENTER") return "RETURN";
    if (u == "ESC") return "ESCAPE";
    if (u == "DEL") return "DELETE";
    if (u == "PRIOR" || u == "PAGE_UP") return "PAGEUP";
    if (u == "NEXT" || u == "PAGE_DOWN") return "PAGEDOWN";
    return u;
}

QString Backend::normalizeCombo(const QString &combo) {
    static const QStringList order{"SUPER", "SHIFT", "CTRL", "ALT"};
    static const QRegularExpression splitter("[\\s+]+");

    QStringList mods;
    QString key;
    const QStringList tokens = combo.split(splitter, Qt::SkipEmptyParts);
    for (const QString &raw : tokens) {
        const QString u = raw.toUpper();
        if (u == "SUPER" || u == "SHIFT" || u == "CTRL" || u == "ALT" || u == "CONTROL") {
            const QString m = (u == "CONTROL") ? "CTRL" : u;
            if (!mods.contains(m))
                mods.append(m);
        } else {
            key = normalizeKey(raw);
        }
    }

    std::sort(mods.begin(), mods.end(), [&](const QString &a, const QString &b) {
        return order.indexOf(a) < order.indexOf(b);
    });

    QStringList out = mods;
    if (!key.isEmpty())
        out.append(key);
    return out.join(" + ");
}

QStringList Backend::splitCombos(const QString &chords) {
    static const QRegularExpression splitter("\\s*/\\s*");
    QStringList result;
    for (const QString &part : chords.split(splitter, Qt::SkipEmptyParts)) {
        const QString c = normalizeCombo(part);
        if (!c.isEmpty() && !result.contains(c))
            result.append(c);
    }
    return result;
}

bool Backend::isSystemKey(const QString &key) {
    const QString k = key.trimmed().toLower();
    return k.startsWith("xf86") || k.startsWith("mouse") || k.startsWith("switch") || k.startsWith("code:");
}

QString Backend::luaString(const QString &value) {
    QString out = value;
    out.replace("\\", "\\\\");
    out.replace("\"", "\\\"");
    out.replace("\n", "\\n");
    out.remove('\r');
    return out;
}

QString Backend::keyToXkb(const QString &canonical) {
    static const QHash<QString, QString> map{
        {"GRAVE", "grave"},         {"COMMA", "comma"},       {"PERIOD", "period"},
        {"MINUS", "minus"},         {"EQUAL", "equal"},       {"SLASH", "slash"},
        {"SEMICOLON", "semicolon"}, {"APOSTROPHE", "apostrophe"},
        {"BRACKETLEFT", "bracketleft"}, {"BRACKETRIGHT", "bracketright"},
        {"BACKSLASH", "backslash"},
    };
    return map.value(canonical, canonical);
}

QString Backend::comboToXkb(const QString &canonicalCombo) {
    QStringList parts = canonicalCombo.split(" + ");
    if (parts.isEmpty())
        return canonicalCombo;
    parts.last() = keyToXkb(parts.last());
    return parts.join(" + ");
}

// ---- records parsing -----------------------------------------------------

QVariantList Backend::parseRecords(const QString &text) {
    QVariantList out;
    const QStringList lines = text.split('\n');
    for (QString line : lines) {
        if (line.endsWith('\r'))
            line.chop(1);
        if (line.trimmed().isEmpty())
            continue;

        const int tab = line.indexOf('\t');
        const QString head = tab >= 0 ? line.left(tab) : line;
        const QString rest = tab >= 0 ? line.mid(tab + 1) : QString();

        const int arrow = head.indexOf(QStringLiteral("\u2192"));
        if (arrow < 0)
            continue;
        const QString chords = head.left(arrow).trimmed();
        const QString description = head.mid(arrow + 1).trimmed();

        QString kind, arg;
        if (tab >= 0) {
            const int tab2 = rest.indexOf('\t');
            kind = (tab2 >= 0 ? rest.left(tab2) : rest).trimmed();
            arg = (tab2 >= 0 ? rest.mid(tab2 + 1) : QString()).trimmed();
        }

        const QStringList canons = splitCombos(chords);
        if (canons.isEmpty())
            continue;

        bool system = false;
        for (const QString &c : canons) {
            if (isSystemKey(c.section(" + ", -1))) {
                system = true;
                break;
            }
        }
        const bool rebindable = (kind == "exec" || kind == "lua") && !system;

        QVariantMap m;
        m.insert("combo", chords);
        m.insert("canon", canons.first());
        m.insert("canons", canons);
        m.insert("description", description);
        m.insert("kind", kind);
        m.insert("arg", arg);
        m.insert("system", system);
        m.insert("rebindable", rebindable);
        out.append(m);
    }
    return out;
}

// ---- Lua block generation -----------------------------------------------

QString Backend::generateBlock(const QVariantList &overrides) {
    QStringList lines;
    lines << "-- omakey:begin (managed by omakey — do not edit)";
    // The recording submap: while omakey is capturing a combination, it enters
    // this submap so Hyprland stops firing its global binds and passes the keys
    // to the app. The one bind is the emergency exit back to the default submap.
    lines << "hl.define_submap(\"omakey_recording\", function()";
    lines << "  hl.bind(\"SUPER + SHIFT + CTRL + ALT + F12\", hl.dsp.submap(\"reset\"))";
    lines << "end)";

    // Every combination is freed before any is claimed. Ordering the two kinds
    // together would break a chain of reassignments: freeing a function whose
    // combo another entry just took (A takes B's, B takes C's) comes later in
    // the list, and an hl.unbind after the o.rebind that claimed the combo
    // removes the binding again. Freeing first makes any chain safe, and an
    // o.rebind already unbinds its own key, so the frees cannot undo a claim.
    QStringList frees;
    QStringList binds;

    for (const QVariant &v : overrides) {
        const QVariantMap o = v.toMap();
        const QString type = o.value("type").toString();

        if (type == "rebind") {
            const QString oldCombo = o.value("old_combo").toString().trimmed();
            const QString newCombo = o.value("new_combo").toString().trimmed();
            const QString description = o.value("description").toString().trimmed();
            const QString kind = o.value("kind").toString();
            const QString arg = o.value("arg").toString().trimmed();
            if (!oldCombo.isEmpty())
                frees << "hl.unbind(\"" + luaString(comboToXkb(oldCombo)) + "\")";
            if (newCombo.isEmpty())
                continue;
            const QString combo = luaString(comboToXkb(newCombo));
            const QString desc = description.isEmpty() ? "nil" : "\"" + luaString(description) + "\"";
            if (kind == "lua" && !arg.isEmpty())
                binds << "o.rebind(\"" + combo + "\", " + desc + ", " + arg + ")";
            else if (!arg.isEmpty())
                binds << "o.rebind(\"" + combo + "\", " + desc + ", \"" + luaString(arg) + "\")";
            // else: no known action to recreate — only the hl.unbind above runs.
        } else if (type == "add") {
            const QString newCombo = o.value("new_combo").toString().trimmed();
            const QString description = o.value("description").toString().trimmed();
            const QString actionType = o.value("action_type").toString();
            const QString value = o.value("action_value").toString().trimmed();
            if (newCombo.isEmpty())
                continue;
            const QString combo = luaString(comboToXkb(newCombo));
            const QString desc = description.isEmpty() ? "nil" : "\"" + luaString(description) + "\"";
            if (actionType == "launch")
                binds << "o.bind(\"" + combo + "\", " + desc + ", { launch = \"" + luaString(value) + "\" })";
            else if (actionType == "cycle-profile")
                binds << "o.bind(\"" + combo + "\", " + desc + ", \"omakey --cycle-profile\")";
            else if (actionType == "lua")
                binds << "o.bind(\"" + combo + "\", " + desc + ", " + value + ")";
            else
                binds << "o.bind(\"" + combo + "\", " + desc + ", \"" + luaString(value) + "\")";
        } else if (type == "unbind") {
            const QString oldCombo = o.value("old_combo").toString().trimmed();
            if (!oldCombo.isEmpty())
                frees << "hl.unbind(\"" + luaString(comboToXkb(oldCombo)) + "\")";
        }
    }

    // The whole managed change applies only while omakey is installed. Removing
    // the package then puts the original bindings back on the next Hyprland
    // reload, and nothing written by hand is touched. Reinstalling brings the
    // configuration back, profiles and all.
    if (!frees.isEmpty() || !binds.isEmpty()) {
        lines << "local omakey_bin = io.open(\"/usr/bin/omakey\", \"r\")";
        lines << "local omakey_installed = omakey_bin ~= nil";
        lines << "if omakey_bin then omakey_bin:close() end";
        lines << "if omakey_installed then";
        for (const QString &l : frees)
            lines << "  " + l;
        for (const QString &l : binds)
            lines << "  " + l;
        lines << "end";
    }
    lines << "-- omakey:end";
    return lines.join('\n') + '\n';
}

// ---- conflict detection ---------------------------------------------------

QString Backend::conflictIn(const QVariantList &bindings, const QString &canon) {
    for (const QVariant &v : bindings) {
        const QVariantMap m = v.toMap();
        if (m.value("canons").toStringList().contains(canon)) {
            const QString desc = m.value("description").toString();
            return desc.isEmpty() ? m.value("combo").toString() : desc;
        }
    }
    return QString();
}

QString Backend::conflictFor(const QString &combo, const QString &ignoreCombo) const {
    const QString canon = normalizeCombo(combo);
    if (canon.isEmpty())
        return QString();
    const QString ignore = normalizeCombo(ignoreCombo);
    if (!ignore.isEmpty() && canon == ignore)
        return QString();

    const QString hit = conflictIn(m_bindings, canon);
    if (!hit.isEmpty())
        return hit;

    for (const QVariant &v : m_overrides) {
        const QVariantMap o = v.toMap();
        const QString old = o.value("old_combo").toString().trimmed();
        if (!ignore.isEmpty() && normalizeCombo(old) == ignore)
            continue;
        const QString nc = normalizeCombo(o.value("new_combo").toString());
        if (!nc.isEmpty() && nc == canon)
            return o.value("description").toString();
    }

    // Also check every profile — a combo already used in *any* profile would
    // clash when that profile becomes active, so warn the user which profile
    // already claims it.
    for (const QVariant &pv : m_profiles) {
        const QVariantMap p = pv.toMap();
        const QString pname = p.value("name").toString();
        if (pname.isEmpty() || pname == m_activeProfile)
            continue;
        const QVariantList overrides = p.value("overrides").toList();
        for (const QVariant &v : overrides) {
            const QVariantMap o = v.toMap();
            const QString nc = normalizeCombo(o.value("new_combo").toString());
            if (!nc.isEmpty() && nc == canon) {
                const QString desc = o.value("description").toString();
                return desc.isEmpty()
                    ? tr("Profile %1").arg(pname)
                    : QStringLiteral("%1 — %2").arg(pname, desc);
            }
        }
    }

    return QString();
}

// Same as conflictFor but returns the full binding metadata so the UI can
// offer a "reassign" flow: give the displaced function a new combination.
QVariantMap Backend::conflictInfo(const QString &combo) const {
    const QString canon = normalizeCombo(combo);
    if (canon.isEmpty()) return {};

    // Check live bindings.
    for (const QVariant &v : m_bindings) {
        const QVariantMap b = v.toMap();
        if (b.value("canons").toStringList().contains(canon)) {
            QVariantMap m;
            m.insert("description", b.value("description"));
            m.insert("old_combo", b.value("canon"));
            m.insert("kind", b.value("kind"));
            m.insert("arg", b.value("arg"));
            return m;
        }
    }
    // Check current overrides.
    for (const QVariant &v : m_overrides) {
        const QVariantMap o = v.toMap();
        if (normalizeCombo(o.value("new_combo").toString()) == canon) {
            QVariantMap m;
            m.insert("description", o.value("description"));
            m.insert("old_combo", o.value("new_combo"));
            m.insert("kind", "");
            m.insert("arg", "");
            return m;
        }
    }
    // Check all profiles' stored overrides.
    for (const QVariant &pv : m_profiles) {
        for (const QVariant &v : pv.toMap().value("overrides").toList()) {
            const QVariantMap o = v.toMap();
            if (normalizeCombo(o.value("new_combo").toString()) == canon) {
                QVariantMap m;
                m.insert("description", o.value("description"));
                m.insert("old_combo", o.value("new_combo"));
                m.insert("kind", "");
                m.insert("arg", "");
                return m;
            }
        }
    }
    return {};
}

// Return the combo already bound to launch an app, or an empty string when the
// app has no binding yet. Checks live bindings, current overrides, and every
// stored profile so the app list can show which apps are already taken.
QString Backend::comboForApp(const QString &appId) const {
    if (appId.isEmpty())
        return {};
    // Live bindings (from Omarchy defaults + current profile).
    for (const QVariant &v : m_bindings) {
        const QVariantMap b = v.toMap();
        const QString arg = b.value("arg").toString();
        if (arg.contains(appId, Qt::CaseInsensitive))
            return b.value("combo").toString();
    }
    // Current session overrides and stored profile overrides.
    auto checkOverride = [&](const QVariantMap &o) -> QString {
        if (o.value("action_type").toString() == "launch" &&
            o.value("action_value").toString().compare(appId, Qt::CaseInsensitive) == 0)
            return o.value("new_combo").toString();
        return {};
    };
    for (const QVariant &v : m_overrides) {
        const QString c = checkOverride(v.toMap());
        if (!c.isEmpty()) return c;
    }
    for (const QVariant &pv : m_profiles) {
        for (const QVariant &v : pv.toMap().value("overrides").toList()) {
            const QString c = checkOverride(v.toMap());
            if (!c.isEmpty()) return c;
        }
    }
    return {};
}

// ---- writing -------------------------------------------------------------

bool Backend::writeBlock(QString *error) {
    // Milliseconds keep two saves in the same second from colliding on one
    // backup name; QFile::copy refuses to overwrite, so a collision would
    // silently keep the older backup and roll back to the wrong state.
    const QString backup =
        m_bindingsFile + ".omakey.bak." + QString::number(QDateTime::currentMSecsSinceEpoch());

    QString content;
    QFile in(m_bindingsFile);
    if (in.open(QIODevice::ReadOnly))
        content = QString::fromUtf8(in.readAll());
    in.close();

    QString block = generateBlock(m_overrides);
    const QString startMarker = "-- omakey:begin";
    const QString endMarker = "-- omakey:end";
    // Append every cycle-profile bind from every profile so the binding that
    // switches profiles is always active, regardless of which profile is current.
    const int endIdx = block.lastIndexOf(endMarker);
    if (endIdx >= 0) {
        QStringList extra;
        QStringList seen;
        // Don't duplicate cycle-profile binds already in the block from the
        // active profile's own overrides.
        for (const QString &l : block.split('\n')) {
            if (l.contains("\"omakey --cycle-profile\")")) {
                // Extract the combo (the first quoted string on the line).
                const int first = l.indexOf('"');
                const int second = l.indexOf('"', first + 1);
                if (first >= 0 && second > first)
                    seen.append(l.mid(first + 1, second - first - 1));
            }
        }
        for (const QVariant &pv : m_profiles) {
            for (const QVariant &v : pv.toMap().value("overrides").toList()) {
                const QVariantMap o = v.toMap();
                if (o.value("action_type").toString() != "cycle-profile")
                    continue;
                const QString newCombo = o.value("new_combo").toString().trimmed();
                if (newCombo.isEmpty())
                    continue;
                const QString comboXkb = luaString(comboToXkb(newCombo));
                if (seen.contains(comboXkb))
                    continue;
                const QString desc = o.value("description").toString().trimmed();
                const QString descStr = desc.isEmpty() ? "nil" : "\"" + luaString(desc) + "\"";
                extra << "o.bind(\"" + comboXkb + "\", " + descStr + ", \"omakey --cycle-profile\")";
                seen.append(comboXkb);
            }
        }
        if (!extra.isEmpty()) {
            QString profileBlock = block.left(endIdx);
            for (const QString &e : extra)
                profileBlock += e + '\n';
            profileBlock += endMarker;
            if (!profileBlock.endsWith('\n'))
                profileBlock += '\n';
            block = profileBlock;
        }
    }
    const int si = content.indexOf(startMarker);
    const int ei = content.indexOf(endMarker);

    QString updated;
    // The block always carries the recording submap, so it stays even when the
    // user resets all overrides; otherwise recording a new combination would
    // fail until the next save.
    if (si >= 0 && ei > si) {
        updated = content.left(si);
        updated += block;
        QString tail = content.mid(ei + endMarker.length());
        if (tail.startsWith('\n'))
            tail.remove(0, 1);
        updated += tail;
    } else {
        updated = content;
        if (!updated.isEmpty() && !updated.endsWith('\n'))
            updated += '\n';
        updated += '\n' + block;
    }

    // Backup before touching anything, then write atomically beside the file
    // and rename over it, so a crash mid-write cannot leave a truncated config.
    if (QFileInfo::exists(m_bindingsFile)) {
        QFile::remove(backup);
        if (!QFile::copy(m_bindingsFile, backup)) {
            if (error)
                *error = tr("Cannot back up %1").arg(m_bindingsFile);
            return false;
        }
    }

    // Keep the config directory tidy: retain only the newest few backups.
    const QDir backupDir(QFileInfo(m_bindingsFile).absolutePath());
    const QFileInfoList backups =
        backupDir.entryInfoList({QFileInfo(m_bindingsFile).fileName() + ".omakey.bak.*"}, QDir::Files, QDir::Time);
    for (int i = 5; i < backups.size(); ++i)
        QFile::remove(backups[i].absoluteFilePath());

    bool wrote = false;
    if (updated != content) {
        QFile tmp(m_bindingsFile + ".omakey.tmp");
        if (!tmp.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            if (error)
                *error = tr("Cannot write %1").arg(m_bindingsFile);
            return false;
        }
        tmp.write(updated.toUtf8());
        tmp.close();
        // POSIX rename() atomically replaces the destination; do not remove it
        // first, or a crash in between would leave no live bindings.lua.
        if (!atomicReplace(tmp.fileName(), m_bindingsFile)) {
            QFile::remove(tmp.fileName());
            if (error)
                *error = tr("Cannot replace %1").arg(m_bindingsFile);
            return false;
        }
        wrote = true;
    }

    // The write is done; validating it is a separate, asynchronous step so the
    // window keeps painting while Hyprland reloads.
    m_pendingWrote = wrote;

    return true;
}

void Backend::commit() {
    // A normal edit is not a profile switch or a staged delete: an earlier
    // pending one must not be settled by this change.
    m_pendingProfile.clear();
    m_pendingDeletedProfile.clear();
    m_pendingRestore = false;
    applyOverrides(m_overrides);
}

// Reconcile a new override against the existing list so the model never keeps
// a stale entry. The bug this fixes: rebind A->B, then B->C appended a second
// override, leaving B in "My changes" even though C had unbound it; and
// reverting B->A left a dead entry that no longer did anything.
QVariantList Backend::reconcileOverrides(const QVariantList &overrides, const QVariantMap &entry) {
    QVariantList list = overrides;
    const QString type = entry.value("type").toString();

    if (type == "rebind") {
        const QString oldNorm = normalizeCombo(entry.value("old_combo").toString());
        const QString newNorm = normalizeCombo(entry.value("new_combo").toString());

        // Binding this combo again clears a previous unbind of it.
        for (int i = list.size() - 1; i >= 0; --i) {
            const QVariantMap o = list[i].toMap();
            if (o.value("type").toString() == "unbind" &&
                normalizeCombo(o.value("old_combo").toString()) == newNorm)
                list.removeAt(i);
        }

        // If the combo being replaced is itself the target of an earlier rebind,
        // this is a re-rebind of the same action: update it instead of stacking.
        for (int i = 0; i < list.size(); ++i) {
            const QVariantMap o = list[i].toMap();
            if (o.value("type").toString() == "rebind" &&
                normalizeCombo(o.value("new_combo").toString()) == oldNorm) {
                const QString orig = normalizeCombo(o.value("old_combo").toString());
                if (newNorm == orig) {
                    list.removeAt(i); // reverted to the original combo
                } else {
                    QVariantMap u = o;
                    u["new_combo"] = entry.value("new_combo");
                    u["description"] = entry.value("description");
                    list[i] = u;
                }
                return list;
            }
        }

        // A no-op rebind (same combo) is not stored at all.
        if (newNorm == oldNorm)
            return list;
        list.append(entry);
    } else if (type == "unbind") {
        const QString oldNorm = normalizeCombo(entry.value("old_combo").toString());
        // Unbinding a combo drops any rebind that targeted it.
        for (int i = list.size() - 1; i >= 0; --i) {
            const QVariantMap o = list[i].toMap();
            if (o.value("type").toString() == "rebind" &&
                normalizeCombo(o.value("new_combo").toString()) == oldNorm)
                list.removeAt(i);
        }
        for (int i = 0; i < list.size(); ++i) {
            const QVariantMap o = list[i].toMap();
            if (o.value("type").toString() == "unbind" &&
                normalizeCombo(o.value("old_combo").toString()) == oldNorm)
                return list; // already unbound
        }
        list.append(entry);
    } else {
        // "add": one binding per combo.
        const QString newNorm = normalizeCombo(entry.value("new_combo").toString());
        for (int i = 0; i < list.size(); ++i) {
            const QVariantMap o = list[i].toMap();
            if (o.value("type").toString() == "add" &&
                normalizeCombo(o.value("new_combo").toString()) == newNorm) {
                list[i] = entry;
                return list;
            }
        }
        list.append(entry);
    }

    return list;
}

void Backend::saveOverride(const QVariantMap &entry, int index) {
    if (index >= 0 && index < m_overrides.size())
        m_overrides[index] = entry;
    else
        m_overrides = reconcileOverrides(m_overrides, entry);
    commit();
}

// Save an unbind + a new/rebind entry atomically in a single commit, avoiding
// a double-write that could roll back the unbind on validation failure.
void Backend::saveOverridePair(const QVariantMap &unbind, const QVariantMap &entry, int index) {
    QVariantList list = m_overrides;
    if (index >= 0 && index < list.size())
        list[index] = entry;
    else
        list = reconcileOverrides(list, entry);
    // Append the unbind manually — reconcileOverrides for rebind would drop
    // it if the new_combo matches the unbound combo.
    list.append(unbind);
    m_overrides = list;
    commit();
}

void Backend::removeOverride(int index) {
    if (index < 0 || index >= m_overrides.size())
        return;
    const QVariantMap removed = m_overrides[index].toMap();
    m_overrides.removeAt(index);

    // Dropping a change normally restores the function's original binding. That
    // is impossible when another change claims its combination, so the function
    // would be silently dead with nothing in the list to explain it. Keep it as
    // unbound instead, which is what it really is.
    const QString original = normalizeCombo(removed.value("old_combo").toString());
    if (!original.isEmpty() && removed.value("action_type").toString() != "launch" &&
        removed.value("type").toString() != "add") {
        for (const QVariant &v : m_overrides) {
            if (normalizeCombo(v.toMap().value("new_combo").toString()) != original)
                continue;
            QVariantMap keep;
            keep.insert("type", "unbind");
            keep.insert("old_combo", removed.value("old_combo"));
            keep.insert("description", removed.value("description"));
            keep.insert("kind", removed.value("kind"));
            keep.insert("arg", removed.value("arg"));
            m_overrides.append(keep);
            break;
        }
    }
    commit();
}

// A path typed by hand may start with ~; everything else is taken as written.
static QString expandPath(const QString &path) {
    QString p = path.trimmed();
    if (p == "~")
        return QDir::homePath();
    if (p.startsWith("~/"))
        p = QDir::homePath() + p.mid(1);
    return p;
}

QString Backend::defaultProfilesPath() const {
    return QDir::homePath() + "/omakey-profiles.json";
}

void Backend::exportProfiles(const QString &path) {
    const QString target = expandPath(path);
    if (target.isEmpty()) {
        setStatus(tr("Enter a file path"));
        return;
    }

    QJsonObject root;
    root.insert("format", 1);
    root.insert("active", m_activeProfile);
    QJsonArray list;
    for (const QVariant &v : m_profiles) {
        const QVariantMap p = v.toMap();
        QJsonObject o;
        o.insert("name", p.value("name").toString());
        o.insert("overrides", QJsonArray::fromVariantList(p.value("overrides").toList()));
        list.append(o);
    }
    root.insert("profiles", list);

    QDir().mkpath(QFileInfo(target).absolutePath());
    QFile out(target);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        setStatus(tr("Error: %1").arg(tr("Cannot write %1").arg(target)));
        return;
    }
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    out.close();
    setStatus(tr("Exported %1 profiles to %2").arg(m_profiles.size()).arg(target));
    notify("Omakey", tr("Exported %1 profiles").arg(m_profiles.size()));
}

// Importing an export replaces every profile, so keep the previous file next
// to it: one wrong file is then recoverable by hand even if the import fails
// after it was written.
void Backend::backupProfilesFile() {
    if (!QFileInfo::exists(m_profilesFile))
        return;
    const QString backup = m_profilesFile + ".omakey.bak."
                           + QString::number(QDateTime::currentMSecsSinceEpoch());
    QFile::copy(m_profilesFile, backup);
}

// Lua actions are arbitrary code executed by Hyprland. A profile export is a
// file the user picked, but it may have been shared by someone else, so a plain
// import refuses them; the UI's explicit "allow Lua" choice calls the trusted
// entry point instead.
static bool overridesUseLua(const QVariantList &overrides) {
    for (const QVariant &v : overrides) {
        const QVariantMap o = v.toMap();
        if (o.value("kind").toString() == "lua" || o.value("action_type").toString() == "lua")
            return true;
    }
    return false;
}

void Backend::importProfiles(const QString &path) {
    importProfilesFrom(path, false);
}

void Backend::importProfilesTrusted(const QString &path) {
    importProfilesFrom(path, true);
}

void Backend::importProfilesFrom(const QString &path, bool allowLua) {
    const QString source = expandPath(path);
    QFile in(source);
    if (source.isEmpty() || !in.open(QIODevice::ReadOnly)) {
        setStatus(tr("Error: %1").arg(tr("Cannot read %1").arg(source)));
        return;
    }
    QJsonParseError parse{};
    const QJsonDocument doc = QJsonDocument::fromJson(in.readAll(), &parse);
    in.close();
    if (parse.error != QJsonParseError::NoError || !doc.isObject()) {
        setStatus(tr("Error: %1").arg(tr("That file is not an omakey profile export")));
        return;
    }

    // Only well formed entries are taken: a hand edited file must not be able to
    // put a nameless or non-list profile into the app.
    QVariantList imported;
    for (const QJsonValue &v : doc.object().value("profiles").toArray()) {
        const QJsonObject o = v.toObject();
        const QString name = o.value("name").toString().trimmed();
        if (name.isEmpty() || !o.value("overrides").isArray())
            continue;
        QVariantMap profile;
        profile.insert("name", name);
        profile.insert("overrides", o.value("overrides").toArray().toVariantList());
        imported.append(profile);
    }
    if (imported.isEmpty()) {
        setStatus(tr("Error: %1").arg(tr("That file contains no profiles")));
        return;
    }

    if (!allowLua) {
        for (const QVariant &v : imported) {
            if (overridesUseLua(v.toMap().value("overrides").toList())) {
                setStatus(tr("Error: %1").arg(
                    tr("This file contains Lua actions; confirm that you trust it to import them")));
                return;
            }
        }
    }

    backupProfilesFile();
    m_profiles = imported;
    QString active = doc.object().value("active").toString();
    bool found = false;
    for (const QVariant &v : m_profiles)
        if (v.toMap().value("name").toString() == active)
            found = true;
    if (!found)
        active = m_profiles.first().toMap().value("name").toString();

    writeProfiles();
    emit profilesChanged();
    setStatus(tr("Imported %1 profiles").arg(m_profiles.size()));
    notify("Omakey", tr("Imported %1 profiles").arg(m_profiles.size()));

    // Importing is only useful if the imported setup becomes the live one.
    loadProfile(active);
}

void Backend::resetAll() {
    if (m_overrides.isEmpty())
        return;
    m_overrides.clear();
    commit();
}
