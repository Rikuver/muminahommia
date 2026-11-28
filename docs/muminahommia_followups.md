# muminahommia follow-ups

- Audio profile highlight goes stale when audio settings change outside the slider, transmit combo or settings dialog (Audio Wizard, transmit-mode shortcut), so the wrong top bar button can look active until the next refresh.
- Talking UI window and search dialog still show the stock talk orbs; the user list colours from the Customisation page only reach the main user list and tray icon (src/mumble/TalkingUIEntry.cpp:153, src/mumble/SearchDialog.cpp:66).
- Suppressed keyboard shortcut (e.g. Scroll Lock PTT) can stay stuck "held" in other apps: the keyboard hook blocks a release whenever handleButton() says suppressed, even if the press got through (press in an admin/elevated window, hook timed out, or suppression turned on mid-press). Fix like the mouse in 077613bf3: remember which presses the hook blocked and only block their releases (src/mumble/GlobalShortcut_win.cpp keyboardHookProc).
