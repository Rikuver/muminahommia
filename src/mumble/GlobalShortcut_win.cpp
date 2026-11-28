// Copyright 2007-2023 The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

// For detailed info about RAWKEYBOARD handling:
// https://blog.molecular-matters.com/2011/09/05/properly-handling-keyboard-input

#ifdef _MSVC_LANG
#	pragma warning(push)
// SPSCQueue does some funky alignment tricks which trigger the C4316
// warning about potential misalignment on the heap.
// We just have to trust the SPSCQueue implementation here.
#	pragma warning(disable : 4316)
#endif

#include "GlobalShortcut_win.h"

#include "Global.h"

#ifdef USE_GKEY
#	include "GKey.h"
#endif

#include <algorithm>
#include <codecvt>
#include <iomanip>
#include <mutex>
#include <sstream>

#include <QDebug>
#include <QUuid>

extern "C" {
// clang-format off
// Do NOT change the order of the includes below or compile errors will occur!
#include <hidsdi.h>
#include <hidpi.h>
// clang-format on
}

// From os_win.cpp
extern HWND mumble_mw_hwnd;

struct InputHid {
	uint32_t button = 0;
	std::string deviceName;
	std::string devicePrefix;

	friend QDataStream &operator<<(QDataStream &stream, const InputHid &output) {
		stream << static_cast< quint32 >(output.button);
		stream << QString::fromStdString(output.deviceName);
		stream << QString::fromStdString(output.devicePrefix);

		return stream;
	}

	friend QDataStream &operator>>(QDataStream &stream, InputHid &input) {
		quint32 button;
		QString deviceName;
		QString devicePrefix;

		stream >> button;
		stream >> deviceName;
		stream >> devicePrefix;

		input.button       = static_cast< uint32_t >(button);
		input.deviceName   = deviceName.toStdString();
		input.devicePrefix = devicePrefix.toStdString();

		return stream;
	}

	bool operator==(const InputHid &rhs) const {
		return this->button == rhs.button && this->deviceName == rhs.deviceName
			   && this->devicePrefix == rhs.devicePrefix;
	}

	bool operator<(const InputHid &rhs) const {
		return this->button < rhs.button && this->deviceName < rhs.deviceName && this->devicePrefix < rhs.devicePrefix;
	}
};
Q_DECLARE_METATYPE(InputHid)

struct InputKeyboard {
	bool e0;
	uint16_t code;

	friend QDataStream &operator<<(QDataStream &stream, const InputKeyboard &output) {
		stream << output.e0;
		stream << static_cast< quint16 >(output.code);

		return stream;
	}

	friend QDataStream &operator>>(QDataStream &stream, InputKeyboard &input) {
		quint16 code;

		stream >> input.e0;
		stream >> code;

		input.code = static_cast< uint16_t >(code);

		return stream;
	}

	bool operator==(const InputKeyboard &rhs) const { return this->e0 == rhs.e0 && this->code == rhs.code; }

	bool operator<(const InputKeyboard &rhs) const { return this->e0 < rhs.e0 && this->code < rhs.code; }
};
Q_DECLARE_METATYPE(InputKeyboard)

enum class InputMouse { Left = 1, Right, Middle, Side_1, Side_2 };
Q_DECLARE_METATYPE(InputMouse)

/// Builds the InputKeyboard of a raw input keyboard event.
static InputKeyboard keyFromRawInput(const USHORT flags, USHORT scanCode, const USHORT virtualKey) {
	if (virtualKey == VK_NUMLOCK) {
		// Keys like “Pause / Break” and “Numlock” act strangely,
		// sometimes like they are not even the same physical key.
		// They use the so called escaped sequences, which we have to decipher.
		scanCode = static_cast< USHORT >(MapVirtualKey(virtualKey, MAPVK_VK_TO_VSC) | 0x100);
	}

	// E0 and E1 are escape sequences used for certain special keys, such as PRINT and PAUSE/BREAK.
	// See https://www.win.tue.nl/~aeb/linux/kbd/scancodes-1.html.
	if (flags & RI_KEY_E1) {
		// For escaped sequences, turn the virtual key into the correct scan code using MapVirtualKey().
		// MapVirtualKey() is unable to map VK_PAUSE (this is a known bug), hence we map that by hand.
		scanCode = virtualKey != VK_PAUSE ? static_cast< USHORT >(MapVirtualKey(virtualKey, MAPVK_VK_TO_VSC)) : 0x45;
	}

	InputKeyboard input = {};
	input.code          = scanCode;
	input.e0            = flags & RI_KEY_E0;
	return input;
}

/// Builds the same InputKeyboard that keyFromRawInput() builds from raw input,
/// out of the key information of low-level hooks and window messages.
static InputKeyboard keyFromVirtualKey(const DWORD virtualKey, const DWORD scanCode, const bool extended) {
	InputKeyboard input = {};
	input.code          = static_cast< uint16_t >(scanCode);
	input.e0            = extended;

	switch (virtualKey) {
		case VK_NUMLOCK:
			input.code = static_cast< uint16_t >(MapVirtualKey(VK_NUMLOCK, MAPVK_VK_TO_VSC) | 0x100);
			// Low-level hooks and window messages report Num Lock as extended, raw input doesn't.
			input.e0 = false;
			break;
		case VK_SHIFT:
		case VK_RSHIFT:
			// Low-level hooks report the right shift key as extended, raw input doesn't.
			input.e0 = false;
			break;
	}

	return input;
}

#ifdef USE_XBOXINPUT
struct InputXinput {
	uint8_t device;
	uint8_t code;

	friend QDataStream &operator<<(QDataStream &stream, const InputXinput &output) {
		stream << static_cast< qint8 >(output.device);
		stream << static_cast< qint8 >(output.code);

		return stream;
	}

	friend QDataStream &operator>>(QDataStream &stream, InputXinput &input) {
		quint8 device;
		quint8 code;

		stream >> device;
		stream >> code;

		input.device = static_cast< uint8_t >(device);
		input.code   = static_cast< uint8_t >(code);

		return stream;
	}

	bool operator==(const InputXinput &rhs) const { return this->device == rhs.device && this->code == rhs.code; }

	bool operator<(const InputXinput &rhs) const { return this->device < rhs.device && this->code < rhs.code; }
};
Q_DECLARE_METATYPE(InputXinput)
#endif
#ifdef USE_GKEY
struct InputGkey {
	bool keyboard;
	uint8_t button;
	uint8_t mode;

	friend QDataStream &operator<<(QDataStream &stream, const InputGkey &output) {
		stream << output.keyboard;
		stream << static_cast< qint8 >(output.button);
		stream << static_cast< qint8 >(output.mode);

		return stream;
	}

	friend QDataStream &operator>>(QDataStream &stream, InputGkey &input) {
		quint8 button;
		quint8 mode;

		stream >> input.keyboard;
		stream >> button;
		stream >> mode;

		input.button = static_cast< uint8_t >(button);
		input.mode   = static_cast< uint8_t >(mode);

		return stream;
	}

