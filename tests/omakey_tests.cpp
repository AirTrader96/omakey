#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "theme.h"
#include "translator.h"

class OmakeyTests : public QObject {
    Q_OBJECT

private slots:
    void normalizeComboForms()
    {
        QCOMPARE(Backend::normalizeCombo("SUPER + K"), QString("SUPER + K"));
        QCOMPARE(Backend::normalizeCombo("SUPER SHIFT + RETURN"), QString("SUPER + SHIFT + RETURN"));
        QCOMPARE(Backend::normalizeCombo("SUPER CTRL + T"), QString("SUPER + CTRL + T"));
        QCOMPARE(Backend::normalizeCombo("CTRL ALT + DELETE"), QString("CTRL + ALT + DELETE"));
        QCOMPARE(Backend::normalizeCombo("SUPER+SHIFT+R"), QString("SUPER + SHIFT + R"));
        QCOMPARE(Backend::normalizeCombo("CONTROL + A"), QString("CTRL + A"));
        QCOMPARE(Backend::normalizeCombo("PRINT"), QString("PRINT"));
        // Modifiers are always ordered SUPER, SHIFT, CTRL, ALT.
        QCOMPARE(Backend::normalizeCombo("ALT SUPER + F"), QString("SUPER + ALT + F"));
    }

    void normalizeKeyFoldsAliases()
    {
        QCOMPARE(Backend::normalizeKey("comma"), QString("COMMA"));
        QCOMPARE(Backend::normalizeKey("COMMA"), QString("COMMA"));
        QCOMPARE(Backend::normalizeKey(","), QString("COMMA"));
        QCOMPARE(Backend::normalizeKey("grave"), QString("GRAVE"));
        QCOMPARE(Backend::normalizeKey("~"), QString("GRAVE"));
        QCOMPARE(Backend::normalizeKey("enter"), QString("RETURN"));
        QCOMPARE(Backend::normalizeKey("esc"), QString("ESCAPE"));
        QCOMPARE(Backend::normalizeKey("a"), QString("A"));
        // Case-sensitive keysyms are kept verbatim.
        QCOMPARE(Backend::normalizeKey("XF86AudioMute"), QString("XF86AudioMute"));
        QCOMPARE(Backend::normalizeKey("code:59"), QString("code:59"));
        QCOMPARE(Backend::normalizeKey("mouse:272"), QString("mouse:272"));
    }

    void splitCombosHandlesAlternatives()
    {
        const QStringList c = Backend::splitCombos("SUPER + W / SUPER + Q");
        QCOMPARE(c.size(), 2);
        QCOMPARE(c[0], QString("SUPER + W"));
        QCOMPARE(c[1], QString("SUPER + Q"));
    }

    void systemKeyDetection()
    {
        QVERIFY(Backend::isSystemKey("XF86AudioMute"));
        QVERIFY(Backend::isSystemKey("mouse:272"));
        QVERIFY(Backend::isSystemKey("switch:on:Lid Switch"));
        QVERIFY(!Backend::isSystemKey("A"));
        QVERIFY(!Backend::isSystemKey("RETURN"));
    }

    void xkbConversion()
    {
        QCOMPARE(Backend::keyToXkb("COMMA"), QString("comma"));
        QCOMPARE(Backend::keyToXkb("GRAVE"), QString("grave"));
        QCOMPARE(Backend::keyToXkb("A"), QString("A"));
        QCOMPARE(Backend::comboToXkb("SUPER + COMMA"), QString("SUPER + comma"));
        QCOMPARE(Backend::comboToXkb("SUPER + SHIFT + K"), QString("SUPER + SHIFT + K"));
    }

    void luaStringEscapes()
    {
        QCOMPARE(Backend::luaString("a\"b"), QString("a\\\"b"));
        QCOMPARE(Backend::luaString("a\\b"), QString("a\\\\b"));
    }

