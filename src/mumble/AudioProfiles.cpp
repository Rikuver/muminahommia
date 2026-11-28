// Personal customisation (muminahommia): see AudioProfiles.h

#include "AudioProfiles.h"

#include "Global.h"
#include "JSONSerialization.h"
#include "Settings.h"
#include "SettingsMacros.h"

#include <nlohmann/json.hpp>

#include <QtCore/QHash>
#include <QtCore/QObject>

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

QString describe(int slot) {
	const json e          = entry(slot);
	const json data       = e.is_null() ? json::object() : e["data"];
	const bool hasProfile = !e.is_null();
	QString text;
	// Names as shown in the Audio Input / Output / Positional Audio settings pages; unlisted keys show the file key
	static const QHash< QString, QString > labels = {
		{ "atTransmit", QObject::tr("Transmission mode") },
		{ "uiDoublePush", QObject::tr("Double push delay") },
		{ "pttHold", QObject::tr("Push-to-talk hold") },
		{ "audioCueEnabledPTT", QObject::tr("Transmission cue (push-to-talk)") },
		{ "audioCueEnabledVAD", QObject::tr("Transmission cue (voice activity)") },
		{ "qsTxAudioCueOn", QObject::tr("Cue sound: start talking") },
		{ "qsTxAudioCueOff", QObject::tr("Cue sound: stop talking") },
		{ "bTxMuteCue", QObject::tr("Play cue when muted and talking") },
		{ "qsTxMuteCue", QObject::tr("Muted-talking cue sound") },
		{ "iQuality", QObject::tr("Audio quality (bitrate)") },
		{ "iMinLoudness", QObject::tr("Max. amplification") },
		{ "iAutoGainTargetDb", QObject::tr("Auto-gain: target level") },
		{ "iAutoGainMaxBoostDb", QObject::tr("Auto-gain: max. boost") },
		{ "iAutoGainMaxCutDb", QObject::tr("Auto-gain: max. cut") },
		{ "iAutoGainAttackMs", QObject::tr("Auto-gain: attack") },
		{ "iAutoGainReleaseMs", QObject::tr("Auto-gain: release") },
		{ "iAutoGainGateDb", QObject::tr("Auto-gain: silence threshold") },
		{ "iAutoGainCeilingDb", QObject::tr("Auto-gain: peak limit") },
		{ "fVolume", QObject::tr("Input volume") },
		{ "fOtherVolume", QObject::tr("Volume of other applications while talking") },
		{ "bAttenuateOthers", QObject::tr("Attenuate applications by speaker") },
		{ "bAttenuateOthersOnTalk", QObject::tr("Attenuate applications while talking") },
		{ "bAttenuateUsersOnPrioritySpeak", QObject::tr("Attenuate users on priority speaker") },
		{ "bOnlyAttenuateSameOutput", QObject::tr("Only attenuate applications on the same output") },
		{ "bAttenuateLoopbacks", QObject::tr("Attenuate during loopback") },
		{ "vsVAD", QObject::tr("Voice activity detection type") },
		{ "fVADmin", QObject::tr("Voice activity: silence below") },
		{ "fVADmax", QObject::tr("Voice activity: speech above") },
		{ "noiseCancelMode", QObject::tr("Noise suppression") },
		{ "iSpeexNoiseCancelStrength", QObject::tr("Speex noise suppression strength") },
		{ "uiAudioInputChannelMask", QObject::tr("Input channels") },
		{ "bAllowLowDelay", QObject::tr("Allow low delay mode") },
		{ "iVoiceHold", QObject::tr("Voice hold") },
		{ "iOutputDelay", QObject::tr("Output delay") },
		{ "echoOption", QObject::tr("Echo cancellation") },
		{ "bExclusiveInput", QObject::tr("Exclusive input mode") },
		{ "bExclusiveOutput", QObject::tr("Exclusive output mode") },
		{ "qsAudioInput", QObject::tr("Input system") },
		{ "qsAudioOutput", QObject::tr("Output system") },
		{ "notificationVolume", QObject::tr("Notification volume") },
		{ "cueVolume", QObject::tr("Cue volume") },
		{ "bPositionalAudio", QObject::tr("Positional audio") },
		{ "fAudioMinDistance", QObject::tr("Minimum distance") },
		{ "fAudioMaxDistance", QObject::tr("Maximum distance") },
		{ "fAudioMaxDistVolume", QObject::tr("Minimum volume") },
		{ "fAudioBloom", QObject::tr("Bloom") },
		{ "bPositionalHeadphone", QObject::tr("Headphone mode") },
		{ "bTransmitPosition", QObject::tr("Transmit position") },
		{ "iJitterBufferSize", QObject::tr("Jitter buffer") },
		{ "iFramesPerPacket", QObject::tr("Audio per packet") },
		{ "bASIOEnable", QObject::tr("ASIO enabled") },
		{ "qsWASAPIInput", QObject::tr("WASAPI input device") },
		{ "qsWASAPIOutput", QObject::tr("WASAPI output device") },
		{ "qsWASAPIRole", QObject::tr("WASAPI role") },
	};
	const auto add = [&](const char *category, const char *key, const char *variable, bool excluded) {
		if (excluded) {
			return;
		}
		const QString label = labels.value(QString::fromLatin1(variable), QString::fromLatin1(key));
		QString value = QObject::tr("(not saved)");
		if (hasProfile) {
			value = QObject::tr("default");
			if (data.contains(category) && data[category].contains(key)) {
				const json &v = data[category][key];
				value         = QString::fromStdString(v.is_string() ? v.get< std::string >() : v.dump());
			}
		}
		text += QString::fromLatin1("%1: %2\n").arg(label, value);
	};
#define PROCESS(category, key, variable)                                                                       \
	add(#category, static_cast< const char * >(SettingsKeys::key), #variable,                                  \
		std::strcmp(#variable, "bMute") == 0 || std::strcmp(#variable, "bDeaf") == 0                           \
			|| std::strcmp(#variable, "muteCueShown") == 0 || std::strcmp(#variable, "bWhisperFriends") == 0   \
			|| std::strcmp(#variable, "iMessageLimitUserThreshold") == 0                                       \
			|| std::strcmp(#variable, "unmuteOnUndeaf") == 0);
	AUDIO_SETTINGS
	POSITIONAL_AUDIO_SETTINGS
	AUDIO_BACKEND_SETTINGS
#undef PROCESS
	add("network", SettingsKeys::JITTER_BUFFER_SIZE_KEY, "iJitterBufferSize", false);
	add("network", SettingsKeys::FRAMES_PER_PACKET_KEY, "iFramesPerPacket", false);
	return text;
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