	bool operator==(const InputGkey &rhs) const {
		return this->keyboard == rhs.keyboard && this->button == rhs.button && this->mode == rhs.mode;
	}

	bool operator<(const InputGkey &rhs) const {
		return this->keyboard < rhs.keyboard && this->button < rhs.button && this->mode < rhs.mode;
	}
};
Q_DECLARE_METATYPE(InputGkey)
#endif

GlobalShortcutEngine *GlobalShortcutEngine::platformInit() {
	return new GlobalShortcutWin();
}

void GlobalShortcutWin::registerMetaTypes() {
	static bool registered = false;

	// Only register the MetaTypes once.
	if (!registered) {
		registered = true;

		qRegisterMetaType< InputHid >();
		qRegisterMetaTypeStreamOperators< InputHid >();
		QMetaType::registerComparators< InputHid >();

		qRegisterMetaType< InputKeyboard >();
		qRegisterMetaTypeStreamOperators< InputKeyboard >();
		QMetaType::registerComparators< InputKeyboard >();

		qRegisterMetaType< InputMouse >();
		qRegisterMetaTypeStreamOperators< InputMouse >();
		QMetaType::registerComparators< InputMouse >();
#ifdef USE_XBOXINPUT
		qRegisterMetaType< InputXinput >();
		qRegisterMetaTypeStreamOperators< InputXinput >();
		QMetaType::registerComparators< InputXinput >();
#endif
#ifdef USE_GKEY
		qRegisterMetaType< InputGkey >();
		qRegisterMetaTypeStreamOperators< InputGkey >();
		QMetaType::registerComparators< InputGkey >();
#endif
	}
}

QList< Shortcut > GlobalShortcutWin::migrateSettings(const QList< Shortcut > &oldShortcuts) {
	constexpr QUuid KEYBOARD_UUID(0x6F1D2B61, 0xD5A0, 0x11CF, 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00);
	constexpr QUuid MOUSE_UUID(0x6F1D2B60, 0xD5A0, 0x11CF, 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00);
	constexpr QUuid XINPUT_UUID(0xCA3937E3, 0x640C, 0x4D9E, 0x9E, 0xF3, 0x90, 0x3F, 0x8B, 0x4F, 0xBC, 0xAB);
	constexpr QUuid GKEY_KEYBOARD_UUID(0x153E64E6, 0x98C8, 0x4E03, 0x80, 0xEF, 0x5F, 0xFD, 0x33, 0xD2, 0x5B, 0x8A);
	constexpr QUuid GKEY_MOUSE_UUID(0xC41E60AF, 0x9022, 0x46CF, 0xBC, 0x39, 0x37, 0x98, 0x10, 0x82, 0xD7, 0x16);

	QList< Shortcut > newShortcuts;

	for (Shortcut shortcut : oldShortcuts) {
		bool ok = true;

		for (QVariant &button : shortcut.qlButtons) {
			if (!button.isValid()) {
				// This happens when the user runs a version that uses
				// the old format after the migration is performed.
				ok = false;
				break;
			}

			if (button.userType() == qMetaTypeId< InputHid >() || button.userType() == qMetaTypeId< InputKeyboard >()
				|| button.userType() == qMetaTypeId< InputMouse >()
#ifdef USE_XBOXINPUT
				|| button.userType() == qMetaTypeId< InputXinput >()
#endif
#ifdef USE_GKEY
				|| button.userType() == qMetaTypeId< InputGkey >()
#endif
			) {
				// Already in the new format.
				continue;
			}

			const QVariantList entries = button.toList();
			if (entries.size() < 2) {
				ok = false;
				break;
			}

			auto value = entries.at(0).toUInt(&ok);
			if (!ok) {
				break;
			}

			const auto uuid = entries.at(1).toUuid();
			if (uuid == KEYBOARD_UUID) {
				InputKeyboard input;
				input.code = (value & ~0x8000U) >> 8;
				input.e0   = value & 0x8000U;

				// With DirectInput the extended bit is:
				// - Set for the Pause key.
				// - Unset for the Numlock key.
				// With raw input it's the opposite.
				if (input.code == 0x45) {
					input.e0 = !input.e0;
				}

				button = QVariant::fromValue(input);
			} else if (uuid == MOUSE_UUID) {
				value >>= 8;
				if (value < 3 || value > 7) {
					ok = false;
					break;
				}

				button = QVariant::fromValue(static_cast< InputMouse >(value - 2));
#ifdef USE_XBOXINPUT
			} else if (uuid == XINPUT_UUID) {
				InputXinput input;
				input.device = (value >> 24) & 0xFF;
				input.code   = value & 0x00FFFFFF;

				button = QVariant::fromValue(input);
#endif
#ifdef USE_GKEY
			} else if (uuid == GKEY_KEYBOARD_UUID) {
				InputGkey input = {};
				input.keyboard  = true;
				input.mode      = value >> 16;
				input.button    = value & 0xFFFF;

				button = QVariant::fromValue(input);
			} else if (uuid == GKEY_MOUSE_UUID) {
				InputGkey input = {};
				input.button    = value;

				button = QVariant::fromValue(input);
#endif
			} else {
				ok = false;
				break;
			}
		}

		if (ok) {
			newShortcuts << shortcut;
		}
	}

	return newShortcuts;
}

GlobalShortcutWin::GlobalShortcutWin()
	: m_msgQueue(GlobalShortcutWin::QUEUE_CAPACITY)
#ifdef USE_XBOXINPUT
	  ,
	  m_xinputDevices(0), m_xinputLastPacket()
#endif
{
	// Register the MetaTypes if they have not already been registered (e.g in Settings)
	registerMetaTypes();

	s_instance = this;

	start();
}

GlobalShortcutWin::~GlobalShortcutWin() {
	requestInterruption();
	{ std::lock_guard< std::mutex > lock(m_waitMutex); }
	m_condVar.notify_all();
	wait();

	// The hook thread is only created by our own thread, which isn't running anymore.
	if (m_hookThread.joinable()) {
		PostThreadMessageW(m_hookThreadId, WM_QUIT, 0, 0);
		m_hookThread.join();
	}

	s_instance = nullptr;
}

GlobalShortcutWin *GlobalShortcutWin::s_instance = nullptr;

void GlobalShortcutWin::needRemap() {
	// Wake up our thread so that the new shortcuts (and the hooks needed for suppression)
	// are applied right away, instead of on the next input event.
	// bNeedRemap was set by the caller; locking ensures that run() is either already waiting or will see it.
	{ std::lock_guard< std::mutex > lock(m_waitMutex); }
	m_condVar.notify_all();
}

bool GlobalShortcutWin::canSuppress() {
	return !m_hookFailed;
}

std::size_t GlobalShortcutWin::keyboardSlot(uint16_t code, bool e0) {
	if (code >= SUPPRESS_KEYBOARD_SLOTS / 2) {
		return SUPPRESS_INVALID_SLOT;
	}

	return code | (e0 ? SUPPRESS_KEYBOARD_SLOTS / 2 : 0);
}

