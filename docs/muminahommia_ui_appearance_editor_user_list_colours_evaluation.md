# UI appearance editor on the Customisation page — evaluation

Date: 2026-11-28. Status: option 1 built (all of it: orbs, row tints, name colours), compiles; not yet linked or run in the app, not committed.

## Question

Add a settings editor to customise the UI "as much as possible", e.g. pick the colour of the user orb, and give a muted user's row a red overlay.

## Verdict

A general "edit everything" UI editor is not worth building. A small **"User list appearance"** group on the Customisation page covers both examples and is cheap, because the code already has the hooks.

## How the look is made today (traced)

| Part | Where | Notes |
|---|---|---|
| Orb (talk state icon) | `src/mumble/UserModel.cpp:236-240` loads `skin:talking_*.svg`; `UserModel::data` `Qt::DecorationRole` at `:449-461` picks one | Each SVG has one fill colour: off `#34A853` (green), on `#44A3F2`, whisper `#9B59B6`, shout `#FBBC05`, muted-talking `#7a7a7a` |
| Same orbs, tray / self icon | `src/mumble/MainWindow.cpp:119-122`, used at `:1185-1195` | Must be recoloured too, or tray and list disagree |
| Row background | `UserModel::data` `Qt::BackgroundRole` at `UserModel.cpp:590` (only channels today: green tint on root for strong cert) | `UserDelegate::paint` (`src/mumble/UserView.cpp:37-40`) already fills any `BackgroundRole` brush — users just never return one |
| Name text colour | `UserDelegate::paint` `UserView.cpp:50,78` uses palette Text/HighlightedText | Ignores `Qt::ForegroundRole`; needs a 3-line change to honour it |
| Repaint on state change | `UserModel.cpp:1055-1056` connects `talkingStateChanged` and `muteDeafStateChanged` to `userStateChanged()` → `dataChanged` | Row tints follow mute/deaf/talk for free |
| Everything else (fonts, backgrounds, chat, borders) | Qt stylesheets: theme `.qss` + `user.qss` in Mumble's data folder (`Themes::setTheme`, `src/mumble/Themes.cpp:84-93`) | Already user-editable with no code |
| Replace any icon | Custom theme folder in `<data folder>/Themes/<Name>/` (`Themes.cpp:112`); skin search path falls back to built-in | Already possible with no code |

## Options (recommended first)

### 1. "User list appearance" group (recommended)

Settings on the Customisation page, each a colour button (`QColorDialog`, with alpha for tints) plus "Reset":

- **Orb colour** per state: idle, talking, whispering, shouting, muted-talking.
  How: read the skin SVG bytes, replace its single fill hex with the chosen colour, build the `QIcon` from the bytes (reuse `SvgIcon` in `src/mumble/SvgIcon.*`). One shared helper used by both `UserModel` and `MainWindow`. Empty colour = untouched skin, so custom themes keep working.
- **Row tint** per state, first match wins: self-muted / server-muted / locally-muted, deafened, talking, friend. Default for muted: red at ~35% alpha (the screenshot example); others off.
  How: return a `QColor` from `UserModel::data` `Qt::BackgroundRole` for users. The delegate already paints it.
- **Name colour** per state (optional, same list). How: return `Qt::ForegroundRole`, make the delegate set it on the palette before `drawItemText`.
- On Apply: rebuild icons and emit one `dataChanged` over the whole model.

Size: roughly 200–300 lines plus the `.ui` group. One sitting.

Places it must reach: `UserModel.cpp/.h` (icons, `data()`), `UserView.cpp` (ForegroundRole), `MainWindow.cpp` (tray icons), `CustomisationConfig.cpp/.h/.ui`, `Settings.h/.cpp` (+ JSON save/load like the other Customisation settings), translations (new strings only).

Risks:
- Selected row: the theme's selection highlight paints over the tint. Acceptable (selection should win), but worth checking in Dark theme.
- Channel-listener rows (`item->isListener`) must not get the muted tint (they report as server-muted at `UserModel.cpp:500`).
- Self-mute orb workaround at `UserModel.cpp:441` forces the idle orb; keep it.
- Colour-only signalling is fine for accessibility because the mute icons on the right stay.

### 2. Stylesheet editor (later, only if wanted)

A text box on the Customisation page that edits `user.qss` and applies with `qApp->setStyleSheet` on Apply. Covers fonts, background, chat area, tabs, buttons. Cannot do per-state rows or orb colours (QSS cannot see mute state). Writing QSS by hand is fiddly, so its value is low; the same thing already works by editing `user.qss` in Notepad.

### 3. Full visual "edit everything" editor — skip

Mumble's look is split across QSS, SVG skins, hardcoded painting and HTML in the chat log. A generic editor with live preview would be a large subsystem to maintain against upstream merges. Options 1 + the existing `user.qss` give most of the value.

## Next step

Build option 1, starting with row tint for muted users (smallest, visible result), then orb colours, then name colours.

## Current state (2026-11-28)

- Code: `src/mumble/UserListAppearance.{h,cpp}` (colours, orb tint, row/name state priority deafened > muted > talking > friend), setting `user_list_colours` (`Settings::qslUserListColours`, entries `key=#aarrggbb`, `key=` = no colour), group "User list colours" on the Customisation page, applied on Apply/OK via `CustomisationConfig::accept()`.
- Default: muted rows get red `#5aed1c24` (alpha 90); everything else looks stock.
- Fixed while building: `UserDelegate::paint` painted `BackgroundRole` twice, so translucent tints looked ~1.8x stronger; now cleared from the style option after the manual fill.
- Not covered: the Talking UI window and search dialog still use the uncoloured orbs.
- Next step: close Mumble, run the full build, check the page and a muted user's row (also when selected), then commit.
