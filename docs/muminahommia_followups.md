# muminahommia follow-ups

- Audio profile highlight goes stale when audio settings change outside the slider, transmit combo or settings dialog (Audio Wizard, transmit-mode shortcut), so the wrong top bar button can look active until the next refresh.
- Dragging the output volume slider re-checks every audio profile on each tick (builds two Settings objects and re-parses 5 JSON profiles); harmless now, but worth updating only on slider release if the slider ever feels sluggish.
- Talking UI window and search dialog still show the stock talk orbs; the user list colours from the Customisation page only reach the main user list and tray icon (src/mumble/TalkingUIEntry.cpp:153, src/mumble/SearchDialog.cpp:66).
