# muminahommia follow-ups

- Audio profile highlight goes stale when audio settings change outside the slider, transmit combo or settings dialog (Audio Wizard, transmit-mode shortcut), so the wrong top bar button can look active until the next refresh.
- Dragging the output volume slider re-checks every audio profile on each tick (builds two Settings objects and re-parses 5 JSON profiles); harmless now, but worth updating only on slider release if the slider ever feels sluggish.
