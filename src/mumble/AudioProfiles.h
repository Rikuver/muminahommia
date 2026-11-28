// Personal customisation (muminahommia): 5 audio settings profiles, switched from the top bar.
// A profile holds every audio setting (see AudioProfiles.cpp) and lives in Settings::qslAudioProfiles.
// Design notes: docs/muminahommia_audio_settings_profiles_investigation.md

#ifndef MUMBLE_MUMBLE_AUDIOPROFILES_H_
#define MUMBLE_MUMBLE_AUDIOPROFILES_H_

#include <QtCore/QString>

namespace AudioProfiles {

constexpr int Count = 5;

bool isEmpty(int slot);
/// Saved name, empty string for an unused slot
QString name(int slot);
/// Stores the current audio settings in the slot (keeps the name when renaming is not asked for)
void saveCurrent(int slot, const QString &newName);
void rename(int slot, const QString &newName);
void clear(int slot);
/// The first slot whose saved audio settings equal the current ones, -1 when none does
int activeSlot();
/// Plain text list of every setting a profile covers with the slot's saved value ("default" when not stored)
QString describe(int slot);
/// Copies the slot's audio settings into the live settings. The caller restarts audio and saves settings.
void apply(int slot);

} // namespace AudioProfiles

#endif
