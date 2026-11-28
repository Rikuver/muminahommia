// Personal customisation (muminahommia): settings page for features added in this fork.

#include "CustomisationConfig.h"

#include "AudioOutput.h"
#include "AudioOutputSample.h"
#include "AudioProfiles.h"
#include "AutoGainLimiter.h"
#include "ChatHistory.h"
#include "Global.h"
#include "GlobalShortcut.h"
#include "GlobalShortcutButtons.h"
#include "GlobalShortcutTypes.h"
#include "MainWindow.h"
#include "Settings.h"
#include "ToolbarLayout.h"
#include "UserListAppearance.h"
#include "UserModel.h"

#include <QtCore/QTemporaryDir>
#include <QtGui/QPainter>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QColorDialog>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMenu>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <vector>

const QString CustomisationConfig::name = QLatin1String("CustomisationConfig");

static ConfigWidget *CustomisationConfigNew(Settings &st) {
	return new CustomisationConfig(st);
}

// Last page in the list
static ConfigRegistrar registrar(6100, CustomisationConfigNew);

CustomisationConfig::CustomisationConfig(Settings &st) : ConfigWidget(st) {
	setupUi(this);

	// Only one of the two lists has a selection, so Move/Hide act on the right one
	connect(qlwToolbarItems, &QListWidget::itemSelectionChanged, this, [this]() {
		if (!qlwToolbarItems->selectedItems().isEmpty()) {
			qlwToolbarHidden->clearSelection();
		}
	});
	connect(qlwToolbarHidden, &QListWidget::itemSelectionChanged, this, [this]() {
		if (!qlwToolbarHidden->selectedItems().isEmpty()) {
			qlwToolbarItems->clearSelection();
		}
	});
	// The hidden area always holds exactly one separator to drag from; extras dropped there are deleted
	const auto keepOne = [this]() {
		QMetaObject::invokeMethod(this, [this]() { keepOneHiddenSeparator(); }, Qt::QueuedConnection);
	};
	connect(qlwToolbarHidden->model(), &QAbstractItemModel::rowsInserted, this, keepOne);
	connect(qlwToolbarHidden->model(), &QAbstractItemModel::rowsRemoved, this, keepOne);

	for (int slot = 0; slot < AudioProfiles::Count; ++slot) {
		qlProfileShortcuts << QList< QVariant >();
		qlProfileShortcutsLoaded << QList< QVariant >();

		QLabel *label = new QLabel(this);
		label->setObjectName(QString::fromLatin1("qlProfileShortcutName%1").arg(slot));
		QPushButton *set = new QPushButton(this);
		QPushButton *clear = new QPushButton(tr("Clear"), this);
		set->setObjectName(QString::fromLatin1("qpbProfileShortcut%1").arg(slot));
		label->setBuddy(set);
		connect(set, &QPushButton::clicked, this, [this, slot]() {
			GlobalShortcutButtons dialog(this);
			dialog.setButtons(qlProfileShortcuts.at(slot));
			if (dialog.exec() == QDialog::Accepted) {
				qlProfileShortcuts[slot] = dialog.buttons();
				updateProfileShortcutButton(slot);
			}
		});
		connect(clear, &QPushButton::clicked, this, [this, slot]() {
			qlProfileShortcuts[slot].clear();
			updateProfileShortcutButton(slot);
		});
		QPushButton *info = new QPushButton(tr("Contents..."), this);
		info->setToolTip(tr("Shows every audio setting this profile covers and its saved value."));
		connect(info, &QPushButton::clicked, this, [this, slot]() {
			const QString profileName = AudioProfiles::name(slot);
			QDialog dialog(this);
			dialog.setWindowTitle(profileName.isEmpty() ? tr("Profile %1").arg(slot + 1) : profileName);
			QVBoxLayout *layout = new QVBoxLayout(&dialog);
			layout->addWidget(new QLabel(tr("Audio settings covered by a profile. \"default\" means the profile "
											"stores no custom value for it."),
										 &dialog));
			QPlainTextEdit *text = new QPlainTextEdit(AudioProfiles::describe(slot), &dialog);
			text->setReadOnly(true);
			layout->addWidget(text);
			QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
			connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
			layout->addWidget(buttons);
			dialog.resize(500, 450);
			dialog.exec();
		});
		qglProfileShortcuts->addWidget(label, slot, 0);
		qglProfileShortcuts->addWidget(set, slot, 1);
		qglProfileShortcuts->addWidget(clear, slot, 2);
		qglProfileShortcuts->addWidget(info, slot, 3);
		qglProfileShortcuts->setColumnStretch(1, 1);
		qlProfileShortcutButtons << set;
	}

	setupUserListColours();
	setupAutoGain();
}

