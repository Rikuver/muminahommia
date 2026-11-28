// Personal customisation (muminahommia): settings page for features added in this fork.

#ifndef MUMBLE_MUMBLE_CUSTOMISATIONCONFIG_H_
#define MUMBLE_MUMBLE_CUSTOMISATIONCONFIG_H_

#include "ConfigDialog.h"

#include "AudioOutputToken.h"
#include "ui_CustomisationConfig.h"

class QCheckBox;
class QToolButton;
class QSpinBox;

class CustomisationConfig : public ConfigWidget, Ui::CustomisationConfig {
private:
	Q_OBJECT
	Q_DISABLE_COPY(CustomisationConfig)
public:
	/// The unique name of this ConfigWidget
	static const QString name;
	CustomisationConfig(Settings &st);
	QString title() const Q_DECL_OVERRIDE;
	const QString &getName() const Q_DECL_OVERRIDE;
	QIcon icon() const Q_DECL_OVERRIDE;

public slots:
	void save() const Q_DECL_OVERRIDE;
	void load(const Settings &r) Q_DECL_OVERRIDE;
	void accept() const Q_DECL_OVERRIDE;
	void on_qpbClearChatHistory_clicked();
	void on_qpbChatHistoryBrowse_clicked();
	void on_qpbToolbarLeft_clicked();
	void on_qpbToolbarRight_clicked();
	void on_qpbToolbarHideShow_clicked();
	void on_qpbToolbarAddSeparator_clicked();
	void on_qpbToolbarReset_clicked();

private:
	/// Keys of the audio profile shortcuts (GlobalShortcutType::AudioProfileN), also editable on the Shortcuts page
	QList< QList< QVariant > > qlProfileShortcuts;
	/// Only profiles changed here are written on save, so an edit made on the Shortcuts page is not overwritten
	mutable QList< QList< QVariant > > qlProfileShortcutsLoaded;
	QList< QPushButton * > qlProfileShortcutButtons;
	void updateProfileShortcutButton(int slot);

	/// Working copy of Settings::qslUserListColours, one colour button per UserListAppearance::Slot
	QStringList qslUserListColours;
	QList< QCheckBox * > qlUserListColourChecks;
	QList< QToolButton * > qlUserListColourButtons;
	void setupUserListColours();
	void setUserListColour(int slot, const QString &value, bool useDefault);
	void updateUserListColourButtons();

	/// Auto-gain settings, in the order of AutoGainLimiter::Params, and the preview that plays a test clip
	QSpinBox *qsbAutoGain[7] = {};
	AudioOutputToken m_autoGainPreview;
	void setupAutoGain();
	void playAutoGainPreview(bool withAutoGain);

	void fillToolbarLists(const QStringList &layout);
	QListWidget *activeToolbarList() const;
	void moveToolbarRow(int delta);
	/// The hidden list keeps exactly one separator, as a source to drag new ones from
	void keepOneHiddenSeparator();
};

#endif
