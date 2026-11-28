// Personal customisation (muminahommia): user list colours, see UserListAppearance.h.

#include "UserListAppearance.h"

#include "ClientUser.h"
#include "Global.h"

#include <QtGui/QPainter>
#include <QtGui/QPixmap>

#include <array>

namespace UserListAppearance {

static std::array< QColor, Count > cache;

QString key(Slot slot) {
	static const char *const keys[Count] = { "orb_idle",     "orb_talking",  "orb_whispering", "orb_shouting",
											 "orb_muted",    "row_deafened", "row_muted",      "row_talking",
											 "row_friend",   "name_deafened", "name_muted",    "name_talking",
											 "name_friend" };
	return QLatin1String(keys[slot]);
}

QColor defaultColour(Slot slot) {
	if (slot == RowMuted) {
		return QColor(237, 28, 36, 90);
	}
	return QColor();
}

QColor colourIn(const QStringList &entries, Slot slot) {
	const QString prefix = key(slot) + QLatin1Char('=');
	for (const QString &entry : entries) {
		if (entry.startsWith(prefix)) {
			// Empty or malformed value = no colour (QColor of an invalid name is invalid)
			return QColor(entry.mid(prefix.size()));
		}
	}
	return defaultColour(slot);
}

QColor colour(Slot slot) {
	return cache[slot];
}

void reload() {
	for (int i = 0; i < Count; ++i) {
		cache[i] = colourIn(Global::get().s.qslUserListColours, static_cast< Slot >(i));
	}
}

QIcon tintedOrb(const QIcon &icon, Slot slot) {
	const QColor c = colour(slot);
	if (!c.isValid()) {
		return icon;
	}
	QIcon tinted;
	for (int size : { 16, 22, 24, 32, 44, 48, 64, 96, 128, 256 }) {
		QPixmap pm = icon.pixmap(size, size);
		QPainter p(&pm);
		// Keeps the orb's shape and transparency, replaces its colour
		p.setCompositionMode(QPainter::CompositionMode_SourceIn);
		p.fillRect(pm.rect(), c);
		p.end();
		tinted.addPixmap(pm);
	}
	return tinted;
}

// First state that applies and has a colour wins; slots per kind are ordered deafened, muted, talking, friend
static QColor stateColour(const ClientUser *user, Slot deafened) {
	const bool states[] = { user->bDeaf || user->bSelfDeaf,
							user->bMute || user->bSuppress || user->bSelfMute || user->bLocalMute,
							user->tsState != Settings::Passive, !user->qsFriendName.isEmpty() };
	for (int i = 0; i < 4; ++i) {
		const QColor c = colour(static_cast< Slot >(deafened + i));
		if (states[i] && c.isValid()) {
			return c;
		}
	}
	return QColor();
}

QColor rowColour(const ClientUser *user) {
	return stateColour(user, RowDeafened);
}

QColor nameColour(const ClientUser *user) {
	return stateColour(user, NameDeafened);
}

} // namespace UserListAppearance