void CustomisationConfig::setupAutoGain() {
	struct Row {
		QString label;
		QString suffix;
		int min, max;
		QString tip;
	};
	// Same order as the Settings::iAutoGain* fields used in load() and save()
	const Row rows[7] = {
		{ tr("Target level"), tr(" dB"), -60, -3,
		  tr("How loud a voice should end up (average level, dB below full scale).") },
		{ tr("Max. boost"), tr(" dB"), 0, 30, tr("The most a quiet voice is raised.") },
		{ tr("Max. cut"), tr(" dB"), 0, 30, tr("The most a loud voice is lowered.") },
		{ tr("Attack"), tr(" ms"), 1, 2000, tr("How quickly the volume goes down when the user gets louder.") },
		{ tr("Release"), tr(" ms"), 50, 10000, tr("How slowly the volume comes back up when the user gets quieter.") },
		{ tr("Silence threshold"), tr(" dB"), -90, -20,
		  tr("Anything quieter than this (silence, background noise) does not change the volume.") },
		{ tr("Peak limit"), tr(" dB"), -30, 0,
		  tr("Nothing is allowed above this level, even a sudden shout after a whisper. 0 is full scale; the limit cannot be turned off.") },
	};
	for (int i = 0; i < 7; ++i) {
		QLabel *label = new QLabel(rows[i].label, this);
		QSpinBox *box = new QSpinBox(this);
		box->setRange(rows[i].min, rows[i].max);
		box->setSuffix(rows[i].suffix);
		box->setToolTip(rows[i].tip);
		box->setAccessibleName(tr("Auto-gain: %1").arg(rows[i].label));
		label->setBuddy(box);
		qglAutoGain->addWidget(label, i, 0);
		qglAutoGain->addWidget(box, i, 1);
		qsbAutoGain[i] = box;
	}
	qglAutoGain->setColumnStretch(2, 1);

	QPushButton *without = new QPushButton(tr("Play test clip without auto-gain"), this);
	QPushButton *with    = new QPushButton(tr("Play test clip with auto-gain"), this);
	const QString tip =
		tr("Plays a voice that starts as a whisper, becomes normal and ends in a sudden shout, using the "
		   "values above (not yet applied). Turn your output volume up first.");
	without->setToolTip(tip);
	with->setToolTip(tip);
	connect(without, &QPushButton::clicked, this, [this]() { playAutoGainPreview(false); });
	connect(with, &QPushButton::clicked, this, [this]() { playAutoGainPreview(true); });
	qglAutoGain->addWidget(without, 7, 0, 1, 2);
	qglAutoGain->addWidget(with, 8, 0, 1, 2);
}