    void parseRecordsExtractsFields()
    {
        const QString text =
            "SUPER + F                           \u2192 \u041f\u043e\u043b\u043d\u044b\u0439 "
            "\u044d\u043a\u0440\u0430\u043d\tlua\thl.dsp.window.fullscreen({ mode = \"fullscreen\" })\n"
            "SUPER + W / SUPER + Q               \u2192 \u0417\u0430\u043a\u0440\u044b\u0442\u044c "
            "\u043e\u043a\u043d\u043e\tlua\thl.dsp.window.close()\n"
            "ALT + XF86AudioMute                 \u2192 Mute\texec\tomarchy-audio-output-switch\n";

        const QVariantList records = Backend::parseRecords(text);
        QCOMPARE(records.size(), 3);

        const QVariantMap first = records[0].toMap();
        QCOMPARE(first.value("combo").toString(), QString("SUPER + F"));
        QCOMPARE(first.value("kind").toString(), QString("lua"));
        QVERIFY(first.value("rebindable").toBool());
        QVERIFY(!first.value("system").toBool());

        const QVariantMap second = records[1].toMap();
        QCOMPARE(second.value("canons").toStringList().size(), 2);

        const QVariantMap third = records[2].toMap();
        QVERIFY(third.value("system").toBool());
        QVERIFY(!third.value("rebindable").toBool());
    }

    // A chain of reassignments is written free-first, bind-second. Ordering the
    // two kinds entry by entry broke it: the hl.unbind of the function whose
    // combo had just been taken came after the o.rebind that took it, and
    // removed the binding again — every function past the first stopped working.
    void generateBlockFreesEveryComboBeforeClaimingAny()
    {
        auto rebind = [](const QString &from, const QString &to, const QString &who) {
            QVariantMap e;
            e.insert("type", "rebind");
            e.insert("old_combo", from);
            e.insert("new_combo", to);
            e.insert("description", who);
            e.insert("kind", "exec");
            e.insert("arg", "true");
            return e;
        };
        auto unbind = [](const QString &combo) {
            QVariantMap e;
            e.insert("type", "unbind");
            e.insert("old_combo", combo);
            return e;
        };

        // A takes B's combo, B takes C's, C is left unbound — the shape the UI
        // produces when each step is edited in turn.
        QVariantList overrides;
        overrides << rebind("SUPER + K", "SUPER + SPACE", "A");
        overrides << unbind("SUPER + SPACE");
        overrides << rebind("", "SUPER + ALT + 9", "B");
        overrides << unbind("SUPER + ALT + 9");
        overrides << rebind("", "SUPER + ALT + 0", "C");

        const QString block = Backend::generateBlock(overrides);
        const QStringList lines = block.split('\n');

        int lastFree = -1;
        int firstBind = lines.size();
        for (int i = 0; i < lines.size(); ++i) {
            const QString line = lines[i].trimmed();
            if (line.startsWith("hl.unbind("))
                lastFree = i;
            else if ((line.startsWith("o.bind(") || line.startsWith("o.rebind(")) && i < firstBind)
                firstBind = i;
        }
        QVERIFY(lastFree >= 0);
        QVERIFY2(lastFree < firstBind, "every hl.unbind must come before every o.bind/o.rebind");

        // And each entry still carries its own action.
        QVERIFY(block.contains("o.rebind(\"SUPER + SPACE\", \"A\""));
        QVERIFY(block.contains("o.rebind(\"SUPER + ALT + 9\", \"B\""));
        QVERIFY(block.contains("o.rebind(\"SUPER + ALT + 0\", \"C\""));
    }

    void generateBlockWritesRebindAddAndUnbind()
    {
        QVariantList overrides;
        QVariantMap rebind;
        rebind.insert("type", "rebind");
        rebind.insert("old_combo", "SUPER + F");
        rebind.insert("new_combo", "SUPER + SHIFT + F");
        rebind.insert("description", "Full screen");
        rebind.insert("kind", "lua");
        rebind.insert("arg", "hl.dsp.window.fullscreen({ mode = \"fullscreen\" })");
        overrides.append(rebind);

        QVariantMap add;
        add.insert("type", "add");
        add.insert("new_combo", "SUPER + COMMA");
        add.insert("description", "Terminal");
        add.insert("action_type", "launch");
        add.insert("action_value", "alacritty");
        overrides.append(add);

        QVariantMap unbind;
        unbind.insert("type", "unbind");
        unbind.insert("old_combo", "SUPER + SHIFT + B");
        overrides.append(unbind);

        const QString block = Backend::generateBlock(overrides);
        QVERIFY(block.contains("-- omakey:begin"));
        QVERIFY(block.contains("-- omakey:end"));
        QVERIFY(block.contains("hl.unbind(\"SUPER + F\")"));
        QVERIFY(block.contains("o.rebind(\"SUPER + SHIFT + F\", \"Full screen\", hl.dsp.window.fullscreen({ mode = \"fullscreen\" }))"));
        QVERIFY(block.contains("o.bind(\"SUPER + comma\", \"Terminal\", { launch = \"alacritty\" })"));
        QVERIFY(block.contains("hl.unbind(\"SUPER + SHIFT + B\")"));
    }

