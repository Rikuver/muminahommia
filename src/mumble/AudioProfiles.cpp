// Personal customisation (muminahommia): see AudioProfiles.h

#include "AudioProfiles.h"

#include "Global.h"
#include "JSONSerialization.h"
#include "Settings.h"
#include "SettingsMacros.h"

#include <nlohmann/json.hpp>

#include <cstring>

namespace AudioProfiles {

using nlohmann::json;

// Copies every audio setting except the live mute/deafen state, the "popup shown" flag and the
// non-sound behaviour settings that happen to live in the audio group (whisper, notification limit, unmute on undeaf)
static void copyFields(Settings &dst, const Settings &src) {
#define PROCESS(category, key, variable)                                                                       \
	if (std::strcmp(#variable, "bMute") != 0 && std::strcmp(#variable, "bDeaf") != 0                           \
		&& std::strcmp(#variable, "muteCueShown") != 0 && std::strcmp(#variable, "bWhisperFriends") != 0       \
		&& std::strcmp(#variable, "iMessageLimitUserThreshold") != 0                                           \
		&& std::strcmp(#variable, "unmuteOnUndeaf") != 0) {                                                    \
		dst.variable = src.variable;                                                                           \
	}
	AUDIO_SETTINGS
	POSITIONAL_AUDIO_SETTINGS
	AUDIO_BACKEND_SETTINGS
#undef PROCESS
	// the only two audio related keys in the network group
	dst.iJitterBufferSize = src.iJitterBufferSize;
	dst.iFramesPerPacket  = src.iFramesPerPacket;
}

/// The audio part of the current settings as JSON. Only non-default values are present (same as the settings file).
static json captureCurrent() {
	Settings tmp;
	copyFields(tmp, Global::get().s);
	const json full = tmp;

	json data = json::object();
	for (const char *category : { "audio", "positional_audio", "audio_backend", "network" }) {
		if (full.contains(category)) {
			data[category] = full[category];
		}
	}
	return data;
}

static const json &entry(int slot) {
	static const json none;
	const QStringList &list = Global::get().s.qslAudioProfiles;
	if (slot < 0 || slot >= Count || slot >= list.size() || list.at(slot).isEmpty()) {
		return none;
	}
	// Re-parsed only when the stored string changes: the top bar asks on every volume or transmit change
	static QString cachedRaw[Count];
	static json cachedParsed[Count];
	if (cachedRaw[slot] != list.at(slot)) {
		json parsed = json::parse(list.at(slot).toStdString(), nullptr, false);
		// A hand-edited or corrupt entry counts as empty instead of throwing later
		const bool valid = parsed.is_object() && parsed.contains("name") && parsed["name"].is_string()
						   && parsed.contains("data") && parsed["data"].is_object();
		cachedParsed[slot] = valid ? std::move(parsed) : json();
		cachedRaw[slot]    = list.at(slot);
	}
	return cachedParsed[slot];
}

static void store(int slot, const json &value) {
	QStringList &list = Global::get().s.qslAudioProfiles;
	while (list.size() < Count) {
		list << QString();
	}
	list[slot] = value.is_null() ? QString() : QString::fromStdString(value.dump());
}

bool isEmpty(int slot) {
	return entry(slot).is_null();
}

QString name(int slot) {
	const json &e = entry(slot);
	return e.is_null() ? QString() : QString::fromStdString(e.value("name", std::string()));
}

void saveCurrent(int slot, const QString &newName) {
	json e;
	e["name"] = newName.toStdString();
	e["data"] = captureCurrent();
	store(slot, e);
}

void rename(int slot, const QString &newName) {
	json e = entry(slot);
	if (!e.is_null()) {
		e["name"] = newName.toStdString();
		store(slot, e);
	}
}

void clear(int slot) {
	store(slot, json());
}

int activeSlot() {
	const json current = captureCurrent();
	for (int slot = 0; slot < Count; ++slot) {
		const json &e = entry(slot);
		if (!e.is_null() && e.contains("data") && e["data"] == current) {
			return slot;
		}
	}
	return -1;
}

void apply(int slot) {
	const json e = entry(slot);
	if (e.is_null() || !e.contains("data")) {
		return;
	}

	// Missing keys mean "default value", so load into a default Settings and copy the audio part over
	json doc = e["data"];
	doc[SettingsKeys::SETTINGS_VERSION_KEY] = 1;
	Settings tmp;
	try {
		doc.get_to(tmp);
	} catch (const json::exception &) {
		return;
	}
	copyFields(Global::get().s, tmp);
}

} // namespace AudioProfiles