void CustomisationConfig::playAutoGainPreview(bool withAutoGain) {
	AudioOutputPtr ao = Global::get().ao;
	if (!ao) {
		return;
	}

	SoundFile file(QLatin1String(":/wb_male.oga"));
	if (!file.isOpen() || file.samplerate() <= 0 || file.channels() <= 0) {
		return;
	}
	const std::size_t channels = static_cast< std::size_t >(file.channels());
	std::vector< float > raw;
	std::vector< float > block(4096 * channels);
	for (sf_count_t n; (n = file.read(block.data(), static_cast< sf_count_t >(block.size()))) > 0;) {
		raw.insert(raw.end(), block.begin(), block.begin() + n);
	}
	const std::size_t frames = raw.size() / channels;
	if (frames < 3) {
		return;
	}
	std::vector< float > clip(frames);
	for (std::size_t f = 0; f < frames; ++f) {
		float sum = 0.f;
		for (std::size_t c = 0; c < channels; ++c) {
			sum += raw[f * channels + c];
		}
		clip[f] = sum / static_cast< float >(channels);
	}

	// Whisper, normal voice, shout: each third of the clip set to its own average level
	const float levelsDb[3] = { -38.f, -22.f, -12.f };
	for (std::size_t part = 0; part < 3; ++part) {
		const std::size_t from = frames * part / 3;
		const std::size_t to   = frames * (part + 1) / 3;
		double sum             = 0.0;
		for (std::size_t f = from; f < to; ++f) {
			sum += static_cast< double >(clip[f]) * clip[f];
		}
		const float rms = static_cast< float >(std::sqrt(sum / static_cast< double >(to - from)));
		if (rms <= 0.f) {
			continue;
		}
		const float gain = std::pow(10.f, levelsDb[part] / 20.f) / rms;
		for (std::size_t f = from; f < to; ++f) {
			clip[f] = std::max(-1.f, std::min(clip[f] * gain, 1.f));
		}
	}

	if (withAutoGain) {
		AutoGainLimiter::Params p;
		p.targetDb   = static_cast< float >(qsbAutoGain[0]->value());
		p.maxBoostDb = static_cast< float >(qsbAutoGain[1]->value());
		p.maxCutDb   = static_cast< float >(qsbAutoGain[2]->value());
		p.attackMs   = static_cast< float >(qsbAutoGain[3]->value());
		p.releaseMs  = static_cast< float >(qsbAutoGain[4]->value());
		p.gateDb     = static_cast< float >(qsbAutoGain[5]->value());
		p.ceilingDb  = static_cast< float >(qsbAutoGain[6]->value());
		AutoGainLimiter::State state;
		// Same chunk size as live playback (10 ms)
		const std::size_t chunk = std::max< std::size_t >(1, static_cast< std::size_t >(file.samplerate()) / 100);
		for (std::size_t f = 0; f < frames; f += chunk) {
			AutoGainLimiter::process(clip.data() + f, std::min(chunk, frames - f), 1,
									 static_cast< float >(file.samplerate()), p, state);
		}
	}

	// Playback reads from a file, so write the clip to a temporary WAV first
	static QTemporaryDir dir;
	if (!dir.isValid()) {
		return;
	}
	const QString path = dir.filePath(QLatin1String("auto_gain_preview.wav"));
	SF_INFO info       = {};
	info.samplerate    = file.samplerate();
	info.channels      = 1;
	info.format        = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
	m_autoGainPreview  = AudioOutputToken(); // shortcut: the old clip may still play while its file is rewritten
	SNDFILE *out       = sf_open(path.toLocal8Bit().constData(), SFM_WRITE, &info);
	if (!out) {
		return;
	}
	sf_write_float(out, clip.data(), static_cast< sf_count_t >(frames));
	sf_close(out);
	m_autoGainPreview = ao->playSample(path, 1.0f, false);
}