std::size_t GlobalShortcutWin::mouseSlot(int button) {
	const std::size_t slot = SUPPRESS_KEYBOARD_SLOTS + static_cast< std::size_t >(button);
	return slot < SUPPRESS_SLOTS ? slot : SUPPRESS_INVALID_SLOT;
}

void GlobalShortcutWin::hookThreadMain() {
	// All system input waits for the hooks, so a starved hook thread lags every application, games included.
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);

	// Calling PeekMessage() forces the creation of this thread's message queue.
	MSG msg;
	PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

	WNDCLASSW windowClass     = {};
	windowClass.lpfnWndProc   = hookWindowProc;
	windowClass.hInstance     = GetModuleHandleW(nullptr);
	windowClass.lpszClassName = L"MumbleGlobalShortcutHookWindow";
	RegisterClassW(&windowClass);
	const HWND window = CreateWindowExW(0, windowClass.lpszClassName, nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
										windowClass.hInstance, nullptr);
	if (!window) {
		qWarning("GlobalShortcutWin: Failed to create the hook window, error %lu!", GetLastError());
	}
	m_hookWindow = window;

	m_hookThreadId = GetCurrentThreadId();

	HHOOK keyboardHook = nullptr;
	HHOOK mouseHook    = nullptr;

	auto applyHook = [](HHOOK &hook, const bool want, const int type, const HOOKPROC proc, const char *name) {
		if (hook) {
			// Windows silently removes hooks whose callback takes too long (LowLevelHooksTimeout).
			// There's no way to get notified, so we reinstall the hook whenever the shortcuts change.
			if (!UnhookWindowsHookEx(hook) && want) {
				qWarning("GlobalShortcutWin: The %s hook had been removed by the system, reinstalling it.", name);
			}
			hook = nullptr;
		}

		if (want) {
			hook = SetWindowsHookExW(type, proc, GetModuleHandleW(nullptr), 0);
			if (!hook) {
				qWarning("GlobalShortcutWin: Failed to install %s hook, error %lu!", name, GetLastError());
			}
		}
	};

	// Low-level hook callbacks are dispatched from within GetMessage().
	while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
		if (msg.message == WM_APP) {
			bool wantKeyboard, wantMouse;
			{
				std::lock_guard< std::mutex > lock(m_stateMutex);
				wantKeyboard = m_wantKeyboardHook;
				wantMouse    = m_wantMouseHook;
			}

			applyHook(keyboardHook, wantKeyboard, WH_KEYBOARD_LL, keyboardHookProc, "keyboard");
			applyHook(mouseHook, wantMouse, WH_MOUSE_LL, mouseHookProc, "mouse");

			m_hookFailed = (wantKeyboard && !keyboardHook) || (wantMouse && !mouseHook);
			// A key pressed before the shortcuts changed may not be suppressible anymore.
			m_pressedInOwnWindow.fill(false);
		} else {
			DispatchMessageW(&msg);
		}
	}

	m_hookWindow = nullptr;
	if (window) {
		DestroyWindow(window);
	}

	if (keyboardHook) {
		UnhookWindowsHookEx(keyboardHook);
	}
	if (mouseHook) {
		UnhookWindowsHookEx(mouseHook);
	}
}

void GlobalShortcutWin::updateSuppressionHooks() {
	for (auto &suppressible : m_suppressible) {
		suppressible = false;
	}

	bool wantKeyboard = false;
	bool wantMouse    = false;

	for (int i = 0; i < qlButtonList.size(); ++i) {
		const QVariant &button = qlButtonList.at(i);

		std::size_t slot = SUPPRESS_INVALID_SLOT;
		if (button.userType() == qMetaTypeId< InputKeyboard >()) {
			const auto key = button.value< InputKeyboard >();
			slot           = keyboardSlot(key.code, key.e0);
		} else if (button.userType() == qMetaTypeId< InputMouse >()) {
			const auto mouseButton = button.value< InputMouse >();
			// Suppressing the left mouse button would make the system unusable.
			if (mouseButton != InputMouse::Left) {
				slot = mouseSlot(static_cast< int >(mouseButton));
			}
		}

		if (slot == SUPPRESS_INVALID_SLOT) {
			continue;
		}

		for (const ShortcutKey *sk : qlShortcutList.at(i)) {
			if (sk->s.bSuppress) {
				m_suppressible[slot] = true;
				if (slot < SUPPRESS_KEYBOARD_SLOTS) {
					wantKeyboard = true;
				} else {
					wantMouse = true;
				}
				break;
			}
		}
	}

	m_wantKeyboardHook = wantKeyboard;
	m_wantMouseHook    = wantMouse;

	// shortcut: once started, the hook thread idles in GetMessage() until shutdown even without hooks; stopping it
	// here would need joining outside m_stateMutex (the hook thread takes it), do that if an idle thread ever matters.
	if (!m_hookThread.joinable()) {
		if (!wantKeyboard && !wantMouse) {
			// Suppression was never used, so there's no need for the hook thread.
			return;
		}

		m_hookThread = std::thread(&GlobalShortcutWin::hookThreadMain, this);
		// Wait for the hook thread to create its message queue, so that we can post messages to it.
		while (!m_hookThreadId) {
			std::this_thread::yield();
		}
	}

	// Always notify the hook thread, so that it also reinstalls hooks that were removed by the system.
	PostThreadMessageW(m_hookThreadId, WM_APP, 0, 0);
}

bool GlobalShortcutWin::handleHookedButton(const std::size_t slot, const QVariant &button, const bool down) {
	std::lock_guard< std::mutex > lock(m_stateMutex);
	// The shortcuts may have changed since the caller checked.
	if (!m_suppressible[slot]) {
		return false;
	}

	// For the keyboard, the hook is called before the raw input message is generated, and blocking the
	// event prevents it. Mouse raw input arrives regardless and in either order; handleButton() ignores
	// whichever report comes second, as the state of the button didn't change.
	return handleButton(button, down);
}

LRESULT CALLBACK GlobalShortcutWin::keyboardHookProc(int code, WPARAM wParam, LPARAM lParam) {
	GlobalShortcutWin *self = s_instance;
	if (code == HC_ACTION && self) {
		const auto info = reinterpret_cast< const KBDLLHOOKSTRUCT * >(lParam);

		if (info->vkCode != 0xFF && info->dwExtraInfo != INJECTED_MARKER) {
			const InputKeyboard input =
				keyFromVirtualKey(info->vkCode, info->scanCode, (info->flags & LLKHF_EXTENDED) != 0);
			const bool down        = !(info->flags & LLKHF_UP);
			const std::size_t slot = keyboardSlot(input.code, input.e0);

			if (!down && slot != SUPPRESS_INVALID_SLOT && self->m_pressedInOwnWindow[slot]) {
				// The key was pressed while our own window had focus and focus moved on before its release.
				// Windows saw the press, so let the release through as well, or the key would stay held.
				self->handleHookedButton(slot, QVariant::fromValue(input), down);
				self->ownWindowKeyReleased(slot);
				return CallNextHookEx(nullptr, code, wParam, lParam);
			}

			// Let everything that isn't suppressible through right away, without taking any lock.
			if (slot != SUPPRESS_INVALID_SLOT && self->m_suppressible[slot]
				&& self->handleHookedButton(slot, QVariant::fromValue(input), down)) {
				// If Windows saw the press anyway (elevated window, hook timeout, suppression enabled mid-press),
				// blocking the release would leave the key held in every application.
				if (down || !(GetAsyncKeyState(static_cast< int >(info->vkCode)) & 0x8000)) {
					return 1;
				}
			}
		}
	}

	return CallNextHookEx(nullptr, code, wParam, lParam);
}

