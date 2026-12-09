**English** · [Русский](README.ru.md)

# omakey

Rebind Omarchy and Hyprland keybindings without conflicts.

omakey lists every active Hyprland/Omarchy keybinding, lets you rebind an
action to a new combination, add new bindings, or unbind — with live conflict
checking so a new combination can never silently shadow an existing one. It is
a native Qt Quick app that follows the Omarchy theme, accent, window rounding
and language in real time, the same way Hype, Monologue and Omacut do.

## Why this exists

Changing a keybinding by hand is error-prone: pick a combination that is
already taken and Hyprland shadows or drops one of the two actions, and a
typo in `bindings.lua` can leave Hyprland without a working config. omakey:

- **Shows the truth.** It reads the same records `omarchy menu keybindings`
  uses, so keys are resolved to their symbols and descriptions are in the
  desktop's language.
- **Warns before a conflict.** Every new combination is normalized and checked
  against all active bindings and your own pending changes.
- **Never breaks the system.** Changes are written atomically into a marked
  `-- omakey:begin … -- omakey:end` block inside
  `~/.config/hypr/bindings.lua`, then validated with `hyprctl reload` and
  `hyprctl configerrors`. Any error rolls the previous file straight back.

## Install

```sh
bin/install
```

This builds the binary and installs it with `makepkg -fsi`; omakey then shows
up in the Omarchy app launcher as **omakey**.

Requirements are part of Omarchy already: `qmake6`, `make`, a C++ compiler,
and Qt's base/declarative/wayland modules. The package lists them as
dependencies.

## Usage

### Rebind

Press the pencil icon (tooltip *Rebind*) on a row, then either click the
recorder and press the new combination, or type it (`SUPER + SHIFT + K`). A red label appears the moment
the combination is already taken. If you take a combination that belongs to
another function, that function is unbound and appears under *My changes* so
you can give it a new free combination.

### New binding

*New binding* assigns a combination to a new action. There are three kinds:

- **Launch app** — pick any installed application. If an app already has a
  keybinding in Omarchy (for example a stock app like Obsidian), its current
  combination is shown in gray next to the name, so you can see at a glance
  which apps are already taken.
- **Run command** — run any shell command, for example `systemctl suspend`, a
  custom script, or an `omarchy-…` utility.
- **Switch profile** — create a hotkey that cycles through your profiles in a
  loop (see *Profiles* below).

### Unbind

Press the broken-chain icon (tooltip *Unbind*) on a binding to free its combination. The unbound function then
appears under *My changes* so you can give it a new combination (or delete the
entry to restore the original).

### My changes

Lists what omakey added. The pencil icon edits an entry and the trash icon
deletes it; both show a tooltip on hover. Editing an unbound key assigns it a
new combination, deleting the entry restores the original binding. *Reset all*
restores the defaults.

### Profiles

Profiles keep separate sets of changes and let you switch between them:

- **New profile** creates an empty profile, so it starts from Omarchy defaults instead of copying the profile in use; the previous profile keeps its changes.
- **Activate** switches to a saved profile.
- The arrow buttons reorder profiles.
- The *Default* profile is always present and cannot be deleted.
- A *Switch profile* binding cycles through every profile in a loop, so one
  hotkey can rotate between your setups.
- *Export* and *Import* move every profile as one JSON file, for a backup or
  another machine. Import asks for confirmation before replacing the current
  profiles and keeps a backup of `profiles.json`. Leave the *Allow Lua actions*
  checkbox off for files you did not create: Lua actions run with your
  permissions.

### History

Every save, profile switch and restore keeps the state it replaced. *History*
lists the last 20 states, newest first. *Restore* applies one as a normal
change, so it can be undone the same way.

### Themed icon

Omakey ships an Omarchy 4.6 icon template. On startup it adds a user overlay
`~/.config/omarchy/icons/<set>/omakey.svg.tpl` for every non-*Original* icon
set and asks Omarchy to redraw the icons, so the launcher and window icon
follow the current theme. Switching to *Original* keeps the packaged icon, and
the template is never written into `/usr/share/omarchy`.

System keys (media keys, mouse and lid-switch binds) are shown read-only.

## Uninstalling

Close Omakey first, then run the uninstall helper before removing the package:

```bash
omakey --uninstall
sudo pacman -R omakey
```

`omakey --uninstall` removes the managed block from `bindings.lua` (restoring
Omarchy's defaults), all omakey state (profiles, changes, history, snapshots),
the timestamped backups, and the themed icon overlay. Profile files you
exported elsewhere are left untouched. Package removal then deletes the binary,
the desktop entry and the packaged icon.

Removing the package from Omarchy's package menu runs the same cleanup
automatically: a pre-remove script invokes `omakey --uninstall` for the user who
started the removal before pacman deletes the binary. The manual command above
is still the safe path when removing with pacman directly or from a root shell.

## How it writes

omakey appends its bindings as a single managed block:

```lua
-- omakey:begin (managed by omakey — do not edit)
hl.unbind("SUPER + F")
o.rebind("SUPER + SHIFT + F", "Full screen", hl.dsp.window.fullscreen({ mode = "fullscreen" }))
-- omakey:end
```

It never touches the rest of the file, keeps a timestamped backup before each
write, and rolls back on any validation error.

## Development

```sh
bin/build   # build into build/omakey
bin/test    # run the offscreen Qt tests
bin/smoke   # load the QML offscreen and fail on any warning
```

The backend's normalization, record parsing and Lua generation are pure and
unit-tested; the write/rollback path is exercised against a fake `hyprctl`.
`bin/smoke` catches QML syntax and binding errors, which a C++ build cannot: a
broken `.qml` compiles fine and only fails when the window opens.