void CustomisationConfig::setupUserListColours() {
	using namespace UserListAppearance;
	struct Column {
		QString title;
		QList< QPair< QString, Slot > > entries;
	};
	// Row and name entries follow the priority in UserListAppearance::rowColour (deafened, muted, talking, friend)
	const QList< Column > columns = {
		{ tr("Talk orb (dot before the name)"),
		  { { tr("Not talking"), OrbIdle },
			{ tr("Talking"), OrbTalking },
			{ tr("Whispering"), OrbWhispering },
			{ tr("Shouting"), OrbShouting },
			{ tr("Talking while muted"), OrbMutedTalking } } },
		{ tr("Row background"),
		  { { tr("Deafened"), RowDeafened },
			{ tr("Muted"), RowMuted },
			{ tr("Talking"), RowTalking },
			{ tr("Friend"), RowFriend } } },
		{ tr("Name text"),
		  { { tr("Deafened"), NameDeafened },
			{ tr("Muted"), NameMuted },
			{ tr("Talking"), NameTalking },
			{ tr("Friend"), NameFriend } } },
	};

	// One short line each: word-wrapped labels in this grid get clipped
	qglUserListColours->addWidget(new QLabel(tr("Tick a box to use your own colour. Click the square to change it."),
											 this),
								  0, 0, 1, 9);

	for (int i = 0; i < Count; ++i) {
		qlUserListColourChecks << nullptr;
		qlUserListColourButtons << nullptr;
	}
	for (int c = 0; c < columns.size(); ++c) {
		const Column &column = columns.at(c);
		QLabel *title = new QLabel(QLatin1String("<b>") + column.title.toHtmlEscaped() + QLatin1String("</b>"), this);
		qglUserListColours->addWidget(title, 1, c * 3, 1, 2);
		for (int r = 0; r < column.entries.size(); ++r) {
			const QString label = column.entries.at(r).first;
			const int slot      = column.entries.at(r).second;
			const QString fullName = column.title + QLatin1String(": ") + label;

			QCheckBox *check = new QCheckBox(label, this);
			check->setAccessibleName(fullName);
			QToolButton *swatch = new QToolButton(this);
			swatch->setIconSize(QSize(28, 14));
			swatch->setAccessibleName(tr("Change colour: %1").arg(fullName));
			swatch->setToolTip(tr("Click to change the colour"));

			// Picks a colour for the slot from a short list (the free picker is fiddly); false if cancelled
			const auto pick = [this, slot, fullName, swatch]() {
				// shortcut: row tints use a fixed see-through strength, add a strength slider if anyone wants one
				const bool isRow = slot >= RowDeafened && slot <= RowFriend;
				const auto withStrength = [isRow](QColor colour) {
					if (isRow) {
						colour.setAlpha(90);
					}
					return colour;
				};
				const QList< QPair< QString, QColor > > presets = {
					{ tr("Red"), QColor(237, 28, 36) },     { tr("Orange"), QColor(255, 140, 0) },
					{ tr("Yellow"), QColor(251, 188, 5) },  { tr("Green"), QColor(52, 168, 83) },
					{ tr("Teal"), QColor(0, 170, 170) },    { tr("Blue"), QColor(68, 163, 242) },
					{ tr("Purple"), QColor(155, 89, 182) }, { tr("Pink"), QColor(255, 105, 180) },
					{ tr("Grey"), QColor(128, 128, 128) },  { tr("White"), QColor(255, 255, 255) },
				};
				QMenu menu(this);
				for (const auto &preset : presets) {
					QPixmap pm(16, 16);
					pm.fill(withStrength(preset.second));
					menu.addAction(QIcon(pm), preset.first)->setData(withStrength(preset.second));
				}
				menu.addSeparator();
				QAction *other = menu.addAction(tr("Other colour..."));
				QAction *chosen = menu.exec(swatch->mapToGlobal(QPoint(0, swatch->height())));

				QColor picked;
				if (chosen == other) {
					QColor start = colourIn(qslUserListColours, static_cast< Slot >(slot));
					picked = QColorDialog::getColor(start.isValid() ? start : QColor(Qt::white), this, fullName);
					if (picked.isValid()) {
						picked = withStrength(picked);
					}
				} else if (chosen) {
					picked = chosen->data().value< QColor >();
				}
				if (picked.isValid()) {
					setUserListColour(slot, picked.name(QColor::HexArgb), false);
				}
				return picked.isValid();
			};
			connect(check, &QCheckBox::clicked, this, [this, slot, pick](bool on) {
				if (on) {
					if (!pick()) {
						updateUserListColourButtons();
					}
				} else {
					// No stored entry is the same as off, unless the slot has a default colour
					const bool hasDefault = defaultColour(static_cast< Slot >(slot)).isValid();
					setUserListColour(slot, QString(), !hasDefault);
				}
			});
			connect(swatch, &QToolButton::clicked, this, pick);

			qglUserListColours->addWidget(check, r + 2, c * 3);
			qglUserListColours->addWidget(swatch, r + 2, c * 3 + 1);
			qlUserListColourChecks[slot]  = check;
			qlUserListColourButtons[slot] = swatch;
		}
		// Gap between the columns
		qglUserListColours->setColumnMinimumWidth(c * 3 + 2, 24);
	}

	QLabel *note = new QLabel(tr("Muted and talking at once? The state higher in the list wins."), this);
	note->setToolTip(tr("Order: deafened, muted, talking, friend. The mute and deafen icons are shown as before."));
	qglUserListColours->addWidget(note, 7, 0, 1, 9);

	QPushButton *reset = new QPushButton(tr("Reset all colours to default"), this);
	connect(reset, &QPushButton::clicked, this, [this]() {
		qslUserListColours.clear();
		updateUserListColourButtons();
	});
	qglUserListColours->addWidget(reset, 8, 0, 1, 9, Qt::AlignLeft);
	qglUserListColours->setColumnStretch(8, 1);
}