bool GlobalShortcutWin::filterOwnInputMessage(const MSG &msg) {
	switch (msg.message) {
		case WM_KEYDOWN:
		case WM_SYSKEYDOWN:
		case WM_KEYUP:
		case WM_SYSKEYUP:
			break;
		default:
			return false;
	}

	if (GetMessageExtraInfo() == static_cast< LPARAM >(INJECTED_MARKER)) {
		// A lock key that we toggled back, nothing in Mumble should react to it.
		return true;
	}

	const DWORD scanCode = (msg.lParam >> 16) & 0xFF;
	const bool extended  = (msg.lParam & (1 << 24)) != 0;
	const bool down      = msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN;
	// wParam may be VK_PROCESSKEY while an IME is active, so recognize Num Lock by its scan code.
	const DWORD virtualKey = scanCode == 0x45 && extended ? VK_NUMLOCK : static_cast< DWORD >(msg.wParam);

	if (virtualKey == VK_SNAPSHOT) {
		// Windows only delivers the release of Print Screen, it's handled through raw input.
		return false;
	}

	const InputKeyboard key = keyFromVirtualKey(virtualKey, scanCode, extended);

	OwnInput input  = {};
	input.slot      = keyboardSlot(key.code, key.e0);
	input.button    = QVariant::fromValue(key);
	input.down      = down;
	input.firstDown = down && !(msg.lParam & (1 << 30));

	// Let everything that isn't suppressible through right away.
	if (input.slot == SUPPRESS_INVALID_SLOT || !m_suppressible[input.slot]) {
		return false;
	}

	if (down && virtualKey == VK_CONTROL && !extended) {
		// With AltGr, Windows generates a fake left Ctrl press right before the right Alt press.
		// Raw input and the keyboard hook don't report it as the left Ctrl key, so we must ignore it as well.
		MSG next;
		if (PeekMessageW(&next, msg.hwnd, WM_KEYFIRST, WM_KEYLAST, PM_NOREMOVE | PM_NOYIELD)
			&& (next.message == WM_KEYDOWN || next.message == WM_SYSKEYDOWN) && next.wParam == VK_MENU
			&& (next.lParam & (1 << 24)) && next.time == msg.time) {
			return false;
		}
	}

	// Decide on the hook thread, like for the hooks: handleButton() emits signals, which must not
	// be delivered directly to the main thread's objects while we're holding m_stateMutex.
	const HWND hookWindow = m_hookWindow;
	return hookWindow && SendMessageW(hookWindow, WM_OWN_INPUT, 0, reinterpret_cast< LPARAM >(&input)) != 0;
}

/// @returns The virtual key code of Caps/Num/Scroll Lock if the slot belongs to one of them, otherwise 0.
static DWORD lockKeyOfSlot(const std::size_t slot) {
	// Without the E0 flag, a key's slot is its scan code (see GlobalShortcutWin::keyboardSlot()).
	if (slot == 0x3A) {
		return VK_CAPITAL;
	}
	if (slot == (MapVirtualKey(VK_NUMLOCK, MAPVK_VK_TO_VSC) | 0x100)) {
		return VK_NUMLOCK;
	}
	if (slot == 0x46) {
		return VK_SCROLL;
	}
	return 0;
}

bool GlobalShortcutWin::handleOwnInput(const OwnInput &input) {
	bool suppress = handleHookedButton(input.slot, input.button, input.down);

	if (input.down) {
		if (suppress && input.firstDown) {
			m_pressedInOwnWindow[input.slot] = true;

			// Windows toggled the lock state on this press, before our window got the key.
			// Toggle it back right away, so that the lock stays off while the key is held.
			if (const DWORD lockKey = lockKeyOfSlot(input.slot)) {
				// Inject after the input has been handled, not while the main thread waits for us.
				PostMessageW(m_hookWindow, WM_RETOGGLE, lockKey, 0);
			}
		}
	} else if (m_pressedInOwnWindow[input.slot]) {
		// We dropped the press, so drop the release as well.
		suppress = true;
		ownWindowKeyReleased(input.slot);
	}

	return suppress;
}

void GlobalShortcutWin::ownWindowKeyReleased(const std::size_t slot) {
	// The lock state was already toggled back on the press, see handleOwnInput().
	m_pressedInOwnWindow[slot] = false;
}

LRESULT CALLBACK GlobalShortcutWin::hookWindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
	GlobalShortcutWin *self = s_instance;

	switch (msg) {
		case WM_OWN_INPUT:
			return self && self->handleOwnInput(*reinterpret_cast< const OwnInput * >(lParam)) ? 1 : 0;
		case WM_RETOGGLE: {
			const auto virtualKey = static_cast< WORD >(wParam);
			// A lock key only toggles when it goes down from the released state. If it's still held,
			// release it and press it again: Windows then still considers it held until the user releases
			// it, which keeps the key state consistent. Otherwise, press and release it.
			const bool held = (GetAsyncKeyState(virtualKey) & 0x8000) != 0;

			INPUT inputs[2] = {};
			for (INPUT &input : inputs) {
				input.type           = INPUT_KEYBOARD;
				input.ki.wVk         = virtualKey;
				input.ki.wScan       = static_cast< WORD >(MapVirtualKeyW(virtualKey, MAPVK_VK_TO_VSC));
				input.ki.dwFlags     = virtualKey == VK_NUMLOCK ? KEYEVENTF_EXTENDEDKEY : 0;
				input.ki.dwExtraInfo = INJECTED_MARKER;
			}
			inputs[held ? 0 : 1].ki.dwFlags |= KEYEVENTF_KEYUP;

			if (SendInput(2, inputs, sizeof(INPUT)) != 2) {
				qWarning("GlobalShortcutWin: Failed to restore the state of a lock key, error %lu!", GetLastError());
			}
			return 0;
		}
	}

	return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK GlobalShortcutWin::mouseHookProc(int code, WPARAM wParam, LPARAM lParam) {
	GlobalShortcutWin *self = s_instance;
	if (code == HC_ACTION && self) {
		const auto info = reinterpret_cast< const MSLLHOOKSTRUCT * >(lParam);

		InputMouse button = InputMouse::Left;
		bool down         = false;
		bool isButton     = true;

		switch (wParam) {
			case WM_RBUTTONDOWN:
			case WM_RBUTTONUP:
				button = InputMouse::Right;
				down   = wParam == WM_RBUTTONDOWN;
				break;
			case WM_MBUTTONDOWN:
			case WM_MBUTTONUP:
				button = InputMouse::Middle;
				down   = wParam == WM_MBUTTONDOWN;
				break;
			case WM_XBUTTONDOWN:
			case WM_XBUTTONUP:
				button = HIWORD(info->mouseData) == XBUTTON1 ? InputMouse::Side_1 : InputMouse::Side_2;
				down   = wParam == WM_XBUTTONDOWN;
				break;
			default:
				// Mouse movement, wheel and left button: pass through as fast as possible.
				isButton = false;
		}

		if (isButton) {
			const std::size_t slot = mouseSlot(static_cast< int >(button));
			if (slot != SUPPRESS_INVALID_SLOT) {
				bool &blockedDown = self->m_mouseBlockedDown[slot - SUPPRESS_KEYBOARD_SLOTS];
				if (!down && blockedDown) {
					// Blocking doesn't stop mouse raw input, which may already have reported this release, so
					// handleButton() can't be trusted to say "suppress". A lone button-up still makes apps go back.
					blockedDown = false;
					self->handleHookedButton(slot, QVariant::fromValue(button), down);
					return 1;
				}
				if (self->m_suppressible[slot] && self->handleHookedButton(slot, QVariant::fromValue(button), down)) {
					blockedDown = down;
					return 1;
				}
			}
		}
	}

	return CallNextHookEx(nullptr, code, wParam, lParam);
}