    void conflictDetection()
    {
        QVariantList bindings;
        QVariantMap m;
        m.insert("combo", "SUPER + F");
        m.insert("description", "Full screen");
        m.insert("canons", QStringList{"SUPER + F"});
        bindings.append(m);

        QCOMPARE(Backend::conflictIn(bindings, "SUPER + F"), QString("Full screen"));
        QVERIFY(Backend::conflictIn(bindings, "SUPER + SHIFT + F").isEmpty());
    }

    void reconcileRebindChainsToOneEntry()
    {
        auto rebind = [](const QString &oldCombo, const QString &newCombo) {
            QVariantMap e;
            e.insert("type", "rebind");
            e.insert("old_combo", oldCombo);
            e.insert("new_combo", newCombo);
            e.insert("description", "Full screen");
            e.insert("kind", "lua");
            e.insert("arg", "hl.dsp.window.fullscreen({ mode = \"fullscreen\" })");
            return e;
        };

        QVariantList list;
        list = Backend::reconcileOverrides(list, rebind("SUPER + F", "SUPER + SHIFT + F"));
        QCOMPARE(list.size(), 1);
        list = Backend::reconcileOverrides(list, rebind("SUPER + SHIFT + F", "SUPER + CTRL + F"));
        QCOMPARE(list.size(), 1); // re-rebind updates, never stacks
        QCOMPARE(list[0].toMap().value("old_combo").toString(), QString("SUPER + F"));
        QCOMPARE(list[0].toMap().value("new_combo").toString(), QString("SUPER + CTRL + F"));

        // Reverting to the original combo drops the entry entirely.
        list = Backend::reconcileOverrides(list, rebind("SUPER + CTRL + F", "SUPER + F"));
        QCOMPARE(list.size(), 0);
    }

    void reconcileUnbindDropsMatchingRebind()
    {
        QVariantMap r;
        r.insert("type", "rebind");
        r.insert("old_combo", "SUPER + F");
        r.insert("new_combo", "SUPER + SHIFT + F");
        r.insert("description", "Full screen");
        r.insert("kind", "lua");
        r.insert("arg", "hl.dsp.x()");

        QVariantList list = Backend::reconcileOverrides({}, r);
        QCOMPARE(list.size(), 1);

        QVariantMap u;
        u.insert("type", "unbind");
        u.insert("old_combo", "SUPER + SHIFT + F");
        list = Backend::reconcileOverrides(list, u);
        QCOMPARE(list.size(), 1);
        QCOMPARE(list[0].toMap().value("type").toString(), QString("unbind"));
    }