void CustomisationConfig::setUserListColour(int slot, const QString &value, bool useDefault) {
	const QString prefix = UserListAppearance::key(static_cast< UserListAppearance::Slot >(slot)) + QLatin1Char('=');
	for (int i = qslUserListColours.size() - 1; i >= 0; --i) {
		if (qslUserListColours.at(i).startsWith(prefix)) {
			qslUserListColours.removeAt(i);
		}
	}
	if (!useDefault) {
		qslUserListColours << prefix + value;
	}
	updateUserListColourButtons();
}

void CustomisationConfig::updateUserListColourButtons() {
	using namespace UserListAppearance;
	for (int slot = 0; slot < Count; ++slot) {
		const QColor colour = colourIn(qslUserListColours, static_cast< Slot >(slot));
		QToolButton *swatch = qlUserListColourButtons.at(slot);
		qlUserListColourChecks.at(slot)->setChecked(colour.isValid());
		swatch->setEnabled(colour.isValid());
		if (colour.isValid()) {
			// Drawn over the list background so a see-through colour looks as it will in the list
			QPixmap pm(swatch->iconSize());
			pm.fill(palette().color(QPalette::Base));
			QPainter p(&pm);
			p.fillRect(pm.rect(), colour);
			p.end();
			swatch->setIcon(QIcon(pm));
		} else {
			swatch->setIcon(QIcon());
		}
	}
}

void CustomisationConfig::accept() const {
	MainWindow *mw = Global::get().mw;
	if (mw) {
		mw->loadTalkingIcons();
		mw->updateTrayIcon();
		mw->pmModel->reloadAppearance();
	}
}

void CustomisationConfig::updateProfileShortcutButton(int slot) {
	const QList< QVariant > &buttons = qlProfileShortcuts.at(slot);
	QString text;
	for (const QVariant &button : buttons) {
		if (!text.isEmpty()) {
			text += QLatin1String(" + ");
		}
		const GlobalShortcutEngine::ButtonInfo info = GlobalShortcutEngine::engine->buttonInfo(button);
		text += info.devicePrefix + info.name;
	}
	qlProfileShortcutButtons.at(slot)->setText(text.isEmpty() ? tr("Not set (click to set)") : text);

	// Same name as on the top bar button
	const QString profileName = AudioProfiles::name(slot);
	findChild< QLabel * >(QString::fromLatin1("qlProfileShortcutName%1").arg(slot))
		->setText(profileName.isEmpty() ? tr("Profile %1").arg(slot + 1) : profileName);
}

QString CustomisationConfig::title() const {
	return tr("Customisation");
}

const QString &CustomisationConfig::getName() const {
	return CustomisationConfig::name;
}

QIcon CustomisationConfig::icon() const {
	return QIcon(QLatin1String("skin:config_basic.png"));
}