void GlobalShortcutWin::run() {
#ifdef USE_XBOXINPUT
	if (Global::get().s.bEnableXboxInput) {
		static_assert(std::numeric_limits< uint8_t >::max() >= XBOXINPUT_MAX_DEVICES,
					  "Higher XBOXINPUT_MAX_DEVICES than anticipated.");

		m_xinput = std::make_unique< XboxInput >();
		if (!m_xinput->isValid()) {
			qWarning("GlobalShortcutWin: Failed to initialize XboxInput!");
			m_xinput.reset();
		}
	}
#endif
#ifdef USE_GKEY
	if (Global::get().s.bEnableGKey) {
		static_assert(std::numeric_limits< uint8_t >::max() >= GKEY_MAX_KEYBOARD_MODE,
					  "GKEY_MAX_KEYBOARD_MODE is higher than anticipated.");
		static_assert(std::numeric_limits< uint8_t >::max() >= GKEY_MAX_MOUSE_BUTTON,
					  "GKEY_MAX_MOUSE_BUTTON is higher than anticipated.");

		m_gkey = std::make_unique< GKeyLibrary >();
		if (!m_gkey->isValid()) {
			qWarning("GlobalShortcutWin: Failed to initialize GKey!");
			m_gkey.reset();
		}
	}
#endif
	// Wait for MainWindow's constructor to finish, so that we can get the window's handle.
	while (!mumble_mw_hwnd) {
		yieldCurrentThread();
	}

	constexpr uint8_t NRID   = 5;
	RAWINPUTDEVICE rid[NRID] = {};

	rid[0].usUsagePage = HID_USAGE_PAGE_GENERIC;
	rid[0].usUsage     = HID_USAGE_GENERIC_MOUSE;
	rid[0].dwFlags     = RIDEV_INPUTSINK;
	rid[0].hwndTarget  = mumble_mw_hwnd;

	rid[1].usUsagePage = HID_USAGE_PAGE_GENERIC;
	rid[1].usUsage     = HID_USAGE_GENERIC_JOYSTICK;
	rid[1].dwFlags     = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY;
	rid[1].hwndTarget  = mumble_mw_hwnd;

	rid[2].usUsagePage = HID_USAGE_PAGE_GENERIC;
	rid[2].usUsage     = HID_USAGE_GENERIC_GAMEPAD;
	rid[2].dwFlags     = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY;
	rid[2].hwndTarget  = mumble_mw_hwnd;

	rid[3].usUsagePage = HID_USAGE_PAGE_GENERIC;
	rid[3].usUsage     = HID_USAGE_GENERIC_KEYBOARD;
	rid[3].dwFlags     = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY;
	rid[3].hwndTarget  = mumble_mw_hwnd;

	rid[4].usUsagePage = HID_USAGE_PAGE_GENERIC;
	rid[4].usUsage     = HID_USAGE_GENERIC_MULTI_AXIS_CONTROLLER;
	rid[4].dwFlags     = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY;
	rid[4].hwndTarget  = mumble_mw_hwnd;

	if (!RegisterRawInputDevices(rid, NRID, sizeof(RAWINPUTDEVICE))) {
		qWarning("GlobalShortcutWindows: RegisterRawInputDevices() failed with error %u!", GetLastError());
	}

	{
		std::lock_guard< std::mutex > stateLock(m_stateMutex);
		remap();
		updateSuppressionHooks();
	}

	do {
		{
			// The predicate makes sure that remap and shutdown requests are never missed.
			// Raw input doesn't lock m_waitMutex before notifying (to keep that path cheap),
			// a missed notification there is picked up by the next input event.
			std::unique_lock< std::mutex > lock(m_waitMutex);
			m_condVar.wait(lock, [this]() { return bNeedRemap || isInterruptionRequested() || m_msgQueue.front(); });
		}

		if (bNeedRemap) {
			std::lock_guard< std::mutex > stateLock(m_stateMutex);
			remap();
			updateSuppressionHooks();

			// remap() forgets which buttons are down: report held gamepad buttons again on their next report.
			for (auto &entry : m_devices) {
				entry.second.buttons.assign(entry.second.buttons.size(), false);
			}
#ifdef USE_XBOXINPUT
			std::fill(std::begin(m_xinputLastPacket), std::end(m_xinputLastPacket), 0);
#endif
		}

		while (const std::unique_ptr< MsgRaw > *item = m_msgQueue.front()) {
			const std::unique_ptr< MsgRaw > &msg = *item;

			switch (msg->type()) {
				case MsgRaw::Hid:
					// These lock m_stateMutex only around handleButton(): slow device I/O (addDevice(), XInput)
					// must not hold up the low-level hooks, as all system input waits for them.
					processOther();
					processMsgHid(static_cast< MsgHid & >(*msg));
					break;
				case MsgRaw::Keyboard: {
					std::lock_guard< std::mutex > stateLock(m_stateMutex);
					processMsgKeyboard(static_cast< MsgKeyboard & >(*msg));
					break;
				}
				case MsgRaw::Mouse: {
					std::lock_guard< std::mutex > stateLock(m_stateMutex);
					processMsgMouse(static_cast< MsgMouse & >(*msg));
					break;
				}
			}

			m_msgQueue.pop();
		}
	} while (!isInterruptionRequested());
}

