# Per-user auto-gain + look-ahead limiter (receiver side) - proposal

Status: PROPOSAL, awaiting review. No code written yet.

## Goal
Enable per user (right-click menu). For an enabled user: shouting is turned down, whispering is turned up, and a sudden shout after a whisper never gets through loud. Everything tunable on the Customisation settings page, with preview sounds.

## Hook
`src/mumble/AudioOutput.cpp` ~line 569: loop `for (AudioOutputBuffer *buffer : qlMix)`. Per speaking user it builds a scalar `volumeAdjustment` (local volume, suggested adjustment, priority speaker). `pfBuffer` holds `frameCount` decoded samples (mono, or interleaved stereo if `speech->bStereo`). Plan: process `pfBuffer` in place BEFORE the `audioSourceFetched` emit/recording copy (decide: recordings leveled or raw), using a per-`AudioOutputSpeech` state object. Only for `speech` buffers whose user has the feature on.

## DSP (per user state, one small class `AutoGainLimiter`, new files)
1. Level detector: RMS per frame, smoothed. Ignore frames below a gate threshold (silence/noise) so gain is frozen, not pumped.
2. Gain computer: desired gain = target RMS / measured RMS, clamped to [maxCut, maxBoost]. Smoothed with attack (gain falling) and release (gain rising) time constants.
3. Look-ahead limiter: delay line of N ms (default 10 ms); peak detector looks at the undelayed signal so gain reduction is already in place when the delayed loud sample plays. Hard ceiling in dBFS. Gain reduction released smoothly.
4. Stereo: link channels (one gain for both).
5. Reset state on stream start/restart of the user's speech buffer.

## Settings (Customisation page, new group "Auto-gain per user")
- Target level (dBFS RMS), default -20
- Max boost (dB), default +12
- Max cut (dB), default -12
- Attack (ms), default 50
- Release (ms), default 1000
- Noise gate threshold (dBFS), default -50
- Limiter ceiling (dBFS), default -6
- Look-ahead (ms), default 10
- Limiter on/off
Per-user on/off: context-menu checkbox in user menu next to local volume slider (MainWindow.cpp ~2107), persisted by user hash in the DB like `Database::setUserLocalVolume` (Database.cpp ~349). Also reflect state in audio profiles list (AudioProfiles.cpp) only if cheap.

## Preview sounds
Button(s) in the settings group: "Preview". Synthesises/plays a built-in test clip: whisper (-40 dBFS) -> normal -> sudden shout (-6 dBFS), played twice: "Without" then "With" auto-gain using current slider values, through the normal output device. Test clip generated in code (shaped noise/tone bursts or short speech-like synthetic) so no asset file needed. Preview feeds the same `AutoGainLimiter` class, producing a float buffer, played via an existing sample path (`AudioOutput::playSample` takes a file path, so either write a temp WAV or add a small buffer-based sample; to be decided in review). Optionally a live level readout bar.

## Risks / open questions for review
- Does `pfBuffer` get reused/reset such that in-place edit is safe? Is it also used for positional/priority/recording paths?
- Frame size vs look-ahead; delay-line state across frames; latency impact on lip-sync and the "speaking" indicator.
- Whispering/shout from `Whispering` talk state vs. normal: same treatment?
- Thread safety: settings read in audio thread vs. UI thread (copy settings into the limiter at frame start, use atomics or Global::get().s read pattern already used there).
- Preview via temp WAV vs. new in-memory sample class.
- Per-user state keyed by session or by hash; persistence across reconnect.
- Qt5-only build; `.ui` edits plus translations; profile (AudioProfiles) integration; uncommitted edits already present in `CustomisationConfig.*`, `MainWindow.*`, `Settings*`, `UserModel.*`.
- A simpler alternative: skip the delay-line limiter, use instant-attack gain + soft clip.

## Test plan
Unit-style test of `AutoGainLimiter` with synthetic whisper->shout: assert output peak <= ceiling from first sample, steady-state RMS ~ target, gain frozen in silence. Compile check with `build_windows_compile_only_no_link.bat`; manual listen via preview.

## Review outcome (Opus, medium): APPROVE WITH CHANGES - revised design (this supersedes the above)
- Hook in `AudioOutputSpeech::prepareSampleBuffer` right after `iBufferFilled += outlen * channels` (~line 448): process only the newly decoded samples (`pfBuffer + oldFilled`). Each sample touched once, tail/positional safe, plugins and recordings get leveled audio.
- Gain state lives on `ClientUser` (survives talk spurts; speech objects are recreated per spurt). Limiter state reset per spurt.
- No delay line / no look-ahead setting. Block limiter per decoded chunk: take chunk peak, drop gain instantly to min(gain, ceiling/peak), release smoothly. Limiter on/off folded into ceiling = 0 dBFS.
- ms values converted with `iMixerFreq`, not 48000.
- Freeze gate on silence-padded / concealed frames. Guard NaN/denormals, floor RMS.
- Off for LoopUser/RecordUser (or enable on LoopUser as a live test).
- Per-user flag persisted by hash in a new DB table modelled on `ignored_tts`; menu action modelled on `qaUserLocalIgnoreTTS`.
- Settings keys go in `AUDIO_SETTINGS` so audio profiles pick them up; UI on Customisation page.
- Preview: temp WAV from `:/wb_male.oga` scaled to -40/-20/-6 dBFS segments, "without" and "with" files in a QTemporaryDir, played with `playSample`.
- Ceiling is measured before local volume (documented); final hard clip still protects output.
- Skip live level bar.