void CustomisationConfig::load(const Settings &r) {
	qgbChatHistory->setChecked(r.bChatHistoryEnabled);
	qsbChatHistoryMax->setValue(r.iChatHistoryMaxMessages);
	qsbChatHistoryRestore->setValue(r.iChatHistoryRestoreCount);
	qcbChatHistoryImages->setChecked(r.bChatHistoryStoreImages);
	qleChatHistoryDirectory->setText(r.qsChatHistoryDirectory);
	qcbChatSendAsTyped->setChecked(r.bChatSendAsTyped);
	qcbChatStripReceivedFormatting->setChecked(r.bChatStripReceivedFormatting);
	fillToolbarLists(ToolbarLayout::normalized(r.qslToolbarLayout));
	qslUserListColours = r.qslUserListColours;
	updateUserListColourButtons();
	qsbAutoGain[0]->setValue(r.iAutoGainTargetDb);
	qsbAutoGain[1]->setValue(r.iAutoGainMaxBoostDb);
	qsbAutoGain[2]->setValue(r.iAutoGainMaxCutDb);
	qsbAutoGain[3]->setValue(r.iAutoGainAttackMs);
	qsbAutoGain[4]->setValue(r.iAutoGainReleaseMs);
	qsbAutoGain[5]->setValue(r.iAutoGainGateDb);
	qsbAutoGain[6]->setValue(r.iAutoGainCeilingDb);

	for (int slot = 0; slot < AudioProfiles::Count; ++slot) {
		qlProfileShortcuts[slot].clear();
		for (const Shortcut &sc : r.qlShortcuts) {
			if (sc.iIndex == GlobalShortcutType::AudioProfile1 + slot) {
				qlProfileShortcuts[slot] = sc.qlButtons;
				break;
			}
		}
		qlProfileShortcutsLoaded[slot] = qlProfileShortcuts.at(slot);
		updateProfileShortcutButton(slot);
	}
}

void CustomisationConfig::save() const {
	s.bChatHistoryEnabled     = qgbChatHistory->isChecked();
	s.iChatHistoryMaxMessages = qsbChatHistoryMax->value();
	s.iChatHistoryRestoreCount = qsbChatHistoryRestore->value();
	s.bChatHistoryStoreImages = qcbChatHistoryImages->isChecked();
	s.qsChatHistoryDirectory  = qleChatHistoryDirectory->text().trimmed();
	s.iAutoGainTargetDb   = qsbAutoGain[0]->value();
	s.iAutoGainMaxBoostDb = qsbAutoGain[1]->value();
	s.iAutoGainMaxCutDb   = qsbAutoGain[2]->value();
	s.iAutoGainAttackMs   = qsbAutoGain[3]->value();
	s.iAutoGainReleaseMs  = qsbAutoGain[4]->value();
	s.iAutoGainGateDb     = qsbAutoGain[5]->value();
	s.iAutoGainCeilingDb  = qsbAutoGain[6]->value();
	s.bChatSendAsTyped             = qcbChatSendAsTyped->isChecked();
	s.bChatStripReceivedFormatting = qcbChatStripReceivedFormatting->isChecked();

	s.qslUserListColours = qslUserListColours;

	s.qslToolbarLayout.clear();
	for (int i = 0; i < qlwToolbarItems->count(); ++i) {
		s.qslToolbarLayout << qlwToolbarItems->item(i)->data(Qt::UserRole).toString();
	}
	for (int i = 0; i < qlwToolbarHidden->count(); ++i) {
		const QString id = qlwToolbarHidden->item(i)->data(Qt::UserRole).toString();
		if (id != QLatin1String("|")) {
			s.qslToolbarLayout << QLatin1Char('!') + id;
		}
	}

	// Runs after the Shortcuts page saved (pages are saved in order), so s.qlShortcuts is up to date here
	for (int slot = 0; slot < AudioProfiles::Count; ++slot) {
		const QList< QVariant > &buttons = qlProfileShortcuts.at(slot);
		if (buttons == qlProfileShortcutsLoaded.at(slot)) {
			continue;
		}
		qlProfileShortcutsLoaded[slot] = buttons;

		int pos = -1;
		for (int i = 0; i < s.qlShortcuts.size(); ++i) {
			if (s.qlShortcuts.at(i).iIndex == GlobalShortcutType::AudioProfile1 + slot) {
				pos = i;
				break;
			}
		}
		if (buttons.isEmpty()) {
			if (pos >= 0) {
				s.qlShortcuts.removeAt(pos);
			}
			continue;
		}
		Shortcut sc;
		sc.iIndex = GlobalShortcutType::AudioProfile1 + slot;
		if (pos >= 0) {
			sc = s.qlShortcuts.at(pos);
		}
		sc.qlButtons = buttons;
		if (pos >= 0) {
			s.qlShortcuts[pos] = sc;
		} else {
			s.qlShortcuts << sc;
		}
	}
}