bool GlobalShortcutWin::isRateLimited(HANDLE device) {
	if (m_throttleThreshold[device] > 0) {
		m_throttleCounter[device]++;

		if (m_throttleCounter[device] < m_throttleThreshold[device]) {
			// Only let every throttleThreshold-th event through
			return true;
		}

		m_throttleCounter[device] = 0;

		if (m_msgQueue.size() < GlobalShortcutWin::QUEUE_CAPACITY / 2) {
			// Queue is half empty, relax threshold
			m_throttleThreshold[device]--;
			if (m_throttleThreshold[device] == 0) {
				qInfo() << "GlobalShortcutWin: Throttle threshold disabled for device " << device;
			}
		}
	}

	return false;
}

void GlobalShortcutWin::tryPlaceEvent(HANDLE device, bool rawhid, std::unique_ptr< MsgRaw > &&event) {
	const bool enqueued = m_msgQueue.try_emplace(std::move(event));
	if (!enqueued) {
		qWarning() << "GlobalShortcutWin: Failed to enqueue input event - queue full?";

		if (rawhid) {
			// Cap m_throttle at 8192 to prevent excessive event dropping while still protecting the queue
			// 8192 = 2^13 feels like a good upper limit
			m_throttleThreshold[device] = std::min(static_cast< unsigned int >(8192), m_throttleThreshold[device] + 1);
			if (m_throttleThreshold[device] == 1) {
				qInfo() << "GlobalShortcutWin: Throttle threshold enabled for device " << device;
			}

			qInfo() << "GlobalShortcutWin: New throttle threshold for device " << device << " is "
					<< m_throttleThreshold[device];
		}
	}
}

void GlobalShortcutWin::injectRawInputMessage(HRAWINPUT handle, const bool foreground) {
	UINT size = 0;
	if (GetRawInputData(handle, RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER)) != 0) {
		return;
	}

	auto buffer = std::make_unique< uint8_t[] >(size);
	if (GetRawInputData(handle, RID_INPUT, buffer.get(), &size, sizeof(RAWINPUTHEADER)) <= 0) {
		return;
	}

	auto input = reinterpret_cast< const PRAWINPUT >(buffer.get());
	switch (input->header.dwType) {
		case RIM_TYPEMOUSE: {
			const RAWMOUSE &mouse = input->data.mouse;
			// RI_MOUSE_BUTTON_1_DOWN (0x1) to RI_MOUSE_BUTTON_5_UP (0x200); higher bits are the wheels.
			constexpr USHORT BUTTON_FLAGS_MASK = 0x3FF;
			if (!(mouse.usButtonFlags & BUTTON_FLAGS_MASK)) {
				// Movement and wheel only: don't wake our thread or fill the queue thousands of times per second.
				return;
			}
			tryPlaceEvent(input->header.hDevice, false, std::make_unique< MsgMouse >(mouse.usButtonFlags));
			break;
		}
		case RIM_TYPEKEYBOARD: {
			const RAWKEYBOARD &keyboard = input->data.keyboard;
			if (keyboard.MakeCode == KEYBOARD_OVERRUN_MAKE_CODE) {
				// Invalid or unrecognizable combination of keys is pressed or
				// the number of keys pressed exceeds the limit for this keyboard.
				return;
			}

			if (keyboard.VKey == 0xFF) {
				// Discard "fake keys" which are part of an escaped sequence.
				return;
			}

			if (keyboard.ExtraInformation == INJECTED_MARKER) {
				// A lock key that we toggled back, see filterOwnInputMessage().
				return;
			}

			if (foreground && keyboard.VKey != VK_SNAPSHOT) {
				// Suppressible keys also arrive as window messages, which are handled by filterOwnInputMessage().
				const InputKeyboard key = keyFromRawInput(keyboard.Flags, keyboard.MakeCode, keyboard.VKey);
				const std::size_t slot  = keyboardSlot(key.code, key.e0);
				if (slot != SUPPRESS_INVALID_SLOT && m_suppressible[slot]) {
					return;
				}
			}

			tryPlaceEvent(input->header.hDevice, false,
						  std::make_unique< MsgKeyboard >(keyboard.Flags, keyboard.MakeCode, keyboard.VKey));
			break;
		}
		case RIM_TYPEHID: {
			const RAWHID &hid = input->data.hid;
			MsgHid::RawReports reports(hid.bRawData, hid.dwSizeHid * hid.dwCount);

			if (reports.empty()) {
				break;
			}

			// We have had the problem that certain analog input devices (joysticks, wheels) would
			// overwhelm our input event queue with messages and freeze Mumble as a whole. Therefore
			// we have to implement rate-limiting for analog input events, while keyboard and mouse
			// inputs are fine. See: https://github.com/mumble-voip/mumble/issues/6696
			if (isRateLimited(input->header.hDevice)) {
				break;
			}

			tryPlaceEvent(input->header.hDevice, true,
						  std::make_unique< MsgHid >(input->header.hDevice, reports, hid.dwSizeHid));
			break;
		}
		default:
			return;
	}

	m_condVar.notify_all();
}

void GlobalShortcutWin::processMsgHid(MsgHid &msg) {
	auto iter = m_devices.find(msg.deviceHandle);
	if (iter == m_devices.end()) {
		iter = addDevice(msg.deviceHandle);
		if (iter == m_devices.cend()) {
			return;
		}
	}

	auto &device = (*iter).second;
#ifdef USE_XBOXINPUT
	if (device.xinput && m_xinput) {
		return;
	}
#endif
	auto data = reinterpret_cast< PHIDP_PREPARSED_DATA >(&device.data[0]);

	ULONG nUsages = static_cast< ULONG >(device.buttons.size());
	std::vector< USAGE > usages(nUsages);
	if (HidP_GetUsages(HidP_Input, HID_USAGE_PAGE_BUTTON, 0, &usages[0], &nUsages, data, &msg.reports[0],
					   msg.reportSize)
		!= HIDP_STATUS_SUCCESS) {
		return;
	}

	std::vector< bool > buttons(device.buttons.size(), false);
	for (ULONG i = 0; i < nUsages; ++i) {
		buttons[usages[i] - device.usageRange.first] = true;
	}

	// Many gamepads send reports continuously (stick and sensor data), so only handle buttons that changed.
	std::lock_guard< std::mutex > stateLock(m_stateMutex);
	for (uint32_t i = 0; i < buttons.size(); ++i) {
		if (buttons[i] == device.buttons[i]) {
			continue;
		}
		device.buttons[i] = buttons[i];

		InputHid input;
		input.button       = i;
		input.deviceName   = device.name;
		input.devicePrefix = device.prefix;

		handleButton(QVariant::fromValue(input), buttons[i]);
	}
}

void GlobalShortcutWin::processMsgKeyboard(MsgKeyboard &msg) {
	const InputKeyboard input = keyFromRawInput(msg.flags, msg.scanCode, msg.virtualKey);

	handleButton(QVariant::fromValue(input), !(msg.flags & RI_KEY_BREAK));
}

