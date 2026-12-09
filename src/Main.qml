import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 980
    height: 700
    minimumWidth: 680
    minimumHeight: 480
    visible: true
    title: "Omakey"
    color: theme.darkerBackground

    Material.theme: theme.dark ? Material.Dark : Material.Light
    Material.accent: theme.accent
    Material.roundedScale: theme.radius

    // Safety net: recording disables all global binds via a Hyprland submap.
    // If the window ever loses focus while recording, leave the submap so the
    // user's normal keybindings are never left disabled.
    onActiveChanged: { if (!active) backend.stopRecording() }
    onClosing: backend.stopRecording()

    property string activeTab: "all"
    property var rows: []
    property var helpSections: [
        { title: qsTr("All bindings"), body: qsTr("Shows every active keybinding — Omarchy defaults plus your changes. Use the search field to filter. The pencil icon rebinds a key, and the broken-chain icon (tooltip Unbind) removes its binding. Changed bindings appear under My changes.") },
        { title: qsTr("Rebinding a key"), body: qsTr("Click the pencil icon on any row. Hold modifiers (Super, Shift, Ctrl, Alt) and press the final key — or type it manually. Click Save and apply. Only the combination changes; the action stays the same. If the new combination is already used by another function, that function is unbound and appears under My changes. You must give it a new free combination, or the previous combination of the first function — otherwise neither function will work.") },
        { title: qsTr("Recording a combination"), body: qsTr("While recording, global hotkeys are temporarily silenced. Hold all modifiers and press the final key. Up to 4 keys (e.g. SUPER + SHIFT + CTRL + K). You can also type manually.") },
        { title: qsTr("My changes"), body: qsTr("Lists only your modifications — rebinds, new bindings and unbound keys. Use the pencil icon to edit a change and the trash icon to delete it; both have tooltips. Editing an unbound key assigns it a new combination. Deleting restores the original Omarchy binding.") },
        { title: qsTr("New binding"), body: qsTr("Adds a binding for an unassigned combination. Choose: Launch app (pick from installed apps, already-bound ones show their combo in gray), Run command (enter a shell command), or Switch profile (cycles omakey profiles). Record or type the keys, then save.") },
        { title: qsTr("Profiles"), body: qsTr("Profiles keep separate sets of changes. New profile starts empty, with all Omarchy defaults: it does not copy the changes of the profile in use, and that previous profile keeps its settings. Activate switches profiles, and the arrow buttons reorder them. Default is always present and cannot be deleted. A Switch profile binding cycles through every profile in a loop. Export and Import move every profile as one JSON file; Import asks for confirmation before replacing the current profiles.") },
        { title: qsTr("History"), body: qsTr("Every save, profile switch and restore keeps the previous state. History lists the last 20 states, newest first. Restore applies one as a normal change, so it can be undone too.") },
        { title: qsTr("Importing profiles"), body: qsTr("A profile export can contain Lua actions, which run with your permissions. Import shows a confirmation with an Allow Lua actions checkbox; leave it off for files you did not create, and a plain import refuses those files. Before replacing them, the current profiles.json is backed up next to it.") },
        { title: qsTr("Reset all"), body: qsTr("Removes every change and restores Omarchy defaults. Cannot be undone.") },
        { title: qsTr("Persistence"), body: qsTr("Everything is saved to disk immediately. After reboot, shutdown, sleep, or hibernation your last active profile and all bindings are restored. Omakey does not need to stay running.") },
        { title: qsTr("Uninstalling"), body: qsTr("Run omakey --uninstall before removing the package: it removes the managed block from bindings.lua, profiles, changes, history, backups and the themed icon overlay. Profile files exported elsewhere are kept. Package removal then deletes the binary, desktop entry and packaged icon.") }
    ]

    Shortcut { sequence: "Escape"; context: Qt.ApplicationShortcut; onActivated: { if (dlgOverlay.visible) dlgOverlay.close() } }

    // The held modifiers as SUPER/SHIFT/CTRL/ALT tokens, read from the event's
    // authoritative modifier mask rather than from guessing each key.
    function modsFrom(mods) {
        const m = []
        if (mods & Qt.MetaModifier) m.push("SUPER")
        if (mods & Qt.ShiftModifier) m.push("SHIFT")
        if (mods & Qt.ControlModifier) m.push("CTRL")
        if (mods & Qt.AltModifier) m.push("ALT")
        return m
    }

    // The modifier token a modifier KEY stands for. The compositor may report
    // Super as Key_Meta, Key_Super_L or Key_Super_R, so all of them map here.
    function modifierName(key) {
        switch (key) {
        case Qt.Key_Meta: case Qt.Key_Super_L: case Qt.Key_Super_R: return "SUPER"
        case Qt.Key_Shift: return "SHIFT"
        case Qt.Key_Control: return "CTRL"
        case Qt.Key_Alt: return "ALT"
        }
        return ""
    }

    function keyToken(event) {
        const key = event.key
        if (key >= Qt.Key_A && key <= Qt.Key_Z) return String.fromCharCode(65 + (key - Qt.Key_A))
        if (key >= Qt.Key_0 && key <= Qt.Key_9) return String(key - Qt.Key_0)
        if (key >= Qt.Key_F1 && key <= Qt.Key_F35) return "F" + (key - Qt.Key_F1 + 1)
        // SHIFT turns the digit row and punctuation into their shifted symbols;
        // map them back to the base keysym.
        if (key === Qt.Key_Exclam) return "1"
        if (key === Qt.Key_At) return "2"
        if (key === Qt.Key_NumberSign) return "3"
        if (key === Qt.Key_Dollar) return "4"
        if (key === Qt.Key_Percent) return "5"
        if (key === Qt.Key_AsciiCircum) return "6"
        if (key === Qt.Key_Ampersand) return "7"
        if (key === Qt.Key_Asterisk) return "8"
        if (key === Qt.Key_ParenLeft) return "9"
        if (key === Qt.Key_ParenRight) return "0"
        if (key === Qt.Key_Less) return "COMMA"
        if (key === Qt.Key_Greater) return "PERIOD"
        if (key === Qt.Key_Question) return "SLASH"
        if (key === Qt.Key_Underscore) return "MINUS"
        if (key === Qt.Key_Plus) return "EQUAL"
        if (key === Qt.Key_Colon) return "SEMICOLON"
        if (key === Qt.Key_QuoteDbl) return "APOSTROPHE"
        if (key === Qt.Key_BraceLeft) return "BRACKETLEFT"
        if (key === Qt.Key_BraceRight) return "BRACKETRIGHT"
        if (key === Qt.Key_Bar) return "BACKSLASH"
        if (key === Qt.Key_AsciiTilde) return "GRAVE"
        // On a Russian (ЙЦУКЕН) layout letters and punctuation arrive as
        // Cyrillic; map the produced character back to the QWERTY keysym
        // Hyprland expects, so the recorder works without switching layout.
        const t = event.text
        if (t.length === 1) {
            const c = t.toLowerCase()
            const cyr = {
                "й":"Q","ц":"W","у":"E","к":"R","е":"T","н":"Y","г":"U","ш":"I","щ":"O","з":"P",
                "ф":"A","ы":"S","в":"D","а":"F","п":"G","р":"H","о":"J","л":"K","д":"L",
                "ж":"SEMICOLON","э":"APOSTROPHE",
                "я":"Z","ч":"X","с":"C","м":"V","и":"B","т":"N","ь":"M",
                "б":"COMMA","ю":"PERIOD","х":"BRACKETLEFT","ъ":"BRACKETRIGHT","ё":"GRAVE"
            }
            if (cyr[c]) return cyr[c]
        }
        switch (key) {
        case Qt.Key_Space: return "SPACE"
        case Qt.Key_Return: case Qt.Key_Enter: return "RETURN"
        case Qt.Key_Escape: return "ESCAPE"
        case Qt.Key_Tab: case Qt.Key_Backtab: return "TAB"
        case Qt.Key_Backspace: return "BACKSPACE"
        case Qt.Key_Delete: return "DELETE"
        case Qt.Key_Home: return "HOME"
        case Qt.Key_End: return "END"
        case Qt.Key_PageUp: return "PAGEUP"
        case Qt.Key_PageDown: return "PAGEDOWN"
        case Qt.Key_Left: return "LEFT"
        case Qt.Key_Right: return "RIGHT"
        case Qt.Key_Up: return "UP"
        case Qt.Key_Down: return "DOWN"
        case Qt.Key_Comma: return "COMMA"
        case Qt.Key_Period: return "PERIOD"
        case Qt.Key_Slash: return "SLASH"
        case Qt.Key_Minus: return "MINUS"
        case Qt.Key_Equal: return "EQUAL"
        case Qt.Key_Semicolon: return "SEMICOLON"
        case Qt.Key_Apostrophe: return "APOSTROPHE"
        case Qt.Key_BracketLeft: return "BRACKETLEFT"
        case Qt.Key_BracketRight: return "BRACKETRIGHT"
        case Qt.Key_Backslash: return "BACKSLASH"
        case Qt.Key_QuoteLeft: return "GRAVE"
        case Qt.Key_Print: return "PRINT"
        }
        return ""
    }

    // Canonical enough for comparing a row with an override: case and spaces
    // are normalized, but modifier order is left to the backend.
    function comboKey(c) {
        return String(c || "").toUpperCase().split("+")
            .map(function (part) { return part.trim() })
            .filter(function (part) { return part.length > 0 })
            .join(" + ")
    }

    // Function identity for matching an unbound override with the live row of
    // the same function. A combo is not an identity: the combo of an unbound
    // function can be taken by another function, and then both still deserve a
    // row in All bindings (one Unbound, one Changed).
    function bindingIdentity(b) {
        return String(b.description || "") + "\u0001" +
               String(b.kind || "") + "\u0001" + String(b.arg || "")
    }

    function bindingState(canon) {
        const key = comboKey(canon)
        let changed = false
        for (let i = 0; i < backend.overrides.length; i++) {
            const o = backend.overrides[i]
            if (o.type === "unbind" && comboKey(o.old_combo) === key)
                return "unbound"
            if ((o.type === "rebind" || o.type === "add") && comboKey(o.new_combo) === key)
                changed = true
        }
        return changed ? "changed" : ""
    }

    function refreshRows() {
        const q = searchField.text.toLowerCase()
        const arr = []
        if (activeTab === "all") {
            const seenFunctions = {}
            for (let i = 0; i < backend.bindings.length; i++) {
                const b = backend.bindings[i]
                seenFunctions[bindingIdentity(b)] = true
                const hay = (b.combo + " " + b.description).toLowerCase()
                if (q && hay.indexOf(q) < 0) continue
                arr.push({
                    combo: b.combo || "", canon: b.canon || "",
                    description: b.description || "", kind: b.kind || "",
                    arg: b.arg || "", system: b.system === true,
                    rebindable: b.rebindable === true, state: bindingState(b.canon)
                })
            }
            // An unbound function disappears from the live keybinding list;
            // keep it visible in All bindings with an explicit "Unbound" badge
            // so the change is not invisible unless the user switches tabs.
            for (let j = 0; j < backend.overrides.length; j++) {
                const o = backend.overrides[j]
                if (o.type !== "unbind")
                    continue
                // Zoom out by function, not by combo: the freed combo may now
                // belong to the function that took it, but this one is still
                // unbound and must not silently vanish from All bindings.
                const fn = bindingIdentity(o)
                if (seenFunctions[fn])
                    continue
                const hay = ((o.old_combo || "") + " " + (o.description || "")).toLowerCase()
                if (q && hay.indexOf(q) < 0)
                    continue
                seenFunctions[fn] = true
                arr.push({
                    combo: o.old_combo || "", canon: o.old_combo || "",
                    description: o.description || "", kind: o.kind || "",
                    arg: o.arg || "", system: false, rebindable: false,
                    state: "unbound"
                })
            }
        } else {
            for (let j = 0; j < backend.overrides.length; j++) {
                const o = backend.overrides[j]
                const hay = (overrideSummary(o) + " " + overrideDesc(o)).toLowerCase()
                if (q && hay.indexOf(q) < 0) continue
                arr.push({ index: j, override: o })
            }
        }
        rows = arr
    }

    property var appMatches: []
    property string selectedAppId: ""
    property string selectedAppName: ""

    function resolveAppSelection(id) {
        selectedAppId = id
        selectedAppName = id
        for (let i = 0; i < backend.apps.length; i++) {
            const a = backend.apps[i]
            if (a.id === id || a.desktop === id) { selectedAppName = a.name; selectedAppId = a.id; break }
        }
    }

    function selectApp(a) {
        dlgActionValue = a.desktop
        resolveAppSelection(a.id)
        appMatches = []
    }

    function refreshAppMatches() {
        const q = appSearchField.text.toLowerCase()
        const arr = []
        for (let i = 0; i < backend.apps.length; i++) {
            const a = backend.apps[i]
            const hay = (a.name + " " + a.id).toLowerCase()
            if (hay.indexOf(q) >= 0) {
                arr.push({ id: a.id, name: a.name, desktop: a.desktop, boundCombo: backend.comboForApp(a.desktop) })
                if (q.length > 0 && arr.length >= 30) break
            }
        }
        appMatches = arr
    }

    Connections {
        target: backend
        function onBindingsChanged() { refreshRows() }
        function onOverridesChanged() { refreshRows() }
    }

    // ---- dialog state ----------------------------------------------------
    property string dlgMode: "rebind"          // "rebind" | "add"
    property int dlgEditIndex: -1
    property string dlgOldCombo: ""
    property string dlgKind: ""
    property string dlgArg: ""
    property string dlgActionType: "launch"
    property string dlgActionValue: ""

    function openRebind(b) {
        dlgMode = "rebind"
        dlgEditIndex = -1
        dlgOldCombo = b.canon
        dlgKind = b.kind
        dlgArg = b.arg
        // Start from the current combination so "Save" works without retyping,
        // and the user only changes what they want.
        recorderCombo = b.canon
        comboInput.text = b.canon
        descField.text = b.description
        dialogTitle.text = qsTr("Rebind keybinding")
        dlgOverlay.open()
    }

    function openAdd() {
        dlgMode = "add"
        dlgEditIndex = -1
        dlgOldCombo = ""
        dlgKind = ""
        dlgArg = ""
        dlgActionType = "launch"
        dlgActionValue = ""
        actionTypeBox.currentIndex = 0
        actionValueField.text = ""
        resolveAppSelection("")
        appSearchField.text = ""
        refreshAppMatches()
        comboInput.text = ""
        descField.text = ""
        recorderCombo = ""
        dialogTitle.text = qsTr("New binding")
        dlgOverlay.open()
    }

    function openEdit(o, idx) {
        if (o.type === "rebind") {
            dlgMode = "rebind"
            dlgEditIndex = idx
            dlgOldCombo = o.old_combo
            dlgKind = o.kind
            dlgArg = o.arg
            comboInput.text = o.new_combo
            descField.text = o.description
            recorderCombo = o.new_combo
            dialogTitle.text = qsTr("Rebind keybinding")
        } else if (o.type === "add") {
            dlgMode = "add"
            dlgEditIndex = idx
            dlgOldCombo = ""
            dlgActionType = o.action_type
            dlgActionValue = o.action_value
            const addVals = ["launch", "cmd", "cycle-profile"]
            actionTypeBox.currentIndex = Math.max(0, addVals.indexOf(o.action_type))
            actionValueField.text = o.action_value
            resolveAppSelection(o.action_type === "launch" ? o.action_value : "")
            appSearchField.text = ""
            refreshAppMatches()
            comboInput.text = o.new_combo
            descField.text = o.description
            recorderCombo = o.new_combo
            dialogTitle.text = qsTr("New binding")
        } else if (o.type === "unbind") {
            const k = o.kind || ""
            dlgEditIndex = idx
            dlgOldCombo = o.old_combo
            comboInput.text = ""
            descField.text = o.description || ""
            recorderCombo = ""
            if (k === "lua" || k === "exec") {
                // Recreate the original action with a new combination.
                dlgMode = "rebind"
                dlgKind = k
                dlgArg = o.arg || ""
                dialogTitle.text = qsTr("Rebind keybinding")
            } else {
                // The original action kind is not recreatable; let the user
                // pick a new action type for the free combination.
                dlgMode = "add"
                dlgActionType = "cmd"
                dlgActionValue = ""
                actionTypeBox.currentIndex = 1
                actionValueField.text = ""
                appSearchField.text = ""
                refreshAppMatches()
                dialogTitle.text = qsTr("New binding")
            }
        }
        dlgOverlay.open()
    }

    function updateConflict() {
        const c = recorderCombo.length ? recorderCombo : comboInput.text.trim()
        if (!c) { conflictLabel.text = ""; conflictLabel.visible = false; return }
        if (!hasKey(c)) {
            // Modifiers alone are not a complete combination.
            conflictLabel.text = qsTr("Add a key")
            conflictLabel.color = theme.darkForeground
            conflictLabel.visible = true
            return
        }
        const hit = backend.conflictFor(c, dlgMode === "rebind" ? dlgOldCombo : "")
        if (hit) {
            conflictLabel.text = qsTr("Conflict: %1").arg(hit)
            conflictLabel.color = theme.red
            conflictLabel.visible = true
        } else {
            conflictLabel.text = qsTr("No conflict")
            conflictLabel.color = theme.green
            conflictLabel.visible = true
        }
    }

    function hasKey(combo) {
        const mods = ["SUPER", "SHIFT", "CTRL", "ALT", "CONTROL"]
        const parts = String(combo || "").split(/[\s+]+/).filter(s => s && mods.indexOf(s.toUpperCase()) < 0)
        return parts.length > 0
    }

    function saveDialog() {
        const newCombo = (recorderCombo.length ? recorderCombo : comboInput.text.trim()).trim()
        const description = descField.text.trim()

        if (!newCombo || !hasKey(newCombo)) {
            conflictLabel.text = qsTr("Enter a combination")
            conflictLabel.color = theme.red
            conflictLabel.visible = true
            return
        }
        // Don't let the user save a combination that is already bound — even in
        // another profile — because updateConflict only updates the label.
        // Editing an unbound entry: the old combo is already free (and may now
        // be used by another function), so never ignore it nor emit hl.unbind.
        const editingUnbind = dlgMode === "rebind" && dlgEditIndex >= 0 &&
                               dlgEditIndex < backend.overrides.length &&
                               backend.overrides[dlgEditIndex].type === "unbind"
        // Ignore the combination the entry being edited already occupies, so
        // re-saving it unchanged does not conflict with itself.
        let ignoreCombo = ""
        if (editingUnbind) {
            ignoreCombo = ""
        } else if (dlgMode === "rebind") {
            ignoreCombo = dlgOldCombo
        } else if (dlgEditIndex >= 0 && dlgEditIndex < backend.overrides.length) {
            ignoreCombo = backend.overrides[dlgEditIndex].new_combo || ""
        }
        const conflictHit = backend.conflictFor(newCombo, ignoreCombo)
        if (conflictHit) {
            const info = backend.conflictInfo(newCombo)
            if (info && info.old_combo) {
                // Save unbind + new binding atomically.
                let unbindEntry = { type: "unbind", old_combo: info.old_combo,
                                         description: (info.description || ""),
                                         kind: (info.kind || ""), arg: (info.arg || "") }
                let newEntry = {}
                if (dlgMode === "rebind") {
                    newEntry = { type: "rebind", old_combo: editingUnbind ? "" : dlgOldCombo,
                                 new_combo: newCombo, description: description,
                                 kind: dlgKind, arg: dlgArg }
                } else {
                    let value = ""
                    if (dlgActionType !== "cycle-profile")
                        value = (dlgActionType === "launch") ? dlgActionValue : actionValueField.text.trim()
                    newEntry = { type: "add", new_combo: newCombo, description: description,
                                 action_type: dlgActionType, action_value: value }
                }
                dlgOverlay.close()
                backend.saveOverridePair(unbindEntry, newEntry, dlgEditIndex)
                return
            }
        }
        let entry = {}
        if (dlgMode === "rebind") {
            entry = { type: "rebind", old_combo: editingUnbind ? "" : dlgOldCombo,
                      new_combo: newCombo, description: description, kind: dlgKind, arg: dlgArg }
        } else {
            let value = ""
            if (dlgActionType !== "cycle-profile") {
                value = (dlgActionType === "launch") ? dlgActionValue : actionValueField.text.trim()
                if (!value) {
                    conflictLabel.text = qsTr("Enter a value")
                    conflictLabel.color = theme.red
                    conflictLabel.visible = true
                    return
                }
            }
            entry = { type: "add", new_combo: newCombo, description: description,
                      action_type: dlgActionType, action_value: value }
        }
        backend.saveOverride(entry, dlgEditIndex)
        dlgOverlay.close()
    }

    // ---- window body -----------------------------------------------------
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 12

            RowLayout {
                spacing: 12
                RowLayout {
                    spacing: 6
                    Layout.alignment: Qt.AlignVCenter
                    Accessible.name: "Omakey"

                    Label {
                        text: "Oma"
                        font.pixelSize: 22
                        font.bold: true
                        color: theme.brightForeground
                        Layout.alignment: Qt.AlignVCenter
                    }
                    KeyCap {
                        text: "key"
                        Layout.alignment: Qt.AlignVCenter
                    }
                }
                TextField {
                    id: searchField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Search bindings or keys…")
                    onTextChanged: refreshRows()
                    selectByMouse: true
                }
                BusyIndicator {
                    visible: backend.busy
                    running: backend.busy
                    Layout.preferredWidth: 22
                    Layout.preferredHeight: 22
                }
                Label {
                    text: backend.status
                    color: theme.muted
                    elide: Text.ElideMiddle
                    Layout.maximumWidth: 220
                    visible: backend.status.length > 0
                }
            }

            RowLayout {
                spacing: 8
                TabButton {
                    text: qsTr("All bindings")
                    checked: activeTab === "all"
                    onClicked: { activeTab = "all"; refreshRows() }
                }
                TabButton {
                    text: qsTr("My changes")
                    checked: activeTab === "changes"
                    onClicked: { activeTab = "changes"; refreshRows() }
                }
                TabButton {
                    text: qsTr("Instructions")
                    checked: activeTab === "help"
                    onClicked: activeTab = "help"
                }
                Item { Layout.fillWidth: true }
                SecondaryButton {
                    text: qsTr("History")
                    onClicked: historyPopup.open()
                }
                SecondaryButton {
                    text: qsTr("Profiles")
                    onClicked: profilesPopup.open()
                }
                PrimaryButton {
                    text: qsTr("New binding")
                    onClicked: openAdd()
                }
                SecondaryButton {
                    text: qsTr("Reset all")
                    onClicked: resetConfirm.open()
                }
            }

            ListView {
                id: listView
                visible: activeTab !== "help"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: rows
                spacing: 4
                ScrollBar.vertical: ScrollBar {}

                Label {
                    anchors.centerIn: parent
                    text: backend.busy ? qsTr("Loading…") : qsTr("Nothing found")
                    color: theme.darkForeground
                    visible: rows.length === 0
                }

                delegate: Rectangle {
                    width: listView.width
                    height: 54
                    radius: Math.min(4, theme.radius)
                    color: (index % 2 === 0) ? theme.background : theme.darkBackground
                    border.color: theme.selection
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 22
                        anchors.rightMargin: 14
                        spacing: 14

                        Rectangle {
                            Layout.preferredHeight: 28
                            Layout.preferredWidth: comboLabel.implicitWidth + 24
                            Layout.minimumWidth: 90
                            radius: Math.min(4, theme.radius)
                            color: theme.lighterBackground
                            Label {
                                id: comboLabel
                                anchors.centerIn: parent
                                text: activeTab === "all" ? (modelData.combo || "") : overrideSummary(modelData.override)
                                color: theme.accent
                                font.family: "monospace"
                                font.pixelSize: 12
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Label {
                                text: activeTab === "all" ? (modelData.description || "") : overrideDesc(modelData.override)
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                                color: theme.brightForeground
                                font.pixelSize: 14
                            }
                            Label {
                                visible: activeTab === "all" && (modelData.kind === "exec" || modelData.kind === "lua")
                                text: modelData.arg || ""
                                elide: Text.ElideMiddle
                                Layout.fillWidth: true
                                color: theme.darkForeground
                                font.pixelSize: 11
                                font.family: "monospace"
                            }
                        }

                        Rectangle {
                            visible: modelData.state === "changed" || modelData.state === "unbound"
                            Layout.preferredHeight: 20
                            Layout.preferredWidth: stateLabel.implicitWidth + 14
                            Layout.alignment: Qt.AlignVCenter
                            radius: 10
                            color: modelData.state === "unbound" ? theme.red : theme.accent
                            Label {
                                id: stateLabel
                                anchors.centerIn: parent
                                text: modelData.state === "unbound" ? qsTr("Unbound") : qsTr("Changed")
                                color: modelData.state === "unbound"
                                       ? theme.darkBackground : theme.accentForeground
                                font.pixelSize: 10
                                font.bold: true
                            }
                        }

                        Label {
                            visible: activeTab === "all" && modelData.system === true && !modelData.state
                            text: qsTr("System")
                            color: theme.darkForeground
                            font.pixelSize: 11
                        }

                        RowLayout {
                            spacing: 2
                            visible: activeTab === "all"
                            IconButton {
                                icon.source: "qrc:/icons/edit.svg"
                                tip: qsTr("Rebind")
                                visible: modelData.rebindable === true && modelData.state !== "unbound"
                                onClicked: openRebind(modelData)
                            }
                            IconButton {
                                icon.source: "qrc:/icons/unlink.svg"
                                tip: qsTr("Unbind")
                                visible: modelData.system !== true && modelData.state !== "unbound"
                                onClicked: backend.saveOverride({
                                    type: "unbind",
                                    old_combo: modelData.canon,
                                    description: modelData.description || "",
                                    kind: modelData.kind || "",
                                    arg: modelData.arg || ""
                                }, -1)
                            }
                        }

                        RowLayout {
                            spacing: 2
                            visible: activeTab === "changes"
                            IconButton {
                                icon.source: "qrc:/icons/edit.svg"
                                tip: qsTr("Edit")
                                onClicked: openEdit(modelData.override, modelData.index)
                            }
                            IconButton {
                                icon.source: "qrc:/icons/trash.svg"
                                tip: qsTr("Delete")
                                onClicked: backend.removeOverride(modelData.index)
                            }
                        }
                    }
                }
            }
            ScrollView {
                id: helpScroll
                visible: activeTab === "help"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                ScrollBar.vertical: ScrollBar {
                    parent: helpScroll
                    x: helpScroll.mirrored ? 0 : helpScroll.width - width
                    y: helpScroll.topPadding
                    height: helpScroll.availableHeight
                    policy: helpScroll.contentHeight > helpScroll.height
                            ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                }

                Column {
                    width: helpScroll.availableWidth
                    spacing: 16

                    Label {
                        text: qsTr("HOW TO USE OMAKEY")
                        font.pixelSize: 22
                        font.bold: true
                        color: theme.brightForeground
                        width: parent.width
                        wrapMode: Text.Wrap
                    }

                    Repeater {
                        model: helpSections
                        delegate: Column {
                            width: helpScroll.availableWidth
                            spacing: 5

                            Label {
                                text: modelData.title
                                font.pixelSize: 17
                                font.bold: true
                                color: theme.brightForeground
                                width: parent.width
                                wrapMode: Text.Wrap
                            }
                            Label {
                                text: modelData.body
                                font.pixelSize: 13
                                lineHeight: 1.3
                                color: theme.foreground
                                width: parent.width
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                }
            }
        }
    }

    function overrideSummary(o) {
        if (!o) return ""
        if (o.type === "unbind") return qsTr("unbound") + " " + (o.description || o.old_combo)
        return o.new_combo
    }
    function overrideActionLabel(o) {
        if (!o) return ""
        if (o.action_type === "launch") return qsTr("Launch app")
        if (o.action_type === "cycle-profile") return qsTr("Switch profile")
        if (o.action_type === "lua") return qsTr("Custom action")
        return o.action_type || ""
    }
    function overrideDesc(o) {
        if (!o) return ""
        if (o.type === "rebind") return qsTr("instead of %1").arg(o.old_combo) + " — " + (o.description || "")
        if (o.type === "unbind") return qsTr("Unbound:") + " " + (o.old_combo || o.description)
        return o.description || (o.action_type === "cmd" ? o.action_value : overrideActionLabel(o))
    }

    // ---- dialog overlay --------------------------------------------------
    property string recorderCombo: ""

    Rectangle {
        id: dlgOverlay
        anchors.fill: parent
        color: "#000000b0"
        visible: false
        z: 10

        function open() { visible = true; recorder.forceActiveFocus() }
        function close() { visible = false; backend.stopRecording() }

        MouseArea { anchors.fill: parent }  // blocks clicks to the underlying UI only

        Rectangle {
            width: 520
            anchors.centerIn: parent
            radius: theme.radius
            color: theme.background
            border.color: theme.selection
            border.width: 1
            height: dlgColumn.implicitHeight + 40

            ColumnLayout {
                id: dlgColumn
                anchors.fill: parent
                anchors.margins: 20
                spacing: 12

                Label {
                    id: dialogTitle
                    text: qsTr("Rebind keybinding")
                    font.pixelSize: 17
                    font.bold: true
                }

                Label {
                    visible: dlgMode === "rebind" && dlgOldCombo.length > 0
                    text: qsTr("Old combination") + ":  " + dlgOldCombo
                    color: theme.foreground
                    font.family: "monospace"
                }

                Label {
                    visible: dlgMode === "rebind"
                    text: dlgKind === "lua" ? dlgArg : (dlgKind === "exec" ? dlgArg : qsTr("Custom action"))
                    color: theme.darkForeground
                    font.family: "monospace"
                    elide: Text.ElideMiddle
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                }

                TextField {
                    id: descField
                    objectName: "descField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Description")
                    selectByMouse: true
                }

                Label {
                    text: qsTr("New combination")
                    font.pixelSize: 12
                    color: theme.darkForeground
                }

                Rectangle {
                    id: recorder
                    Layout.fillWidth: true
                    Layout.preferredHeight: 46
                    radius: Math.min(4, theme.radius)
                    color: theme.darkBackground
                    border.color: recorder.activeFocus ? theme.accent : theme.selection
                    border.width: 2
                    activeFocusOnTab: true

                    // Only block global binds while the recorder is actually
                    // focused, so the user can still switch keyboard layout or
                    // use other hotkeys while typing in the description field.
                    onActiveFocusChanged: {
                        if (recorder.activeFocus)
                            backend.startRecording()
                        else
                            backend.stopRecording()
                    }

                    property var heldMods: []
                    property string heldKey: ""
                    property bool locked: false

                    Label {
                        anchors.centerIn: parent
                        text: recorderCombo.length ? recorderCombo : qsTr("Hold modifiers and press a key")
                        color: recorderCombo.length ? theme.accent : theme.darkForeground
                        font.family: recorderCombo.length ? "monospace" : ""
                    }

                    MouseArea { anchors.fill: parent; onClicked: recorder.forceActiveFocus() }

                    Keys.onPressed: function (event) {
                        event.accepted = true
                        // A bare Escape exits the recording submap and closes the
                        // dialog (SUPER + Escape etc. still record as a combo).
                        if (event.key === Qt.Key_Escape && !(event.modifiers & (Qt.MetaModifier | Qt.ShiftModifier | Qt.ControlModifier | Qt.AltModifier))) {
                            dlgOverlay.close()
                            return
                        }
                        const k = keyToken(event)
                        if (k) {
                            // A real key completes the chord. Merge the accumulated
                            // modifiers with the event's mask (union), so none is
                            // ever dropped even if the mask is incomplete. After a
                            // completed chord, a fresh key starts a new chord, so
                            // stale modifiers are discarded.
                            recorder.heldKey = k
                            const maskMods = modsFrom(event.modifiers)
                            if (recorder.locked) {
                                recorder.heldMods = maskMods.slice()
                            } else {
                                for (let i = 0; i < maskMods.length; i++) {
                                    if (recorder.heldMods.indexOf(maskMods[i]) < 0)
                                        recorder.heldMods.push(maskMods[i])
                                }
                            }
                            recorder.locked = true
                        } else {
                            // A modifier alone accumulates, so SUPER + SHIFT +
                            // CTRL + ALT + K all register.
                            const m = modifierName(event.key)
                            if (m) {
                                if (recorder.locked) {
                                    // Starting a fresh chord after a completed one.
                                    recorder.locked = false
                                    recorder.heldKey = ""
                                    recorder.heldMods = []
                                }
                                if (recorder.heldMods.indexOf(m) < 0)
                                    recorder.heldMods.push(m)
                            }
                        }
                        recorder.emitCombo()
                    }

                    Keys.onReleased: function (event) {
                        event.accepted = true
                        if (recorder.locked)
                            return
                        const m = modifierName(event.key)
                        if (m) {
                            const i = recorder.heldMods.indexOf(m)
                            if (i >= 0)
                                recorder.heldMods.splice(i, 1)
                            recorder.emitCombo()
                        }
                    }

                    function emitCombo() {
                        const order = ["SUPER", "SHIFT", "CTRL", "ALT"]
                        const mods = recorder.heldMods.slice().sort((a, b) => order.indexOf(a) - order.indexOf(b))
                        let parts = mods.slice()
                        if (recorder.heldKey) parts.push(recorder.heldKey)
                        recorderCombo = parts.join(" + ")
                        comboInput.text = recorderCombo
                        updateConflict()
                    }
                }

                TextField {
                    id: comboInput
                    Layout.fillWidth: true
                    placeholderText: qsTr("Or type it manually: SUPER + SHIFT + K")
                    selectByMouse: true
                    onTextChanged: { if (text !== recorderCombo) { recorderCombo = ""; updateConflict() } }
                }

                Label {
                    id: conflictLabel
                    visible: false
                    Layout.fillWidth: true
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
                ColumnLayout {
                    visible: dlgMode === "add"
                    spacing: 8
                    Layout.fillWidth: true

                    ComboBox {
                        id: actionTypeBox
                        Layout.fillWidth: true
                        model: [ qsTr("Launch app"), qsTr("Run command"), qsTr("Switch profile") ]
                        onActivated: dlgActionType = ["launch", "cmd", "cycle-profile"][currentIndex]
                        Component.onCompleted: {
                            const vals = ["launch", "cmd", "cycle-profile"]
                            currentIndex = Math.max(0, vals.indexOf(dlgActionType))
                        }
                    }

                    // App picker for "Launch app": search, then show icon + name.
                    ColumnLayout {
                        id: appPickerCol
                        objectName: "appPickerCol"
                        visible: dlgActionType === "launch"
                        spacing: 8
                        Layout.fillWidth: true

                        Rectangle {
                            visible: selectedAppId.length > 0
                            Layout.fillWidth: true
                            Layout.preferredHeight: 36
                            radius: Math.min(4, theme.radius)
                            color: theme.lighterBackground
                            border.color: theme.selection
                            border.width: 1
                            Label {
                                anchors.centerIn: parent
                                text: selectedAppName
                                elide: Text.ElideRight
                                width: parent.width - 36
                                color: theme.brightForeground
                                font.pixelSize: 14
                            }
                            Label {
                                anchors.right: parent.right
                                anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                text: "✕"
                                color: clearMouse.containsMouse ? theme.red : theme.darkForeground
                                font.pixelSize: 14
                                MouseArea {
                                    id: clearMouse
                                    anchors.fill: parent
                                    anchors.margins: -10
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        selectedAppId = ""
                                        selectedAppName = ""
                                        dlgActionValue = ""
                                        appSearchField.text = ""
                                        refreshAppMatches()
                                    }
                                }
                            }
                        }

                        TextField {
                            id: appSearchField
                            Layout.fillWidth: true
                            placeholderText: qsTr("Search apps…")
                            selectByMouse: true
                            onTextChanged: refreshAppMatches()
                        }

                        ListView {
                            id: appSuggest
                            objectName: "appSuggest"
                            visible: appMatches.length > 0
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.min(320, appMatches.length * 40 + 4)
                            clip: true
                            model: appMatches
                            spacing: 2
                            ScrollBar.vertical: ScrollBar {}

                            delegate: Rectangle {
                                width: appSuggest.width
                                height: 40
                                radius: Math.min(4, theme.radius)
                                color: appMouse.containsMouse ? theme.lighterBackground : theme.darkBackground
                                border.color: theme.selection
                                border.width: 1
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    spacing: 8
                                    Label {
                                        text: modelData.name
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                        color: theme.brightForeground
                                    }
                                    Label {
                                        visible: modelData.boundCombo.length > 0
                                        text: modelData.boundCombo
                                        color: theme.darkForeground
                                        font.family: "monospace"
                                        font.pixelSize: 10
                                    }
                                }
                                MouseArea {
                                    id: appMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: selectApp(modelData)
                                }
                            }
                        }
                    }

                    // Generic value field for the other action types.
                    TextField {
                        id: actionValueField
                        visible: dlgActionType !== "launch" && dlgActionType !== "cycle-profile"
                        Layout.fillWidth: true
                        placeholderText: qsTr("e.g. systemctl suspend")
                        selectByMouse: true
                        onTextChanged: dlgActionValue = text
                    }
                }

                RowLayout {
                    
                    Layout.alignment: Qt.AlignRight
                    spacing: 8
                    SecondaryButton { text: qsTr("Cancel"); onClicked: dlgOverlay.close() }
                    PrimaryButton {
                        text: qsTr("Save and apply")
                        onClicked: saveDialog()
                    }
                }
            }
        }
    }

    // ---- history ---------------------------------------------------------
    // Every save, profile switch and restore keeps the state it replaced, so a
    // wrong click is recoverable without hand-editing the files.
    Popup {
        id: historyPopup
        x: (win.width - width) / 2
        y: (win.height - height) / 2
        modal: true
        padding: 20
        width: 480
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        function whenLabel(ms) {
            const d = new Date(Number(ms))
            if (isNaN(d.getTime()))
                return ""
            return Qt.formatDateTime(d, "dd MMM yyyy, HH:mm:ss")
        }

        ColumnLayout {
            width: historyPopup.availableWidth
            spacing: 12

            Label { text: qsTr("History"); font.pixelSize: 17; font.bold: true }
            Label {
                text: qsTr("The last 20 saved states, newest first. Restoring one applies it as a normal change, so it can be undone too.")
                color: theme.darkForeground
                font.pixelSize: 11
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }

            ListView {
                id: historyList
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(300, Math.max(1, backend.backups.length) * 44 + 4)
                clip: true
                model: backend.backups
                spacing: 2
                ScrollBar.vertical: ScrollBar {}

                Label {
                    anchors.centerIn: parent
                    text: qsTr("No saved states yet")
                    color: theme.darkForeground
                    visible: backend.backups.length === 0
                }

                delegate: Rectangle {
                    width: historyList.width
                    height: 44
                    radius: Math.min(4, theme.radius)
                    color: theme.darkBackground
                    border.color: theme.selection
                    border.width: 1
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 8
                        spacing: 8
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Label {
                                text: historyPopup.whenLabel(modelData.when)
                                color: theme.brightForeground
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                            Label {
                                text: modelData.count === 0
                                      ? qsTr("No changes")
                                      : qsTr("%n changes", "", modelData.count)
                                color: theme.darkForeground
                                font.pixelSize: 11
                            }
                        }
                        SecondaryButton {
                            text: qsTr("Restore")
                            onClicked: {
                                // restoreBackup() synchronously emits backupsChanged,
                                // which resets the ListView and destroys this delegate.
                                // Close first and keep the id in a local, or the next
                                // statement resolves ids through a dead context.
                                const id = modelData.id
                                historyPopup.close()
                                backend.restoreBackup(id)
                            }
                        }
                    }
                }
            }

            SecondaryButton {
                text: qsTr("Close")
                Layout.alignment: Qt.AlignRight
                onClicked: historyPopup.close()
            }
        }
    }

    // ---- reset confirmation ---------------------------------------------
    Popup {
        id: resetConfirm
        x: (win.width - width) / 2
        y: (win.height - height) / 2
        modal: true
        padding: 20
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        ColumnLayout {
            spacing: 12
            Label {
                text: qsTr("Remove every binding omakey added and restore the defaults?")
                Layout.maximumWidth: 320
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                SecondaryButton { text: qsTr("Cancel"); onClicked: resetConfirm.close() }
                PrimaryButton {
                    text: qsTr("Reset all")
                    onClicked: { resetConfirm.close(); backend.resetAll() }
                }
            }
        }
    }

    // ---- profiles ---------------------------------------------------------
    Popup {
        id: profilesPopup
        x: (win.width - width) / 2
        y: (win.height - height) / 2
        modal: true
        padding: 20
        width: 480
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onOpened: backend.ensureDefaultProfile()

        ColumnLayout {
            width: profilesPopup.availableWidth
            spacing: 12

            Label { text: qsTr("Profiles"); font.pixelSize: 17; font.bold: true }

            RowLayout {
                TextField {
                    id: profileNameField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Profile name")
                    selectByMouse: true
                }
                PrimaryButton {
                    text: qsTr("New profile")
                    enabled: profileNameField.text.trim().length > 0
                    onClicked: { backend.createProfile(profileNameField.text.trim()); profileNameField.text = "" }
                }
            }

            ListView {
                id: profilesList
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(240, backend.profiles.length * 42 + 4)
                clip: true
                model: backend.profiles
                spacing: 2
                ScrollBar.vertical: ScrollBar {}

                delegate: Rectangle {
                    width: profilesList.width
                    height: 44
                    radius: Math.min(4, theme.radius)
                    color: modelData.active ? theme.lighterBackground : theme.darkBackground
                    border.color: theme.selection
                    border.width: 1
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 8
                        spacing: 8
                        Label {
                            text: modelData.name === "Default" ? qsTr("Default") : modelData.name
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            color: theme.brightForeground
                        }
                        Label {
                            text: qsTr("%n bindings", "", modelData.count)
                            color: theme.darkForeground
                            font.pixelSize: 11
                            Layout.preferredWidth: 72
                            horizontalAlignment: Text.AlignRight
                        }
                        // Up / Down reorder buttons
                        Item {
                            implicitWidth: 22; implicitHeight: 22
                            visible: modelData.name !== "Default"
                            opacity: upMouse.containsMouse ? 1.0 : 0.4
                            Label {
                                anchors.centerIn: parent
                                text: "▲"; color: theme.muted; font.pixelSize: 12
                            }
                            ToolTip.visible: upMouse.containsMouse
                            ToolTip.text: qsTr("Move up")
                            ToolTip.delay: 200
                            MouseArea {
                                id: upMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: backend.moveProfileUp(modelData.name)
                            }
                        }
                        Item {
                            implicitWidth: 22; implicitHeight: 22
                            visible: modelData.name !== "Default"
                            opacity: downMouse.containsMouse ? 1.0 : 0.4
                            Label {
                                anchors.centerIn: parent
                                text: "▼"; color: theme.muted; font.pixelSize: 12
                            }
                            ToolTip.visible: downMouse.containsMouse
                            ToolTip.text: qsTr("Move down")
                            ToolTip.delay: 200
                            MouseArea {
                                id: downMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: backend.moveProfileDown(modelData.name)
                            }
                        }
                        Item {
                            implicitWidth: 32
                            implicitHeight: 32
                            Image {
                                anchors.centerIn: parent
                                source: modelData.active ? "qrc:/icons/check-active.svg" : "qrc:/icons/check.svg"
                                width: 22
                                height: 22
                                fillMode: Image.PreserveAspectFit
                            }
                            ToolTip.visible: activateMouse.containsMouse
                            ToolTip.text: qsTr("Activate")
                            ToolTip.delay: 200
                            MouseArea {
                                id: activateMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: backend.loadProfile(modelData.name)
                            }
                        }
                        Item {
                            implicitWidth: 32
                            implicitHeight: 32
                            visible: modelData.name !== "Default"
                            Image {
                                anchors.centerIn: parent
                                source: "qrc:/icons/trash.svg"
                                width: 22
                                height: 22
                                fillMode: Image.PreserveAspectFit
                            }
                            ToolTip.visible: deleteMouse.containsMouse
                            ToolTip.text: qsTr("Delete")
                            ToolTip.delay: 200
                            MouseArea {
                                id: deleteMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: { deleteProfileConfirm.profileName = modelData.name; deleteProfileConfirm.open() }
                            }
                        }
                    }
                }
            }

            // Moving a whole set of profiles between machines, or keeping a
            // copy before experimenting, without touching the state directory.
            Label {
                text: qsTr("Share or back up every profile as one file")
                color: theme.darkForeground
                font.pixelSize: 11
                Layout.fillWidth: true
            }
            RowLayout {
                TextField {
                    id: profilesPathField
                    Layout.fillWidth: true
                    selectByMouse: true
                    placeholderText: qsTr("File path")
                    Component.onCompleted: text = backend.defaultProfilesPath()
                }
                SecondaryButton {
                    text: qsTr("Export")
                    onClicked: backend.exportProfiles(profilesPathField.text)
                }
                PrimaryButton {
                    text: qsTr("Import")
                    onClicked: {
                        importConfirm.path = profilesPathField.text
                        importConfirm.open()
                    }
                }
            }

            SecondaryButton {
                text: qsTr("Close")
                Layout.alignment: Qt.AlignRight
                onClicked: profilesPopup.close()
            }
        }
    }

    // ---- import confirmation ----------------------------------------------
    // Import replaces every profile and may carry Lua actions, which Hyprland
    // executes. The checkbox is the explicit trust decision; the safe path
    // refuses Lua and leaves the current profiles untouched.
    Popup {
        id: importConfirm
        property string path: ""
        x: (win.width - width) / 2
        y: (win.height - height) / 2
        modal: true
        padding: 20
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        onOpened: allowLua.checked = false

        ColumnLayout {
            spacing: 12
            Label {
                text: qsTr("Replace every profile with the file \"%1\"? The current profiles are backed up next to profiles.json.").arg(importConfirm.path)
                Layout.maximumWidth: 340
                wrapMode: Text.Wrap
            }
            CheckBox {
                id: allowLua
                text: qsTr("Allow Lua actions from this file")
            }
            Label {
                text: qsTr("Lua actions run with your permissions. Only allow them for a file you trust.")
                color: theme.darkForeground
                font.pixelSize: 11
                Layout.maximumWidth: 340
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                SecondaryButton { text: qsTr("Cancel"); onClicked: importConfirm.close() }
                PrimaryButton {
                    text: qsTr("Import")
                    onClicked: {
                        const path = importConfirm.path
                        const trusted = allowLua.checked
                        importConfirm.close()
                        profilesPopup.close()
                        if (trusted)
                            backend.importProfilesTrusted(path)
                        else
                            backend.importProfiles(path)
                    }
                }
            }
        }
    }

    // ---- delete profile confirmation --------------------------------------
    Popup {
        id: deleteProfileConfirm
        property string profileName: ""
        x: (win.width - width) / 2
        y: (win.height - height) / 2
        modal: true
        padding: 20
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        ColumnLayout {
            spacing: 12
            Label {
                text: qsTr("Delete profile \"%1\"?").arg(deleteProfileConfirm.profileName)
                Layout.maximumWidth: 320
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                SecondaryButton { text: qsTr("Cancel"); onClicked: deleteProfileConfirm.close() }
                PrimaryButton {
                    text: qsTr("Delete")
                    onClicked: { backend.deleteProfile(deleteProfileConfirm.profileName); deleteProfileConfirm.close() }
                }
            }
        }
    }

    Component.onCompleted: {
        refreshRows()
        backend.reload()
        focusTimer.start()
    }

    // A freshly launched Wayland window is not always focused by the
    // compositor; request activation (a few times, since a request made before
    // the surface is mapped can be ignored) so Hyprland's window-close keys
    // (SUPER+W / SUPER+Q) act on omakey rather than the previous window.
    Timer {
        id: focusTimer
        interval: 150
        running: false
        repeat: true
        property int tries: 0
        onTriggered: {
            win.requestActivate()
            if (++tries >= 6)
                stop()
        }
    }
}