static QListWidgetItem *makeToolbarItem(const QString &id) {
	const bool isSep = id == QLatin1String("|");
	QListWidgetItem *item = new QListWidgetItem(isSep ? QStringLiteral("|") : ToolbarLayout::label(id));
	item->setData(Qt::UserRole, id);
	if (isSep) {
		item->setToolTip(QCoreApplication::translate("CustomisationConfig", "Separator"));
	}
	// Same icon as the real button
	if (const char *actionName = ToolbarLayout::actionName(id)) {
		if (Global::get().mw) {
			if (const QAction *action = Global::get().mw->findChild< QAction * >(QLatin1String(actionName))) {
				item->setIcon(action->icon());
			}
		}
	}
	return item;
}

void CustomisationConfig::fillToolbarLists(const QStringList &layout) {
	qlwToolbarItems->clear();
	qlwToolbarHidden->clear();
	for (const QString &token : layout) {
		const bool hidden = token.startsWith(QLatin1Char('!'));
		const QString id  = hidden ? token.mid(1) : token;
		if (hidden && id == QLatin1String("|")) {
			continue;
		}
		(hidden ? qlwToolbarHidden : qlwToolbarItems)->addItem(makeToolbarItem(id));
	}
	keepOneHiddenSeparator();
}

QListWidget *CustomisationConfig::activeToolbarList() const {
	return qlwToolbarHidden->selectedItems().isEmpty() ? qlwToolbarItems : qlwToolbarHidden;
}

void CustomisationConfig::keepOneHiddenSeparator() {
	const QString sep = QLatin1String("|");
	int found         = 0;
	for (int i = 0; i < qlwToolbarHidden->count(); ++i) {
		if (qlwToolbarHidden->item(i)->data(Qt::UserRole).toString() == sep && ++found > 1) {
			delete qlwToolbarHidden->takeItem(i--);
		}
	}
	if (found == 0) {
		qlwToolbarHidden->addItem(makeToolbarItem(sep));
	}
}

void CustomisationConfig::moveToolbarRow(int delta) {
	QListWidget *list = activeToolbarList();
	const int row     = list->currentRow();
	const int target  = row + delta;
	if (row < 0 || target < 0 || target >= list->count()) {
		return;
	}
	list->insertItem(target, list->takeItem(row));
	list->setCurrentRow(target);
}

void CustomisationConfig::on_qpbToolbarLeft_clicked() {
	moveToolbarRow(-1);
}

void CustomisationConfig::on_qpbToolbarRight_clicked() {
	moveToolbarRow(1);
}

void CustomisationConfig::on_qpbToolbarHideShow_clicked() {
	QListWidget *from = activeToolbarList();
	QListWidget *to   = from == qlwToolbarItems ? qlwToolbarHidden : qlwToolbarItems;
	if (from->currentRow() < 0) {
		return;
	}
	to->addItem(from->takeItem(from->currentRow()));
	keepOneHiddenSeparator();
}

void CustomisationConfig::on_qpbToolbarAddSeparator_clicked() {
	const int row = qlwToolbarItems->currentRow() + 1;
	qlwToolbarItems->insertItem(row, makeToolbarItem(QLatin1String("|")));
	qlwToolbarItems->setCurrentRow(row);
}

void CustomisationConfig::on_qpbToolbarReset_clicked() {
	fillToolbarLists(ToolbarLayout::defaultLayout());
}

void CustomisationConfig::on_qpbChatHistoryBrowse_clicked() {
	const QString dir = QFileDialog::getExistingDirectory(this, tr("Choose save folder"),
														  qleChatHistoryDirectory->text());
	if (!dir.isEmpty()) {
		qleChatHistoryDirectory->setText(dir);
	}
}

void CustomisationConfig::on_qpbClearChatHistory_clicked() {
	// Takes effect immediately, it is not part of Apply/Cancel
	ChatHistory::clear();
}
