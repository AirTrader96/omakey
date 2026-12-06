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
    color: "#0e0e10"

    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: theme.radius

    // Safety net: recording disables all global binds via a Hyprland submap.
    // If the window ever loses focus while recording, leave the submap so the
    // user's normal keybindings are never left disabled.
    onActiveChanged: { if (!active) backend.stopRecording() }
    onClosing: backend.stopRecording()

    property string activeTab: "all"
    property var rows: []
    property bool helpVisible: false

    Shortcut { sequence: "?"; context: Qt.ApplicationShortcut; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequences: [StandardKey.Quit]; context: Qt.ApplicationShortcut; onActivated: Qt.quit() }
    Shortcut { sequence: "/"; context: Qt.ApplicationShortcut; onActivated: searchField.forceActiveFocus() }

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

    function keyToken(key) {
        if (key >= Qt.Key_A && key <= Qt.Key_Z) return String.fromCharCode(65 + (key - Qt.Key_A))
        if (key >= Qt.Key_0 && key <= Qt.Key_9) return String(key - Qt.Key_0)
        if (key >= Qt.Key_F1 && key <= Qt.Key_F35) return "F" + (key - Qt.Key_F1 + 1)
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

    function refreshRows() {
        const q = searchField.text.toLowerCase()
        const arr = []
        if (activeTab === "all") {
            for (let i = 0; i < backend.bindings.length; i++) {
                const b = backend.bindings[i]
                const hay = (b.combo + " " + b.description).toLowerCase()
                if (q && hay.indexOf(q) < 0) continue
                arr.push(b)
            }
        } else {
            for (let j = 0; j < backend.overrides.length; j++) {
                const o = backend.overrides[j]
                arr.push({ index: j, override: o })
            }
        }
        rows = arr
    }

    property var appMatches: []
    property string selectedAppId: ""
    property string selectedAppName: ""
    property string reassignOldCombo: ""
    property string reassignDesc: ""
    property string reassignKind: ""
    property string reassignArg: ""

    function resolveAppSelection(id) {
        selectedAppId = id
        selectedAppName = id
        for (let i = 0; i < backend.apps.length; i++) {
            const a = backend.apps[i]
            if (a.id === id) { selectedAppName = a.name; break }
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
    property string dlgDescription: ""
    property string dlgNewCombo: ""

    function openRebind(b) {
        dlgMode = "rebind"
        dlgEditIndex = -1
        dlgOldCombo = b.canon
        dlgKind = b.kind
        dlgArg = b.arg
        dlgDescription = b.description
        // Start from the current combination so "Save" works without retyping,
        // and the user only changes what they want.
        dlgNewCombo = b.canon
        recorderCombo = b.canon
        comboInput.text = b.canon
        comboInput.enabled = true
        descField.text = b.description
        reassignSection.visible = false
        reassignComboField.text = ""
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
        dlgDescription = ""
        dlgNewCombo = ""
        comboInput.text = ""
        comboInput.enabled = true
        descField.text = ""
        recorderCombo = ""
        reassignSection.visible = false
        reassignComboField.text = ""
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
            dlgDescription = o.description
            dlgNewCombo = o.new_combo
            comboInput.text = o.new_combo
            descField.text = o.description
            recorderCombo = o.new_combo
            comboInput.enabled = true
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
            dlgDescription = o.description
            dlgNewCombo = o.new_combo
            comboInput.text = o.new_combo
            descField.text = o.description
            recorderCombo = o.new_combo
            comboInput.enabled = true
            dialogTitle.text = qsTr("New binding")
        }
        reassignSection.visible = false
        reassignComboField.text = ""
        dlgOverlay.open()
    }

    function updateConflict() {
        const c = recorderCombo.length ? recorderCombo : comboInput.text.trim()
        if (!c) { conflictLabel.text = ""; conflictLabel.visible = false; return }
        if (!hasKey(c)) {
            // Modifiers alone are not a complete combination.
            conflictLabel.text = qsTr("Add a key")
            conflictLabel.color = "#565f89"
            conflictLabel.visible = true
            return
        }
        const hit = backend.conflictFor(c, dlgMode === "rebind" ? dlgOldCombo : "")
        if (hit) {
            conflictLabel.text = qsTr("Conflict: %1").arg(hit)
            conflictLabel.color = "#f7768e"
            conflictLabel.visible = true
        } else {
            conflictLabel.text = qsTr("No conflict")
            conflictLabel.color = "#9ece6a"
            conflictLabel.visible = true
        }
    }

    function updateReassignConflict() {
        const combo = reassignComboField.text.trim()
        if (!combo || !hasKey(combo)) {
            reassignConflictLabel.visible = false
            return
        }
        const hit = backend.conflictFor(combo, reassignOldCombo)
        if (hit) {
            reassignConflictLabel.text = qsTr("Conflict: %1").arg(hit)
            reassignConflictLabel.visible = true
        } else {
            reassignConflictLabel.visible = false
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
            conflictLabel.color = "#f7768e"
            conflictLabel.visible = true
            return
        }
        // Don't let the user save a combination that is already bound — even in
        // another profile — because updateConflict only updates the label.
        const conflictHit = backend.conflictFor(newCombo, dlgMode === "rebind" ? dlgOldCombo : "")
        if (conflictHit) {
            conflictLabel.text = qsTr("Conflict: %1").arg(conflictHit)
            conflictLabel.color = "#e0af68"
            conflictLabel.visible = true
            reassignSection.visible = true
            const info = backend.conflictInfo(newCombo)
            reassignOldCombo = (info && info.old_combo) ? info.old_combo : ""
            reassignDesc = (info && info.description) ? info.description : conflictHit
            reassignKind = (info && info.kind) ? info.kind : ""
            reassignArg = (info && info.arg) ? info.arg : ""
            // Move focus to the reassign field so key presses go there.
            recorder.forceActiveFocus()
            reassignRecorder.forceActiveFocus()
            return
        }
        let entry = {}
        if (dlgMode === "rebind") {
            entry = { type: "rebind", old_combo: dlgOldCombo, new_combo: newCombo,
                      description: description, kind: dlgKind, arg: dlgArg }
        } else {
            let value = ""
            if (dlgActionType !== "cycle-profile") {
                value = (dlgActionType === "launch") ? dlgActionValue : actionValueField.text.trim()
                if (!value) {
                    conflictLabel.text = qsTr("Enter a value")
                    conflictLabel.color = "#f7768e"
                    conflictLabel.visible = true
                    return
                }
            }
            entry = { type: "add", new_combo: newCombo, description: description,
                      action_type: dlgActionType, action_value: value }
        }
        dlgOverlay.close()
        backend.saveOverride(entry, dlgEditIndex)
    }

    function saveReassign() {
        // Save the new binding (the one taking over the combo).
        const newCombo = (recorderCombo.length ? recorderCombo : comboInput.text.trim()).trim()
        const description = descField.text.trim()
        let entry = {}
        if (dlgMode === "rebind") {
            entry = { type: "rebind", old_combo: dlgOldCombo, new_combo: newCombo,
                      description: description, kind: dlgKind, arg: dlgArg }
        } else {
            let value = ""
            if (dlgActionType !== "cycle-profile")
                value = (dlgActionType === "launch") ? dlgActionValue : actionValueField.text.trim()
            entry = { type: "add", new_combo: newCombo, description: description,
                      action_type: dlgActionType, action_value: value }
        }
        // Save the displaced binding: either unbind it or rebind to the replacement combo.
        const replaceCombo = reassignComboField.text.trim()
        if (replaceCombo && hasKey(replaceCombo)) {
            // Don't allow the replacement to conflict with yet another binding.
            if (backend.conflictFor(replaceCombo, reassignOldCombo)) {
                reassignConflictLabel.text = qsTr("Conflict: %1").arg(backend.conflictFor(replaceCombo, reassignOldCombo))
                reassignConflictLabel.visible = true
                return
            }
            let replaceEntry = {
                type: "rebind",
                old_combo: reassignOldCombo,
                new_combo: replaceCombo,
                description: reassignDesc,
                kind: reassignKind,
                arg: reassignArg
            }
            backend.saveOverride(replaceEntry, -1)
        } else {
            // No replacement — just unbind the old one.
            backend.saveOverride({ type: "unbind", old_combo: reassignOldCombo }, -1)
        }
        backend.saveOverride(entry, dlgEditIndex)
        reassignSection.visible = false
        conflictLabel.visible = false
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
                Label {
                    text: "Omakey"
                    font.pixelSize: 22
                    font.bold: true
                    color: theme.accent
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
                    color: "#7a7f95"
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
                    color: "#565f89"
                    visible: rows.length === 0
                }

                delegate: Rectangle {
                    width: listView.width
                    height: 54
                    radius: Math.min(4, theme.radius)
                    color: (index % 2 === 0) ? "#16161e" : "#111118"
                    border.color: "#1f2335"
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
                            color: "#24283b"
                            Label {
                                id: comboLabel
                                anchors.centerIn: parent
                                text: activeTab === "all" ? modelData.combo : overrideSummary(modelData.override)
                                color: "#e0af68"
                                font.family: "monospace"
                                font.pixelSize: 12
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Label {
                                text: activeTab === "all" ? modelData.description : overrideDesc(modelData.override)
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                                color: "#c0caf5"
                                font.pixelSize: 14
                            }
                            Label {
                                visible: activeTab === "all" && (modelData.kind === "exec" || modelData.kind === "lua")
                                text: modelData.arg
                                elide: Text.ElideMiddle
                                Layout.fillWidth: true
                                color: "#565f89"
                                font.pixelSize: 11
                                font.family: "monospace"
                            }
                        }

                        Label {
                            visible: activeTab === "all" && modelData.system
                            text: qsTr("System")
                            color: "#565f89"
                            font.pixelSize: 11
                        }

                        RowLayout {
                            spacing: 6
                            visible: activeTab === "all"
                            PrimaryButton {
                                text: qsTr("Rebind")
                                visible: modelData.rebindable
                                onClicked: openRebind(modelData)
                            }
                            SecondaryButton {
                                text: qsTr("Unbind")
                                visible: !modelData.system && !modelData.rebindable
                                onClicked: backend.saveOverride({ type: "unbind", old_combo: modelData.canon }, -1)
                            }
                        }

                        RowLayout {
                            spacing: 6
                            visible: activeTab === "changes"
                            SecondaryButton {
                                text: qsTr("Edit")
                                onClicked: openEdit(modelData.override, modelData.index)
                            }
                            SecondaryButton {
                                text: qsTr("Delete")
                                onClicked: backend.removeOverride(modelData.index)
                            }
                        }
                    }
                }
            }
            Label {
                visible: activeTab === "help"
                Layout.fillWidth: true
                Layout.fillHeight: true
                wrapMode: Text.Wrap
                color: "#c0caf5"
                text: qsTr("HOW TO USE OMAKEY") + "\n\n" +
                    qsTr("All bindings") + "\n" + qsTr("Shows every active keybinding — Omarchy defaults plus your changes. Use the search field to filter. Click the pencil to rebind or Unbind to remove. Changed bindings appear under My changes.") + "\n\n" +
                    qsTr("Rebinding a key") + "\n" + qsTr("Click the pencil on any row. Hold modifiers (Super, Shift, Ctrl, Alt) and press the final key — or type manually. Click Save and apply. Only the combination changes; the action stays the same.") + "\n\n" +
                    qsTr("Recording a combination") + "\n" + qsTr("While recording, global hotkeys are temporarily silenced. Hold all modifiers and press the final key. Up to 4 keys (e.g. SUPER + SHIFT + CTRL + K). You can also type manually.") + "\n\n" +
                    qsTr("My changes") + "\n" + qsTr("Lists only your modifications — rebinds, new bindings, unbound keys. Each can be edited or removed. Deleting restores the original Omarchy binding.") + "\n\n" +
                    qsTr("New binding") + "\n" + qsTr("Adds a binding for an unassigned combination. Choose: Launch app (pick from installed apps, already-bound ones show their combo in gray), Run command (enter a shell command), or Switch profile (cycles omakey profiles). Record or type the keys, then save.") + "\n\n" +
                    qsTr("Profiles") + "\n" + qsTr("Save different sets of changes and switch between them. Save current stores your setup. Activate switches profiles. Arrow buttons reorder. Default is always present and cannot be deleted. Switch profile action in New binding creates a cycle hotkey.") + "\n\n" +
                    qsTr("Reset all") + "\n" + qsTr("Removes every change and restores Omarchy defaults. Cannot be undone.") + "\n\n" +
                    qsTr("Persistence") + "\n" + qsTr("Everything is saved to disk immediately. After reboot, shutdown, sleep, or hibernation your last active profile and all bindings are restored. Omakey does not need to stay running.")
            }
        }
    }

    function overrideSummary(o) {
        if (o.type === "unbind") return qsTr("unbound") + " " + o.old_combo
        return o.new_combo
    }
    function overrideDesc(o) {
        if (o.type === "rebind") return qsTr("instead of %1").arg(o.old_combo) + " — " + (o.description || "")
        if (o.type === "unbind") return qsTr("Unbound %1").arg(o.old_combo)
        return o.description || (o.action_type === "cmd" ? o.action_value : o.action_type)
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
            color: "#1a1b26"
            border.color: "#292e42"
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
                    color: "#a9b1d6"
                    font.family: "monospace"
                }

                Label {
                    visible: dlgMode === "rebind"
                    text: dlgKind === "lua" ? dlgArg : (dlgKind === "exec" ? dlgArg : qsTr("Custom action"))
                    color: "#565f89"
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
                    color: "#565f89"
                }

                Rectangle {
                    id: recorder
                    Layout.fillWidth: true
                    Layout.preferredHeight: 46
                    radius: Math.min(4, theme.radius)
                    color: "#111118"
                    border.color: recorder.activeFocus ? theme.accent : "#292e42"
                    border.width: 2
                    focus: true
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
                        color: recorderCombo.length ? "#e0af68" : "#565f89"
                        font.family: recorderCombo.length ? "monospace" : ""
                    }

                    MouseArea { anchors.fill: parent; onClicked: recorder.forceActiveFocus() }

                    Keys.onPressed: function (event) {
                        event.accepted = true
                        const k = keyToken(event.key)
                        if (k) {
                            // A real key completes the chord. Merge the accumulated
                            // modifiers with the event's mask (union), so none is
                            // ever dropped even if the mask is incomplete.
                            recorder.heldKey = k
                            const maskMods = modsFrom(event.modifiers)
                            for (let i = 0; i < maskMods.length; i++) {
                                if (recorder.heldMods.indexOf(maskMods[i]) < 0)
                                    recorder.heldMods.push(maskMods[i])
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
                    id: reassignSection
                    visible: false
                    spacing: 6
                    Layout.fillWidth: true
                    Label {
                        text: qsTr("Assign a new combination for") + " \"" + reassignDesc + "\"" + " — " + qsTr("or leave empty to unbind it")
                        color: "#e0af68"
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                    Rectangle {
                        id: reassignRecorder
                        Layout.fillWidth: true
                        Layout.preferredHeight: 42
                        radius: Math.min(4, theme.radius)
                        color: "#111118"
                        border.color: reassignRecorder.activeFocus ? theme.accent : "#292e42"
                        border.width: 2
                        focus: true
                        activeFocusOnTab: true

                        Label {
                            anchors.centerIn: parent
                            text: reassignComboField.text.length ? reassignComboField.text : qsTr("Click and press keys to record")
                            color: reassignComboField.text.length ? "#e0af68" : "#565f89"
                            font.family: reassignComboField.text.length ? "monospace" : ""
                        }

                        MouseArea { anchors.fill: parent; onClicked: reassignRecorder.forceActiveFocus() }

                        Keys.onPressed: function (event) {
                            event.accepted = true
                            let parts = []
                            const mods = event.modifiers
                            if (mods & Qt.MetaModifier) parts.push("SUPER")
                            if (mods & Qt.ShiftModifier) parts.push("SHIFT")
                            if (mods & Qt.ControlModifier) parts.push("CTRL")
                            if (mods & Qt.AltModifier) parts.push("ALT")
                            const k = keyToken(event.key)
                            if (k) parts.push(k)
                            if (parts.length >= 2) {
                                const order = ["SUPER", "SHIFT", "CTRL", "ALT"]
                                const modParts = parts.filter(p => order.indexOf(p) >= 0).sort((a,b) => order.indexOf(a)-order.indexOf(b))
                                const keyPart = parts.find(p => order.indexOf(p) < 0)
                                reassignComboField.text = modParts.join(" + ") + (keyPart ? " + " + keyPart : "")
                                updateReassignConflict()
                            }
                        }
                    }
                    TextField {
                        id: reassignComboField
                        visible: false
                        Layout.fillWidth: true
                        onTextChanged: updateReassignConflict()
                    }
                    Label {
                        id: reassignConflictLabel
                        visible: false
                        color: "#f7768e"
                        font.pixelSize: 11
                        Layout.fillWidth: true
                    }
                    RowLayout {
                        SecondaryButton {
                            text: qsTr("Cancel")
                            onClicked: {
                                reassignSection.visible = false
                                conflictLabel.visible = false
                                recorder.forceActiveFocus()
                            }
                        }
                        PrimaryButton {
                            text: qsTr("Save and reassign")
                            onClicked: saveReassign()
                        }
                    }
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
                            color: "#24283b"
                            border.color: "#292e42"
                            border.width: 1
                            Label {
                                anchors.centerIn: parent
                                text: selectedAppName
                                elide: Text.ElideRight
                                width: parent.width - 36
                                color: "#c0caf5"
                                font.pixelSize: 14
                            }
                            Label {
                                anchors.right: parent.right
                                anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                text: "✕"
                                color: clearMouse.containsMouse ? "#f7768e" : "#565f89"
                                font.pixelSize: 14
                                MouseArea {
                                    id: clearMouse
                                    anchors.fill: parent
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
                                color: appMouse.containsMouse ? "#24283b" : "#111118"
                                border.color: "#1f2335"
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
                                        color: "#c0caf5"
                                    }
                                    Label {
                                        visible: modelData.boundCombo.length > 0
                                        text: modelData.boundCombo
                                        color: "#565f89"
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
                    visible: !reassignSection.visible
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

    // ---- help overlay ----------------------------------------------------
    Rectangle {
        anchors.fill: parent
        color: "#000000b0"
        visible: helpVisible
        z: 20
        MouseArea { anchors.fill: parent; onClicked: win.helpVisible = false }

        Rectangle {
            width: 420
            anchors.centerIn: parent
            radius: theme.radius
            color: "#1a1b26"
            border.color: "#292e42"
            height: helpColumn.implicitHeight + 40

            ColumnLayout {
                id: helpColumn
                anchors.fill: parent
                anchors.margins: 20
                spacing: 10

                Label { text: qsTr("Shortcuts"); font.pixelSize: 17; font.bold: true }
                GridLayout { columns: 2; columnSpacing: 16; rowSpacing: 6
                    Label { text: "/" ; font.family: "monospace"; color: "#e0af68" }
                    Label { text: qsTr("Focus search") }
                    Label { text: "?" ; font.family: "monospace"; color: "#e0af68" }
                    Label { text: qsTr("Show shortcuts") }
                    Label { text: "Q" ; font.family: "monospace"; color: "#e0af68" }
                    Label { text: qsTr("Quit") }
                    Label { text: "Esc" ; font.family: "monospace"; color: "#e0af68" }
                    Label { text: qsTr("Close dialog") }
                }

                SecondaryButton {
                    text: qsTr("Close")
                    Layout.alignment: Qt.AlignRight
                    onClicked: win.helpVisible = false
                }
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
                    text: qsTr("Save current")
                    onClicked: { backend.saveProfile(profileNameField.text.trim()); profileNameField.text = "" }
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
                    color: modelData.active ? "#30354f" : "#111118"
                    border.color: "#1f2335"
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
                            color: "#c0caf5"
                        }
                        Label {
                            text: qsTr("%n bindings", "", modelData.count)
                            color: "#565f89"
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
                                text: "▲"; color: "#7a7f95"; font.pixelSize: 12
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
                                text: "▼"; color: "#7a7f95"; font.pixelSize: 12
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

            SecondaryButton {
                text: qsTr("Close")
                Layout.alignment: Qt.AlignRight
                onClicked: profilesPopup.close()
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
    }
}
