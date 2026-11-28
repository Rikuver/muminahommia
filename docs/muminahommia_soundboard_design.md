# Soundboard (trigger-only): design and plan

Status: PLAN, reviewed by an Opus (medium) subagent twice, NOT yet approved by the user for implementation. Nothing is implemented.

## Current state / Next step

- Current state: design done and reviewed against the code. No code written.
- Next step: user says "approve" (and answers the open question at the bottom). Then implement the safe first slice below, run `build_windows_compile_only_no_link.bat`, run `change-reviewer` with the "Audio the user hears" focus, commit.

## Principle

No one hears a sound they did not opt into. The sender never mixes anything into their mic. The sender only sends a tiny "play sound X" message; each listener's own client decides whether to play its OWN local copy of a file.

Dropped design: mixing the clip into the mic stream. Listeners could not skip it or set its level, so it was rejected.

## How it works

Sender
- New shortcut type `SoundboardPlay` (append to `src/mumble/GlobalShortcutTypes.h` after `AudioProfile5`; default `QVariant(QString())` like `SendTextMessage`, `MainWindow.cpp:315`). One shortcut row per sound, the file name is the shortcut data. Plus `SoundboardStop`.
- On press: send a `PluginDataTransmission` (dataID `muminahommia.soundboard`) to the other users in the sender's own channel (`ClientUser::get(uiSession)->cChannel->qlUsers`, excluding self). Copy the send code from `API_v_1_x_x.cpp:1553-1580` (needs server >= 1.4.0). No linked channels, whisper targets or listeners in v1.
- Payload: version byte + UTF-8 file name, max ~128 bytes. No volume hint, no hash (reserve a version for it later).
- Server relays it (`murmur/Messages.cpp:2410`): data <= 1000 bytes, default 4 msg/s, burst 15. Stock clients ignore it.

Receiver (hook in `MainWindow::msgPluginDataTransmission`, `src/mumble/Messages.cpp:1297`, before the plugin manager, our dataID only)
Play only if ALL hold, otherwise silently ignore:
1. Soundboard master switch ON (default OFF).
2. Sender is a real `ClientUser`, is not me, and is in my current channel (the server does not check channels).
3. Sender is not locally muted or ignored (reuse `bLocalMute` / `bLocalIgnore`).
4. I am not self-deafened (pattern: `Log.cpp:1014`). Self-mute does not block.
5. Payload parses: known version, valid UTF-8, size limit.
6. The name exists in my sound folder index (see "File safety").
7. The sound is not on my blocked-sounds list.
8. Per-sender and global cooldowns are not active; fewer than 2 clips playing.

## File safety (trust boundary)

- Never build a path from the received name. Scan the sound folder (`QDir::Files | QDir::NoSymLinks | QDir::NoDotAndDotDot`, only `.wav .ogg .oga .flac`), require each `canonicalFilePath()` to start with the canonical folder path, and look the received name up in a `QHash`. Traversal, absolute, UNC, `:` streams, `CON`, symlinks cannot happen.
- No hash check in v1: a sender can only trigger files the listener placed in their own folder.
- No auto-download. A file the listener does not have is ignored.

## Volume and harm limits (rule: "Audio the user hears")

- Samples get only their own volume in the mixer (`AudioOutput.cpp:607`); per-user volume and AutoGainLimiter do not apply. After ours: `fVolume * fSpeakerVolume[i]` (`AudioOutput.cpp:499`); `fVolume` can reach 2.0 and is not clamped on load. The only final stage is a hard clip at +-1 (`:780`), which is not a loudness limiter.
- Gain: `clamp(master,0,1) * clamp(perSender,0,1) * min(1, 0.25/peak) / max(1, fVolume)`. If NaN or infinite: do not play. Peak is measured when the folder is scanned; 0.25 is about -12 dBFS.
- Decode each file off the UI thread when the folder is scanned, with a hard frame cap (also stops decompression bombs); store peak, length, OK flag. Header length can lie, so also start a `QTimer` that calls `AudioOutput::removeToken` at the max-seconds cap.
- Max clip seconds clamped to 1-30. At most 2 concurrent clips (count via `playbackFinished`, delivered queued). Clamp every setting where it is used; nothing is clamped on load.
- Clear stored tokens on disconnect (`ServerHandler.cpp:719` calls `ao->wipe()`; tokens are raw pointers).
- `playSample` can spin the UI thread up to 1 s when the mixer is not ready (`AudioOutput.cpp:271`); check this when implementing.

## Listener controls (Customisation page, keys in `UI_SETTINGS`, NOT `AUDIO_SETTINGS`)

`AUDIO_SETTINGS` keys are copied into audio profiles automatically (`AudioProfiles.cpp:23-31`).

- Soundboard on/off (default off)
- Master volume (clamped 0-1)
- Sound folder
- Max clip length (1-30 s)
- Cooldown
- Blocked sounds list (`QStringList`, per-sound block)
- Per-sender block and volume: reuse the existing local mute/ignore and local volume, volume clamped to <= 1. If a sender needs a soundboard-only block, persist by cert hash `qsHash` like the `auto_gain` table (`Database.cpp:207,346-362`).
- "Stop all sounds now" shortcut (`SoundboardStop`)
- Per-sound volume: DEFERRED (reviewer: redundant because of peak normalisation and master volume). See open question.

Registration: `CustomisationConfig.cpp:46`; sections are `setupX()` plus `.ui` group boxes; `load()` `:456`, `save()` `:488`. Settings keys: `Settings.h` member, `SettingsKeys.h` constant, `PROCESS(ui, KEY, member)` in `UI_SETTINGS` (`SettingsMacros.h:148-194`).

## Implementation order

1. New `src/mumble/Soundboard.h/.cpp` (add to `src/mumble/CMakeLists.txt`): pure functions: parse payload, folder lookup, gain, cooldown.
2. Receiver hook in `Messages.cpp:1297` with all the checks above.
3. Background folder scan and cache (peak, length, OK flag) and `frames()` getter on the sound file class.
4. `SoundboardPlay` / `SoundboardStop` shortcuts and send code in `MainWindow`.
5. Settings and Customisation page widgets.
6. Tests: `src/tests/TestSoundboard` (model on `TestXMLTools`): payload parse/reject, hostile names, gain with NaN/inf/huge inputs, cooldown.

Safe first slice: steps 1-3 plus stop-all, with fixed caps and the master switch.

## Open question for the user

Per-sound volume: the reviewer says cut it (the folder is already the allow list, blocked-sounds list covers "which sounds", peak normalisation plus master volume covers levels). You asked for maximum control, so I did NOT silently drop your request: the plan has per-sound BLOCK now and per-sound VOLUME deferred. Say "add per-sound volume" to put it in v1.

## Not checked yet

- libsndfile MP3/Opus header cost; whether `TestXMLTools` can link client sources; translation (`.ts`) updates; non-default server `pluginmessagelimit`.
- Separate issue found by the reviewer: the existing auto-gain keys sit in `AUDIO_SETTINGS` (`SettingsMacros.h:53-59`), so they get copied into audio profiles. Not part of this feature.
