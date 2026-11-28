// Personal customisation (muminahommia): which top bar buttons exist, in what order, and which are hidden.
// Stored in Settings::qslToolbarLayout as a list of tokens: "id" (shown), "!id" (hidden), "|" (separator), "!|" (hidden separator).

#ifndef MUMBLE_MUMBLE_TOOLBARLAYOUT_H_
#define MUMBLE_MUMBLE_TOOLBARLAYOUT_H_

#include <QtCore/QCoreApplication>
#include <QtCore/QStringList>

namespace ToolbarLayout {

struct Item {
	const char *id;
	const char *label;
	/// objectName of the MainWindow action whose icon is shown, nullptr = text only
	const char *actionName;
};

inline const char *separatorId() { return "|"; }

/// Built-in buttons in the order stock Mumble (plus this fork) shows them
inline const Item *items(int &count) {
	static const Item list[] = { { "connect", QT_TRANSLATE_NOOP("ToolbarLayout", "Connect"), "qaServerConnect" },
								 { "info", QT_TRANSLATE_NOOP("ToolbarLayout", "Server information"), "qaServerInformation" },
								 { "mute", QT_TRANSLATE_NOOP("ToolbarLayout", "Mute"), "qaAudioMute" },
								 { "deafen", QT_TRANSLATE_NOOP("ToolbarLayout", "Deafen"), "qaAudioDeaf" },
								 { "record", QT_TRANSLATE_NOOP("ToolbarLayout", "Record"), "qaRecording" },
								 { "comment", QT_TRANSLATE_NOOP("ToolbarLayout", "Self comment"), "qaSelfComment" },
								 { "transmit", QT_TRANSLATE_NOOP("ToolbarLayout", "Transmit mode drop-down"), nullptr },
								 { "config", QT_TRANSLATE_NOOP("ToolbarLayout", "Settings"), "qaConfigDialog" },
								 { "filter", QT_TRANSLATE_NOOP("ToolbarLayout", "Filter"), "qaFilterToggle" },
								 { "search", QT_TRANSLATE_NOOP("ToolbarLayout", "Search"), "qaSearch" },
								 { "volume", QT_TRANSLATE_NOOP("ToolbarLayout", "Output volume slider"), nullptr },
								 { "profiles", QT_TRANSLATE_NOOP("ToolbarLayout", "Audio profile buttons"), nullptr } };
	count = static_cast< int >(sizeof(list) / sizeof(list[0]));
	return list;
}

inline QString label(const QString &id) {
	int count;
	const Item *list = items(count);
	for (int i = 0; i < count; ++i) {
		if (id == QLatin1String(list[i].id)) {
			return QCoreApplication::translate("ToolbarLayout", list[i].label);
		}
	}
	return id;
}

inline const char *actionName(const QString &id) {
	int count;
	const Item *list = items(count);
	for (int i = 0; i < count; ++i) {
		if (id == QLatin1String(list[i].id)) {
			return list[i].actionName;
		}
	}
	return nullptr;
}

inline QStringList defaultLayout() {
	return { "connect", "info", "|", "mute", "deafen", "record", "|", "comment", "|", "transmit",
			 "profiles", "|", "config", "|", "filter", "|", "search", "volume" };
}

/// Cleans up a stored layout: unknown ids dropped, built-in buttons missing from it appended (shown),
/// each button kept once. Empty input gives the default layout.
inline QStringList normalized(const QStringList &stored) {
	if (stored.isEmpty()) {
		return defaultLayout();
	}

	int count;
	const Item *list = items(count);
	QStringList known;
	for (int i = 0; i < count; ++i) {
		known << QLatin1String(list[i].id);
	}

	QStringList result;
	QStringList seen;
	for (const QString &token : stored) {
		const QString id = token.startsWith(QLatin1Char('!')) ? token.mid(1) : token;
		if (id == QLatin1String("|")) {
			result << token;
		} else if (known.contains(id) && !seen.contains(id)) {
			seen << id;
			result << token;
		}
	}
	for (const QString &id : known) {
		if (!seen.contains(id)) {
			result << id;
		}
	}
	return result;
}

} // namespace ToolbarLayout

#endif
