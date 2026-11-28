# Audio settings profiles (5 presets, top bar buttons): investigation

Status: investigation only, nothing implemented. Written 2026-11-28 against `main` at e6c61b557 (plus someone's uncommitted top bar layout work, see "Dependency").

## Verdict

Feasible, medium size (about 250-350 lines, one new file pair plus small edits). No hard blockers. The settings code already lists every audio setting in one place, and applying a profile uses the same path as the settings dialog's OK button.

## What "all audio related settings" is

`src/mumble/SettingsMacros.h` groups settings by category. Those lists are the definition of "audio":

| Group (macro) | Examples | In a profile? |
|---|---|---|
| `AUDIO_SETTINGS` | input/output device, transmit mode, PTT hold, VAD, noise cancel, echo cancel, quality, volume, attenuation, cues, jitter | Yes, except `bMute`, `bDeaf` (live state, not a preference) and `muteCueShown` (a "popup shown" flag) |
| `POSITIONAL_AUDIO_SETTINGS` | enable, distances, bloom, headphone mode | Yes |
| `AUDIO_BACKEND_SETTINGS` | WASAPI/ASIO/ALSA/... device ids, role | Yes (this is what makes "headset vs speakers" work) |
| `NETWORK_SETTINGS` | only `iJitterBufferSize`, `iFramesPerPacket` | Yes, these two keys only |
| `TTS_SETTINGS` | text-to-speech volume etc. | No (not part of the audio pages) |

Same lists are used by `Settings::verifySettingsKeys`, so a profile built from them cannot silently miss a newly added audio setting.

## How to store a profile

- Snapshot the fields above into JSON (nlohmann, already used for the whole settings file: `Settings::save` does `nlohmann::json j = *this`, and `OverlaySettings::savePresets` already does "serialize, erase some keys, write" as precedent).
- Store 5 slots in `Settings` as one `QStringList` (name + JSON per slot, empty = unused slot). A `QStringList` is already supported (`qslToolbarLayout` is one). New key in `SettingsKeys.h`, entry in `SettingsMacros.h` (UI group), member in `Settings.h`. No migration needed.
- Plan: a small `AudioProfiles.h/.cpp` with `capture()` and `apply(index)` that expand `AUDIO_SETTINGS POSITIONAL_AUDIO_SETTINGS AUDIO_BACKEND_SETTINGS` with a local `PROCESS` macro, skipping the excluded keys.

## How to apply a profile

Copy what `ConfigDialog::apply()` does (`ConfigDialog.cpp:385`):

1. Write the stored values into `Global::get().s`.
2. `Audio::stop(); Audio::start();` (same as `MainWindow::onResetAudio`, `MainWindow.cpp:3702`). Needed because device, echo cancel and noise cancel are only read when the audio objects are created. Cost: a short audio gap (hundreds of ms), so do not switch mid-sentence.
3. Refresh UI that mirrors settings: `updateTransmitModeComboBox` (`MainWindow.cpp:1076`), `updateOutputVolumeSlider` (`MainWindow.cpp:719`), reset `Global::get().iPushToTalk = 0`, and `bAttenuateOthers = false` when attenuate-on-talk is off (as `apply()` does).
4. `Global::get().s.save()` so it survives a restart.

Pitfall: the settings dialog works on its own copy `s` and overwrites `Global::get().s` on OK, so a profile switch while the dialog is open would be lost. Check whether the dialog is modal (`MainWindow.cpp` near 4560); if not, disable the profile buttons while it is open.

Pitfall: a saved device that is not plugged in. The audio backends already fall back to the default device, so it should not crash, but this needs one manual test with the headset unplugged.

## Top bar buttons and the indicator

- 5 checkable `QAction`s in an exclusive `QActionGroup`, shown as toolbar buttons labelled with the profile name (or "1".."5" when unnamed). The checked (highlighted) button is the indicator.
- Left click: apply the profile. If the slot is empty: save the current audio settings into it (after a confirm).
- Right click menu: "Save current audio settings here", "Rename", "Clear".
- "Modified" state: after settings are changed by hand, the current settings no longer equal the active profile. Recompute on `settingsAccepted` and on volume slider change; when different, uncheck the button (or add `*`). Comparing is cheap: capture() and compare JSON.
- The buttons belong to the new top bar layout system (below), as 5 new ids `profile1`..`profile5` in `ToolbarLayout.h`, so they can be moved or hidden on the Customisation page like the others. The `qcbTransmitMode` combo and the output volume slider already show the pattern for non-action items.

## Dependency: top bar layout work is uncommitted

`git status` shows `ToolbarLayout.h`, `MainWindow.cpp/.h`, `CustomisationConfig.*`, `Settings*.h` modified and uncommitted (a top bar layout feature, likely another session). Profile buttons should be built on top of it (they need its `updateToolbarLayout` and id table). Wait for it to be committed, or the two changes will collide in `MainWindow.cpp`, `MainWindow.h`, `Settings.h`, `SettingsKeys.h`, `SettingsMacros.h`.

## Choosing which settings a profile changes (second step, "if easy")

Easy, because the settings are already grouped. Suggested checkboxes on the Customisation page (a bitmask setting, default all on): Devices, Input processing (VAD, noise/echo cancel, quality), Volumes and attenuation, Cues, Positional audio, Network packet settings. Store everything in the profile, filter at apply time: changing the choice then needs no re-saving. Extra cost: about 60 lines (UI plus a key-to-group table; the macro group gives devices+rest only, so the finer split needs a hand-written table of about 40 keys).

## Later, not needed now

- Global shortcut to cycle profiles (new `GlobalShortcutType`).
- Per-profile override of the hotkeys (not audio, so out of scope).

## Not verified yet

- That the existing nlohmann adapters for every audio field type (enums, `EchoCancelOptionID`, `QList<QVariant>`) can be called one field at a time. They exist for whole-struct serialization; the file holding them was not read. Fallback: store a `QVariantMap` via `QSettings`-style per-field copy instead.
- Whether the settings dialog is modal.
- Behaviour with unplugged devices, and the audio gap length when switching.

## Suggested build order

1. Wait for top bar layout commit.
2. `AudioProfiles` capture/apply plus the `QStringList` setting, with one small test (capture, change, apply, compare).
3. 5 buttons, group, indicator, right-click menu; add ids to `ToolbarLayout.h`.
4. Customisation page: show the profile names (rename/clear there too).
5. Optional: category checkboxes.