    // ---- theme ----------------------------------------------------------
    void themeFallsBack()
    {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QString("black"));
    }

    void themeReadsAccent()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("theme");
        QFile colors(dir.path() + "/theme/colors.toml");
        QVERIFY(colors.open(QIODevice::WriteOnly));
        colors.write("accent = \"#112233\"\n");
        colors.close();

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#112233"));
        QCOMPARE(theme.accentForeground(), QString("white"));
    }

    // The app draws with the theme's own palette, not a baked-in one, so a
    // theme switch has to reach every colour and the light/dark side too.
    void themeReadsWholePalette()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("theme");
        QFile colors(dir.path() + "/theme/colors.toml");
        QVERIFY(colors.open(QIODevice::WriteOnly));
        colors.write("mode = \"light\"\n"
                     "accent = \"#1e66f5\"\n"
                     "background = \"#eff1f5\"\n"
                     "darker_background = \"#d7d8dc\"\n"
                     "foreground = \"#4c4f69\"\n"
                     "bright_foreground = \"#5c5f77\"\n"
                     "red = \"#d20f39\"\n"
                     "selection = \"#ccd0da\"\n");
        colors.close();

        Theme theme(dir.path());
        QVERIFY(!theme.isDark());
        QCOMPARE(theme.background(), QString("#eff1f5"));
        QCOMPARE(theme.darkerBackground(), QString("#d7d8dc"));
        QCOMPARE(theme.foreground(), QString("#4c4f69"));
        QCOMPARE(theme.brightForeground(), QString("#5c5f77"));
        QCOMPARE(theme.red(), QString("#d20f39"));
        QCOMPARE(theme.selection(), QString("#ccd0da"));
        // A key the theme omits keeps Omarchy's default rather than going blank.
        QCOMPARE(theme.green(), Theme::defaultColor("green"));
    }

    // A theme with no mode is dark, which is Omarchy's default.
    void themeDefaultsToDark()
    {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QVERIFY(theme.isDark());
    }

    // ---- translator -----------------------------------------------------
    void translatorFallsBackToEnglish()
    {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile()
    {
        QTemporaryDir dir;
        write(dir.path() + "/language", "ru\n");
        write(dir.path() + "/ru.json", R"({"Save": "Сохранить", "Open": "Открыть"})");

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("ru"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Сохранить"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Открыть"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorPicksPluralForms()
    {
        QTemporaryDir dir;
        write(dir.path() + "/language", "ru\n");
        write(dir.path() + "/en.json", R"({"%n bindings": {"one": "%n binding", "other": "%n bindings"}})");
        write(dir.path() + "/ru.json", R"({"%n bindings": {"one": "%n бинд", "few": "%n бинда", "many": "%n биндов", "other": "%n бинда"}})");

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n bindings", nullptr, 1), QString("%n бинд"));
        QCOMPARE(translator.translate("Main", "%n bindings", nullptr, 3), QString("%n бинда"));
        QCOMPARE(translator.translate("Main", "%n bindings", nullptr, 21), QString("%n бинд"));
        QCOMPARE(translator.translate("Main", "%n bindings", nullptr, 25), QString("%n биндов"));
    }

    // The safety property: a successful change writes the managed block, and a
    // validation error rolls the previous file back. Run against fake hyprctl
    // and omarchy on PATH so no real config or compositor is touched.
    void writeBlockAndRollback()
    {
        QTemporaryDir dir;
        const QString bin = dir.filePath("bin");
        const QString home = dir.filePath("home");
        QVERIFY(QDir().mkpath(bin));
        QVERIFY(QDir().mkpath(home));

        QFile hyprctl(bin + "/hyprctl");
        QVERIFY(hyprctl.open(QIODevice::WriteOnly));
        hyprctl.write("#!/bin/sh\n"
                      "case \"$1\" in\n"
                      "  reload) echo ok ;;\n"
                      "  configerrors) cat \"" + dir.filePath("configerrors.txt").toUtf8() + "\" 2>/dev/null ;;\n"
                      "esac\n");
        hyprctl.close();
        QFile::setPermissions(bin + "/hyprctl", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        QFile omarchy(bin + "/omarchy");
        QVERIFY(omarchy.open(QIODevice::WriteOnly));
        omarchy.write("#!/bin/sh\nexit 0\n");
        omarchy.close();
        QFile::setPermissions(bin + "/omarchy", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        QFile cf(dir.filePath("configerrors.txt"));
        QVERIFY(cf.open(QIODevice::WriteOnly));
        cf.write("");
        cf.close();

        const QString bindings = home + "/.config/hypr/bindings.lua";
        const QString state = home + "/.local/state/omakey/overrides.json";
        QDir().mkpath(QFileInfo(bindings).absolutePath());
        write(bindings, "-- existing user content\n");

        const QByteArray oldPath = qgetenv("PATH");
        const QByteArray oldHome = qgetenv("HOME");
        qputenv("PATH", (bin + ":/usr/bin:/bin").toUtf8());
        qputenv("HOME", home.toUtf8());

        Backend backend(bindings, state);

        QVariantMap rebind;
        rebind.insert("type", "rebind");
        rebind.insert("old_combo", "SUPER + F");
        rebind.insert("new_combo", "SUPER + SHIFT + F");
        rebind.insert("description", "Full screen");
        rebind.insert("kind", "lua");
        rebind.insert("arg", "hl.dsp.window.fullscreen({ mode = \"fullscreen\" })");
        backend.saveOverride(rebind, -1);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 5000);

        QFile rb(bindings);
        QVERIFY(rb.open(QIODevice::ReadOnly));
        QVERIFY(QString::fromUtf8(rb.readAll()).contains("o.rebind(\"SUPER + SHIFT + F\""));

        // A validation error now: the next change must roll back.
        QVERIFY(cf.open(QIODevice::WriteOnly));
        cf.write("Error: invalid binding\n");
        cf.close();

        QVariantMap add;
        add.insert("type", "add");
        add.insert("new_combo", "SUPER + COMMA");
        add.insert("description", "Terminal");
        add.insert("action_type", "cmd");
        add.insert("action_value", "alacritty");
        backend.saveOverride(add, -1);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 5000);

        QFile rb2(bindings);
        QVERIFY(rb2.open(QIODevice::ReadOnly));
        const QString after = QString::fromUtf8(rb2.readAll());
        QVERIFY(!after.contains("alacritty"));                    // rolled back
        QVERIFY(after.contains("o.rebind(\"SUPER + SHIFT + F\"")); // prior change kept

        qputenv("PATH", oldPath);
        qputenv("HOME", oldHome);
    }

    // Every change keeps the state it replaced, and restoring it goes through
    // the same validated path as any other change.
    void snapshotsEveryChangeAndRestores()
    {
        QTemporaryDir dir;
        const QString bin = dir.filePath("bin");
        const QString home = dir.filePath("home");
        QVERIFY(QDir().mkpath(bin));
        QVERIFY(QDir().mkpath(home));

        QFile hyprctl(bin + "/hyprctl");
        QVERIFY(hyprctl.open(QIODevice::WriteOnly));
        hyprctl.write("#!/bin/sh\n"
                      "case \"$1\" in\n"
                      "  reload) echo ok ;;\n"
                      "  configerrors) cat \"" + dir.filePath("configerrors.txt").toUtf8() + "\" 2>/dev/null ;;\n"
                      "esac\n");
        hyprctl.close();
        QFile::setPermissions(bin + "/hyprctl", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        QFile omarchy(bin + "/omarchy");
        QVERIFY(omarchy.open(QIODevice::WriteOnly));
        omarchy.write("#!/bin/sh\nexit 0\n");
        omarchy.close();
        QFile::setPermissions(bin + "/omarchy", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        QFile cf(dir.filePath("configerrors.txt"));
        QVERIFY(cf.open(QIODevice::WriteOnly));
        cf.write("");
        cf.close();

        const QString bindings = home + "/.config/hypr/bindings.lua";
        const QString state = home + "/.local/state/omakey/overrides.json";
        QDir().mkpath(QFileInfo(bindings).absolutePath());
        write(bindings, "-- existing user content\n");

        const QByteArray oldPath = qgetenv("PATH");
        const QByteArray oldHome = qgetenv("HOME");
        qputenv("PATH", (bin + ":/usr/bin:/bin").toUtf8());
        qputenv("HOME", home.toUtf8());

        Backend backend(bindings, state);

        QVariantMap rebind;
        rebind.insert("type", "rebind");
        rebind.insert("old_combo", "SUPER + F");
        rebind.insert("new_combo", "SUPER + SHIFT + F");
        rebind.insert("description", "Full screen");
        rebind.insert("kind", "lua");
        rebind.insert("arg", "hl.dsp.window.fullscreen({ mode = \"fullscreen\" })");
        backend.saveOverride(rebind, -1);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 5000);

        QCOMPARE(backend.overrides().size(), 1);
        // One snapshot, holding the state before the change: nothing.
        QCOMPARE(backend.backups().size(), 1);
        QCOMPARE(backend.backups().first().toMap().value("count").toInt(), 0);

        backend.restoreBackup(backend.backups().first().toMap().value("id").toString());
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 5000);

        // Back to no changes, and the restore is itself undoable.
        QCOMPARE(backend.overrides().size(), 0);
        QCOMPARE(backend.backups().size(), 2);

        // The managed block is gone with the change it carried.
        QFile rb(bindings);
        QVERIFY(rb.open(QIODevice::ReadOnly));
        QVERIFY(!QString::fromUtf8(rb.readAll()).contains("o.rebind(\"SUPER + SHIFT + F\""));

        qputenv("PATH", oldPath);
        qputenv("HOME", oldHome);
    }

    // Deleting the active profile has to fall back to another one and apply it:
    // a profile left "active" in name only shows no check mark and keeps
    // bindings that belong to the profile the user just deleted.
    // Dropping a change cannot restore a function whose combination another
    // change now claims; it has to stay listed as unbound rather than vanish.
    void removingAnEntryKeepsTheFunctionListedWhenItsComboIsStillTaken()
    {
        QTemporaryDir dir;
        const QString bin = dir.filePath("bin");
        const QString home = dir.filePath("home");
        QVERIFY(QDir().mkpath(bin));
        QVERIFY(QDir().mkpath(home));

        QFile hyprctl(bin + "/hyprctl");
        QVERIFY(hyprctl.open(QIODevice::WriteOnly));
        hyprctl.write("#!/bin/sh\n"
                      "case \"$1\" in\n"
                      "  reload) echo ok ;;\n"
                      "  configerrors) cat \"" + dir.filePath("configerrors.txt").toUtf8() + "\" 2>/dev/null ;;\n"
                      "esac\n");
        hyprctl.close();
        QFile::setPermissions(bin + "/hyprctl", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        QFile omarchy(bin + "/omarchy");
        QVERIFY(omarchy.open(QIODevice::WriteOnly));
        omarchy.write("#!/bin/sh\nexit 0\n");
        omarchy.close();
        QFile::setPermissions(bin + "/omarchy", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        QFile cf(dir.filePath("configerrors.txt"));
        QVERIFY(cf.open(QIODevice::WriteOnly));
        cf.write("");
        cf.close();

        const QString bindings = home + "/.config/hypr/bindings.lua";
        const QString state = home + "/.local/state/omakey/overrides.json";
        QDir().mkpath(QFileInfo(bindings).absolutePath());
        write(bindings, "-- existing user content\n");

        const QByteArray oldPath = qgetenv("PATH");
        const QByteArray oldHome = qgetenv("HOME");
        qputenv("PATH", (bin + ":/usr/bin:/bin").toUtf8());
        qputenv("HOME", home.toUtf8());

        Backend backend(bindings, state);

        QVariantMap rebind;               // A moves onto B's combination
        rebind.insert("type", "rebind");
        rebind.insert("old_combo", "SUPER + K");
        rebind.insert("new_combo", "SUPER + SPACE");
        rebind.insert("description", "A");
        rebind.insert("kind", "exec");
        rebind.insert("arg", "a");

        QVariantMap unbound;              // B is left without its combination
        unbound.insert("type", "unbind");
        unbound.insert("old_combo", "SUPER + SPACE");
        unbound.insert("description", "B");
        unbound.insert("kind", "exec");
        unbound.insert("arg", "b");

        backend.saveOverridePair(unbound, rebind, -1);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 5000);
        QCOMPARE(backend.overrides().size(), 2);

        // Removing B's unbound entry must not make B disappear: A still holds
        // its combination, so B stays recorded as unbound.
        int unbindIndex = -1;
        for (int i = 0; i < backend.overrides().size(); ++i)
            if (backend.overrides()[i].toMap().value("type").toString() == "unbind")
                unbindIndex = i;
        QVERIFY(unbindIndex >= 0);

        backend.removeOverride(unbindIndex);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 5000);

        QCOMPARE(backend.overrides().size(), 2);
        bool stillUnbound = false;
        for (const QVariant &v : backend.overrides())
            if (v.toMap().value("type").toString() == "unbind" &&
                v.toMap().value("old_combo").toString() == "SUPER + SPACE")
                stillUnbound = true;
        QVERIFY(stillUnbound);

        qputenv("PATH", oldPath);
        qputenv("HOME", oldHome);
    }

    // Profiles are the thing worth moving between machines, so a whole set has
    // to survive the round trip.
    void profilesExportAndImportRoundTrip()
    {
        QTemporaryDir dir;
        const QString bin = dir.filePath("bin");
        const QString home = dir.filePath("home");
        QVERIFY(QDir().mkpath(bin));
        QVERIFY(QDir().mkpath(home));

        QFile hyprctl(bin + "/hyprctl");
        QVERIFY(hyprctl.open(QIODevice::WriteOnly));
        hyprctl.write("#!/bin/sh\n"
                      "case \"$1\" in\n"
                      "  reload) echo ok ;;\n"
                      "  configerrors) cat \"" + dir.filePath("configerrors.txt").toUtf8() + "\" 2>/dev/null ;;\n"
                      "esac\n");
        hyprctl.close();
        QFile::setPermissions(bin + "/hyprctl", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        QFile omarchy(bin + "/omarchy");
        QVERIFY(omarchy.open(QIODevice::WriteOnly));
        omarchy.write("#!/bin/sh\nexit 0\n");
        omarchy.close();
        QFile::setPermissions(bin + "/omarchy", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        QFile cf(dir.filePath("configerrors.txt"));
        QVERIFY(cf.open(QIODevice::WriteOnly));
        cf.write("");
        cf.close();

        const QString bindings = home + "/.config/hypr/bindings.lua";
        const QString state = home + "/.local/state/omakey/overrides.json";
        QDir().mkpath(QFileInfo(bindings).absolutePath());
        write(bindings, "-- existing user content\n");

        const QByteArray oldPath = qgetenv("PATH");
        const QByteArray oldHome = qgetenv("HOME");
        qputenv("PATH", (bin + ":/usr/bin:/bin").toUtf8());
        qputenv("HOME", home.toUtf8());

        QVariantMap add;
        add.insert("type", "add");
        add.insert("new_combo", "SUPER + 1");
        add.insert("description", "Test");
        add.insert("action_type", "cmd");
        add.insert("action_value", "true");

        Backend backend(bindings, state);
        backend.ensureDefaultProfile();
        backend.saveOverride(add, -1);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 5000);
        backend.saveProfile("Work");
        QCOMPARE(backend.profiles().size(), 2);

        const QString file = dir.filePath("export.json");
        backend.exportProfiles(file);
        QVERIFY(QFileInfo::exists(file));

        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        f.close();
        QCOMPARE(root.value("profiles").toArray().size(), 2);

        // A second app instance starts empty and takes the file.
        Backend other(bindings, state + ".other");
        other.importProfiles(file);
        QTRY_VERIFY_WITH_TIMEOUT(!other.busy(), 5000);
        QCOMPARE(other.profiles().size(), 2);

        bool sawWork = false;
        for (const QVariant &v : other.profiles())
            if (v.toMap().value("name").toString() == "Work")
                sawWork = true;
        QVERIFY(sawWork);

        qputenv("PATH", oldPath);
        qputenv("HOME", oldHome);
    }

    void deletingActiveProfileFallsBack()
    {
        QTemporaryDir dir;
        const QString bin = dir.filePath("bin");
        const QString home = dir.filePath("home");
        QVERIFY(QDir().mkpath(bin));
        QVERIFY(QDir().mkpath(home));

        QFile hyprctl(bin + "/hyprctl");
        QVERIFY(hyprctl.open(QIODevice::WriteOnly));
        hyprctl.write("#!/bin/sh\n"
                      "case \"$1\" in\n"
                      "  reload) echo ok ;;\n"
                      "  configerrors) cat \"" + dir.filePath("configerrors.txt").toUtf8() + "\" 2>/dev/null ;;\n"
                      "esac\n");
        hyprctl.close();
        QFile::setPermissions(bin + "/hyprctl", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        QFile omarchy(bin + "/omarchy");
        QVERIFY(omarchy.open(QIODevice::WriteOnly));
        omarchy.write("#!/bin/sh\nexit 0\n");
        omarchy.close();
        QFile::setPermissions(bin + "/omarchy", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        QFile cf(dir.filePath("configerrors.txt"));
        QVERIFY(cf.open(QIODevice::WriteOnly));
        cf.write("");
        cf.close();

        const QString bindings = home + "/.config/hypr/bindings.lua";
        const QString state = home + "/.local/state/omakey/overrides.json";
        QDir().mkpath(QFileInfo(bindings).absolutePath());
        write(bindings, "-- existing user content\n");

        const QByteArray oldPath = qgetenv("PATH");
        const QByteArray oldHome = qgetenv("HOME");
        qputenv("PATH", (bin + ":/usr/bin:/bin").toUtf8());
        qputenv("HOME", home.toUtf8());

        auto addBinding = [](const QString &combo) {
            QVariantMap e;
            e.insert("type", "add");
            e.insert("new_combo", combo);
            e.insert("description", "Test");
            e.insert("action_type", "cmd");
            e.insert("action_value", "true");
            return e;
        };

        Backend backend(bindings, state);
        backend.ensureDefaultProfile();

        backend.saveOverride(addBinding("SUPER + 1"), -1);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 5000);
        QCOMPARE(backend.overrides().size(), 1);

        // A second profile, then one more change that only it carries.
        backend.saveProfile("Custom");
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 5000);
        backend.saveOverride(addBinding("SUPER + 2"), -1);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 5000);
        QCOMPARE(backend.overrides().size(), 2);
        QCOMPARE(backend.activeProfile(), QString("Custom"));

        backend.deleteProfile("Custom");
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 5000);

        // Back to the profile that was above it, with its bindings live.
        QCOMPARE(backend.activeProfile(), QString("Default"));
        QCOMPARE(backend.overrides().size(), 1);

        // Default is the one that cannot be deleted.
        backend.deleteProfile("Default");
        QCOMPARE(backend.activeProfile(), QString("Default"));

        qputenv("PATH", oldPath);
        qputenv("HOME", oldHome);
    }

    void profileSyncsOverridesToActiveProfile()
    {
        QTemporaryDir dir;
        const QString bin = dir.filePath("bin");
        const QString home = dir.filePath("home");
        QVERIFY(QDir().mkpath(bin));
        QVERIFY(QDir().mkpath(home));

        QFile hyprctl(bin + "/hyprctl");
        QVERIFY(hyprctl.open(QIODevice::WriteOnly));
        hyprctl.write("#!/bin/sh\n"
                      "case \"$1\" in\n"
                      "  reload) echo ok ;;\n"
                      "  configerrors) cat \"" + dir.filePath("configerrors.txt").toUtf8() + "\" 2>/dev/null ;;\n"
                      "esac\n");
        hyprctl.close();
        QFile::setPermissions(bin + "/hyprctl", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        QFile omarchy(bin + "/omarchy");
        QVERIFY(omarchy.open(QIODevice::WriteOnly));
        omarchy.write("#!/bin/sh\nexit 0\n");
        omarchy.close();
        QFile::setPermissions(bin + "/omarchy", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        QFile cf(dir.filePath("configerrors.txt"));
        QVERIFY(cf.open(QIODevice::WriteOnly));
        cf.write("");
        cf.close();

        const QString bindings = home + "/.config/hypr/bindings.lua";
        const QString state = home + "/.local/state/omakey/overrides.json";
        QDir().mkpath(QFileInfo(bindings).absolutePath());
        write(bindings, "-- existing user content\n");

        const QByteArray oldPath = qgetenv("PATH");
        const QByteArray oldHome = qgetenv("HOME");
        qputenv("PATH", (bin + ":/usr/bin:/bin").toUtf8());
        qputenv("HOME", home.toUtf8());

        Backend backend(bindings, state);
        backend.ensureDefaultProfile();
        backend.saveProfile("Custom");

        QVariantMap rebind;
        rebind.insert("type", "rebind");
        rebind.insert("old_combo", "SUPER + F");
        rebind.insert("new_combo", "SUPER + SHIFT + F");
        rebind.insert("description", "Full screen");
        rebind.insert("kind", "lua");
        rebind.insert("arg", "hl.dsp.window.fullscreen({ mode = \"fullscreen\" })");
        backend.saveOverride(rebind, -1);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 5000);

        // The active custom profile must now carry the override.
        bool foundCustom = false;
        for (const QVariant &v : backend.profiles()) {
            const QVariantMap p = v.toMap();
            if (p.value("name").toString() == "Custom") {
                foundCustom = true;
                QCOMPARE(p.value("count").toInt(), 1);
            }
        }
        QVERIFY(foundCustom);

        // Switch away and back: the override must survive.
        backend.loadProfile("Default");
        backend.loadProfile("Custom");
        QCOMPARE(backend.overrides().size(), 1);
        QCOMPARE(backend.overrides().first().toMap().value("new_combo").toString(),
                 QString("SUPER + SHIFT + F"));

        qputenv("PATH", oldPath);
        qputenv("HOME", oldHome);
    }

private:
    static void write(const QString &path, const QByteArray &contents)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(contents);
    }
};

QTEST_MAIN(OmakeyTests)
#include "omakey_tests.moc"
