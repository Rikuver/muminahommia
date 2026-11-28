// Personal customisation (muminahommia): user list colours (talk orbs, row tints, name colours),
// set on the Customisation page.

#ifndef MUMBLE_MUMBLE_USERLISTAPPEARANCE_H_
#define MUMBLE_MUMBLE_USERLISTAPPEARANCE_H_

#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtGui/QColor>
#include <QtGui/QIcon>

class ClientUser;

namespace UserListAppearance {

enum Slot {
	OrbIdle,
	OrbTalking,
	OrbWhispering,
	OrbShouting,
	OrbMutedTalking,
	RowDeafened,
	RowMuted,
	RowTalking,
	RowFriend,
	NameDeafened,
	NameMuted,
	NameTalking,
	NameFriend,
	Count
};

/// Stable id stored in the settings ("orb_idle", "row_muted", ...)
QString key(Slot slot);
/// Colour used when the settings have no entry for the slot; invalid = theme look
QColor defaultColour(Slot slot);
/// Settings entries are "key=#aarrggbb", or "key=" for "no colour" (overrides a default)
QColor colourIn(const QStringList &entries, Slot slot);
/// Colour from Global::get().s, cached until reload()
QColor colour(Slot slot);
/// Re-reads the colours from Global::get().s
void reload();

/// The icon recoloured to the slot's colour, or unchanged if the slot has none
QIcon tintedOrb(const QIcon &icon, Slot slot);
/// Row background / name colour for a user row, invalid = theme look
QColor rowColour(const ClientUser *user);
QColor nameColour(const ClientUser *user);

} // namespace UserListAppearance

#endif