void GlobalShortcutWin::processMsgMouse(const MsgMouse &msg) {
	// Multiple mouse transitions can be contained in a single message.
	// See https://docs.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-rawmouse.
	if (msg.buttonFlags & RI_MOUSE_BUTTON_1_DOWN) {
		handleButton(QVariant::fromValue(InputMouse::Left), true);
	}

	if (msg.buttonFlags & RI_MOUSE_BUTTON_1_UP) {
		handleButton(QVariant::fromValue(InputMouse::Left), false);
	}

	if (msg.buttonFlags & RI_MOUSE_BUTTON_2_DOWN) {
		handleButton(QVariant::fromValue(InputMouse::Right), true);
	}

	if (msg.buttonFlags & RI_MOUSE_BUTTON_2_UP) {
		handleButton(QVariant::fromValue(InputMouse::Right), false);
	}

	if (msg.buttonFlags & RI_MOUSE_BUTTON_3_DOWN) {
		handleButton(QVariant::fromValue(InputMouse::Middle), true);
	}

	if (msg.buttonFlags & RI_MOUSE_BUTTON_3_UP) {
		handleButton(QVariant::fromValue(InputMouse::Middle), false);
	}

	if (msg.buttonFlags & RI_MOUSE_BUTTON_4_DOWN) {
		handleButton(QVariant::fromValue(InputMouse::Side_1), true);
	}

	if (msg.buttonFlags & RI_MOUSE_BUTTON_4_UP) {
		handleButton(QVariant::fromValue(InputMouse::Side_1), false);
	}

	if (msg.buttonFlags & RI_MOUSE_BUTTON_5_DOWN) {
		handleButton(QVariant::fromValue(InputMouse::Side_2), true);
	}

	if (msg.buttonFlags & RI_MOUSE_BUTTON_5_UP) {
		handleButton(QVariant::fromValue(InputMouse::Side_2), false);
	}
}

GlobalShortcutWin::DeviceMap::iterator GlobalShortcutWin::addDevice(const HANDLE deviceHandle) {
	RID_DEVICE_INFO deviceInfo = {};
	UINT size                  = sizeof(deviceInfo);
	if (GetRawInputDeviceInfo(deviceHandle, RIDI_DEVICEINFO, &deviceInfo, &size) <= 0) {
		return m_devices.end();
	}

	Device device;

	// E.g. "[045E:02EA]"
	std::stringstream nameStream;
	nameStream << std::uppercase << std::hex << std::setfill('0');
	nameStream << '[';
	nameStream << std::setw(4) << deviceInfo.hid.dwVendorId;
	nameStream << ':';
	nameStream << std::setw(4) << deviceInfo.hid.dwProductId;
	nameStream << ']';

	device.prefix = nameStream.str() + ':';

	if (GetRawInputDeviceInfo(deviceHandle, RIDI_DEVICENAME, nullptr, &size) == 0) {
		std::wstring name;
		name.resize(size);
		// E.g. "\\?\HID#VID_045E&PID_02FF&IG_00#8&15c9c520&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030}"
		if (GetRawInputDeviceInfo(deviceHandle, RIDI_DEVICENAME, &name[0], &size) > 0) {
#ifdef USE_XBOXINPUT
			if (name.find(L"IG_") != name.npos) {
				device.xinput = true;
			}
#endif
			auto handle = CreateFile(name.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
									 nullptr, OPEN_EXISTING, 0, nullptr);
			if (handle != INVALID_HANDLE_VALUE) {
				// From
				// https://docs.microsoft.com/en-us/windows-hardware/drivers/ddi/hidsdi/nf-hidsdi-hidd_getproductstring:
				// "For USB devices, the maximum string length is 126 wide characters (not including the terminating
				// NULL character)."
				//
				// std::string::resize() doesn't take the NULL character into account, but an extra byte doesn't hurt.
				name.clear();
				name.resize(127);

				std::wstring_convert< std::codecvt_utf8_utf16< wchar_t > > conv;

				if (HidD_GetManufacturerString(handle, &name[0], static_cast< ULONG >(sizeof(wchar_t) * name.size()))) {
					nameStream << ' ' << conv.to_bytes(name);
					name.clear();
				}

				if (HidD_GetProductString(handle, &name[0], static_cast< ULONG >(sizeof(wchar_t) * name.size()))) {
					nameStream << ' ' << conv.to_bytes(name);
				}

				CloseHandle(handle);
			}
		}
	}

	device.name = nameStream.str();

	if (GetRawInputDeviceInfo(deviceHandle, RIDI_PREPARSEDDATA, nullptr, &size) != 0) {
		return m_devices.end();
	}

	device.data.resize(size);
	auto data = reinterpret_cast< PHIDP_PREPARSED_DATA >(&device.data[0]);
	if (GetRawInputDeviceInfo(deviceHandle, RIDI_PREPARSEDDATA, data, &size) <= 0) {
		return m_devices.end();
	}

	HIDP_CAPS caps;
	if (HidP_GetCaps(data, &caps) != HIDP_STATUS_SUCCESS) {
		return m_devices.end();
	}

	USHORT nCaps = caps.NumberInputButtonCaps;
	std::vector< HIDP_BUTTON_CAPS > buttonCaps(nCaps);
	if (HidP_GetSpecificButtonCaps(HidP_Input, HID_USAGE_PAGE_BUTTON, 0, 0, &buttonCaps[0], &nCaps, data)
		!= HIDP_STATUS_SUCCESS) {
		return m_devices.end();
	}

	device.usageRange.first  = buttonCaps[0].Range.UsageMin;
	device.usageRange.second = buttonCaps[0].Range.UsageMax;
	device.buttons.resize(device.usageRange.second - device.usageRange.first + 1);

	if (device.xinput) {
		++m_xinputDevices;
		m_xinputLastEmptyCheck = {};
	}

	qInfo("GlobalShortcutWin: \"%s\" added", device.name.c_str());

	return m_devices.insert({ deviceHandle, device }).first;
}

