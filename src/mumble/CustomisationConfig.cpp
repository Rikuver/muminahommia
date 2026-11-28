// Personal customisation (muminahommia): settings page for features added in this fork.

#include "CustomisationConfig.h"

#include "ChatHistory.h"
#include "Global.h"
#include "MainWindow.h"
#include "Settings.h"
#include "ToolbarLayout.h"

#include <QtWidgets/QFileDialog>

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
	// A separator dropped into the hidden area is simply deleted
	connect(qlwToolbarHidden->model(), &QAbstractItemModel::rowsInserted, this, [this]() {
		QMetaObject::invokeMethod(this, [this]() { purgeHiddenSeparators(); }, Qt::QueuedConnection);
	});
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
}

void CustomisationConfig::save() const {
	s.bChatHistoryEnabled     = qgbChatHistory->isChecked();
	s.iChatHistoryMaxMessages = qsbChatHistoryMax->value();
	s.iChatHistoryRestoreCount = qsbChatHistoryRestore->value();
	s.bChatHistoryStoreImages = qcbChatHistoryImages->isChecked();
	s.qsChatHistoryDirectory  = qleChatHistoryDirectory->text().trimmed();
	s.bChatSendAsTyped             = qcbChatSendAsTyped->isChecked();
	s.bChatStripReceivedFormatting = qcbChatStripReceivedFormatting->isChecked();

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
}

static QListWidgetItem *makeToolbarItem(const QString &id) {
	const bool isSep = id == QLatin1String("|");
	QListWidgetItem *item =
		new QListWidgetItem(isSep ? QCoreApplication::translate("CustomisationConfig", "| Separator |")
								  : ToolbarLayout::label(id));
	item->setData(Qt::UserRole, id);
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
}

QListWidget *CustomisationConfig::activeToolbarList() const {
	return qlwToolbarHidden->selectedItems().isEmpty() ? qlwToolbarItems : qlwToolbarHidden;
}

void CustomisationConfig::purgeHiddenSeparators() {
	for (int i = qlwToolbarHidden->count() - 1; i >= 0; --i) {
		if (qlwToolbarHidden->item(i)->data(Qt::UserRole).toString() == QLatin1String("|")) {
			delete qlwToolbarHidden->takeItem(i);
		}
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
	purgeHiddenSeparators();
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