void GlobalShortcutWin::deviceRemoved(const HANDLE deviceHandle) {
	const auto iter = m_devices.find(deviceHandle);
	if (iter == m_devices.cend()) {
		return;
	}

	const auto &device = (*iter).second;
	if (device.xinput) {
		--m_xinputDevices;
	}

	qInfo("GlobalShortcutWin: \"%s\" removed", device.name.c_str());

	m_devices.erase(iter);
}
#ifdef USE_XBOXINPUT
bool GlobalShortcutWin::xinputIsPressed(const uint8_t bit, const XboxInputState &state) {
	// The buttons field of XboxInputState contains a bit
	// for each button on the Xbox controller. The official
	// headers enumerate the bits via XINPUT_GAMEPAD_*.
	// The official mapping uses all 16-bits, but leaves
	// bit 10 and 11 (counting from 0) undocumented.
	//
	// It turns out that bit 10 is the guide button,
	// which can be queried using the non-public
	// XInputGetStateEx() function.
	//
	// Our mapping uses the bit number as a button index.
	// So 0x1 -> 0, 0x2 -> 1, 0x4 -> 2, and so on...
	//
	// However, since the buttons field is only a 16-bit value,
	// and we also want to use the left and right triggers as
	// buttons, we assign them the button indexes 16 and 17.
	switch (bit) {
		case 16:
			return state.leftTrigger > XBOXINPUT_TRIGGER_THRESHOLD;
		case 17:
			return state.rightTrigger > XBOXINPUT_TRIGGER_THRESHOLD;
		default:
			return state.buttons & (1 << bit);
	}
}
#endif
void GlobalShortcutWin::processOther() {
#ifdef USE_XBOXINPUT
	if (m_xinput && m_xinputDevices > 0) {
		// We're called for every HID report and GetState() is slow for empty slots, so check those once a second.
		const auto now        = std::chrono::steady_clock::now();
		const bool checkEmpty = now - m_xinputLastEmptyCheck >= std::chrono::seconds(1);
		if (checkEmpty) {
			m_xinputLastEmptyCheck = now;
		}

		for (uint8_t i = 0; i < XBOXINPUT_MAX_DEVICES; ++i) {
			if (!m_xinputConnected[i] && !checkEmpty) {
				continue;
			}

			XboxInputState state;
			m_xinputConnected[i] = m_xinput->GetState(i, &state) == ERROR_SUCCESS;
			if (!m_xinputConnected[i]) {
				continue;
			}

			// Skip the result of GetState() if the packet number hasn't changed,
			// or if we're at the first packet.
			if (m_xinputLastPacket[i] != 0 && state.packetNumber == m_xinputLastPacket[i]) {
				continue;
			}

			InputXinput input = {};
			input.device      = i;

			{
				std::lock_guard< std::mutex > stateLock(m_stateMutex);
				for (uint8_t j = 0; j < 18; ++j) {
					input.code = j;
					handleButton(QVariant::fromValue(input), xinputIsPressed(j, state));
				}
			}

			m_xinputLastPacket[i] = state.packetNumber;
		}
	}
#endif
#ifdef USE_GKEY
	if (m_gkey) {
		std::lock_guard< std::mutex > stateLock(m_stateMutex);
		InputGkey input = {};
		input.keyboard  = false;

		for (uint8_t button = GKEY_MIN_MOUSE_BUTTON; button <= GKEY_MAX_MOUSE_BUTTON; ++button) {
			input.button = button;
			handleButton(QVariant::fromValue(input), m_gkey->isMouseButtonPressed(button));
		}

		input.keyboard = true;

		for (uint8_t mode = GKEY_MIN_KEYBOARD_MODE; mode <= GKEY_MAX_KEYBOARD_MODE; ++mode) {
			input.mode = mode;

			for (uint8_t button = GKEY_MIN_KEYBOARD_BUTTON; button <= GKEY_MAX_KEYBOARD_BUTTON; ++button) {
				input.button = button;
				handleButton(QVariant::fromValue(input), m_gkey->isKeyboardGkeyPressed(button, mode));
			}
		}
	}
#endif
}

GlobalShortcutWin::ButtonInfo GlobalShortcutWin::buttonInfo(const QVariant &button) {
	ButtonInfo info;

	// Unfortunately qMetaTypeId() is not a constexpr function.
	// As a result, we cannot use a switch-case.
	if (button.userType() == qMetaTypeId< InputHid >()) {
		const auto input  = button.value< InputHid >();
		info.device       = QString::fromStdString(input.deviceName);
		info.devicePrefix = QString::fromStdString(input.devicePrefix);
		info.name         = QString::number(input.button);
	} else if (button.userType() == qMetaTypeId< InputKeyboard >()) {
		info.device = tr("Keyboard");

		const auto input = button.value< InputKeyboard >();
		wchar_t buffer[MAX_PATH];
		if (GetKeyNameText((input.code << 16) | (input.e0 << 24), buffer, MAX_PATH)) {
			info.name = QString::fromWCharArray(buffer);
		} else {
			// If GetKeyNameText() cannot find the name. Show a K prefix and the scan code instead of Unknown.
			// For keys like F13 - F24
			info.devicePrefix = QStringLiteral("K");
			info.name         = QString::number(static_cast< uint >(input.code));
		}
	} else if (button.userType() == qMetaTypeId< InputMouse >()) {
		info.device       = tr("Mouse");
		info.devicePrefix = QStringLiteral("M");

		const auto input = button.value< InputMouse >();
		info.name        = QString::number(static_cast< uint >(input));
	}
#ifdef USE_XBOXINPUT
	else if (button.userType() == qMetaTypeId< InputXinput >()) {
		const auto input  = button.value< InputXinput >();
		info.device       = QString::fromLatin1("Xbox controller #%1").arg(input.device + 1);
		info.devicePrefix = QString::fromLatin1("Xbox%1:").arg(input.device + 1);

		// Translate from our own button index mapping to
		// the actual Xbox controller button names.
		// For a description of the mapping, see the state
		// querying code in GlobalShortcutWin::timeTicked().
		switch (input.code) {
			case 0:
				info.name = QStringLiteral("Up");
				break;
			case 1:
				info.name = QStringLiteral("Down");
				break;
			case 2:
				info.name = QStringLiteral("Left");
				break;
			case 3:
				info.name = QStringLiteral("Right");
				break;
			case 4:
				info.name = QStringLiteral("Start");
				break;
			case 5:
				info.name = QStringLiteral("Back");
				break;
			case 6:
				info.name = QStringLiteral("LeftThumb");
				break;
			case 7:
				info.name = QStringLiteral("RightThumb");
				break;
			case 8:
				info.name = QStringLiteral("LeftShoulder");
				break;
			case 9:
				info.name = QStringLiteral("RightShoulder");
				break;
			case 10:
				info.name = QStringLiteral("Guide");
				break;
			case 11:
				info.name = QStringLiteral("11");
				break;
			case 12:
				info.name = QStringLiteral("A");
				break;
			case 13:
				info.name = QStringLiteral("B");
				break;
			case 14:
				info.name = QStringLiteral("X");
				break;
			case 15:
				info.name = QStringLiteral("Y");
				break;
			case 16:
				info.name = QStringLiteral("LeftTrigger");
				break;
			case 17:
				info.name = QStringLiteral("RightTrigger");
		}
	}
#endif
#ifdef USE_GKEY
	else if (button.userType() == qMetaTypeId< InputGkey >()) {
		info.device       = QStringLiteral("Logitech G-keys");
		info.devicePrefix = QStringLiteral("GKey:");

		const auto input = button.value< InputGkey >();
		if (input.keyboard) {
			info.name = m_gkey->getKeyboardGkeyString(input.button, input.mode);
		} else {
			info.name = m_gkey->getMouseButtonString(input.button);
		}
	}
#endif

	return info;
}

#ifdef _MSVC_LANG
#	pragma warning(pop)
#endif
