/*
 * This file is part of uZDL
 * Copyright (C) 2026  luosmrow-lee
 *
 * uZDL is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <QDirIterator>
#include <QFileSystemWatcher>
#include <QDesktopServices>
#include <QStringDecoder>
#include <algorithm>
#include "ZDLPwadList.h"
#include "ZDLFileInspector.h"
#include "ZDLIdgamesTab.h"
#include "ZDLPaths.h"
#include "ZDLLaunchFiles.h"
#include "ZDLConfigurationManager.h"
#include "gph_fld.xpm"

//Scanned extensions: everything a source port will take as an added file,
//minus the IWAD-only ones, which belong in the IWAD list instead.
static const char *PWAD_EXTENSIONS[]={
	"*.wad", "*.pk3", "*.pk7", "*.pkz", "*.pke", "*.zip", "*.7z", "*.p7z",
	"*.deh", "*.bex", "*.cfg", "*.lmp", NULL
};

//Absolute path of the file a leaf stands for. Folder rows carry nothing, so
//the presence of this is what separates a file row from a folder row.
#define PWAD_PATH_ROLE (Qt::UserRole+1)
//Absolute path of the folder a folder row stands for, for what acts on the
//folder itself rather than the files found in it.
#define PWAD_FOLDER_ROLE (Qt::UserRole+2)

//Unpacking a download touches a directory many times in a row; wait for the
//dust to settle rather than rescanning on every one.
#define RESCAN_DELAY_MS 750

#define VIEW_FOLDERS 0
#define VIEW_NEWEST  1
#define VIEW_NAME    2

#define COL_NAME     0
#define COL_TITLE    1
#define COL_MODIFIED 2

//Rows given their title per pass, between which the window stays live.
#define TITLES_PER_TICK 20

//As much of a text file as its title is looked for in: the template's
//head, where some readmes run on into whole manuals.
#define TITLE_READ_BYTES (64*1024)

ZDLPwadList::ZDLPwadList(QWidget *parent): ZDLWidget(parent)
{
	LOGDATAO() << "New ZDLPwadList" << Qt::endl;

	QVBoxLayout *column=new QVBoxLayout(this);
	column->setSpacing(2);

	column->addWidget(new QLabel("PWADs", this));

	QHBoxLayout *filterRow=new QHBoxLayout();
	filter=new QLineEdit(this);
	filter->setPlaceholderText("Filter");
	filter->setClearButtonEnabled(true);
	filterRow->addWidget(filter, 1);

	viewBox=new QComboBox(this);
	viewBox->addItem("Folders");
	viewBox->addItem("Newest");
	viewBox->addItem("Name");
	viewBox->setToolTip("Folders groups by directory; Newest and Name list every file flat");
	filterRow->addWidget(viewBox);
	filterRow->setSpacing(2);
	column->addLayout(filterRow);

	tree=new QTreeWidget(this);
	tree->setColumnCount(3);
	tree->setHeaderLabels(QStringList()<<"Name"<<"Title"<<"Modified");
	tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
	tree->setUniformRowHeights(true);
	tree->setSortingEnabled(false);
	tree->header()->setStretchLastSection(false);
	tree->header()->setSectionResizeMode(COL_NAME, QHeaderView::Stretch);
	tree->header()->setSectionResizeMode(COL_TITLE, QHeaderView::Stretch);
	tree->header()->setSectionResizeMode(COL_MODIFIED, QHeaderView::ResizeToContents);
	//A tree of long relative paths would otherwise report a width hint wide
	//enough to shove the panes beside it off the window.
	tree->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
	tree->setMinimumHeight(80);
	tree->setContextMenuPolicy(Qt::CustomContextMenu);
	column->addWidget(tree);

	status=new QLabel(this);
	//A QLabel's minimum width is its whole text, so the scanned folder goes
	//in the tooltip and the label itself stays short.
	status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	column->addWidget(status);

	QHBoxLayout *buttonRow=new QHBoxLayout();

	QPushButton *btnFolder=new QPushButton(this);
	btnFolder->setIcon(QPixmap(glyph_folder));
	btnFolder->setToolTip("Choose the folder to scan for PWADs");

	QPushButton *btnRescan=new QPushButton("Rescan", this);
	btnRescan->setToolTip("Scan the folder again. Normally unnecessary: the folder is watched for changes.");

	QPushButton *btnAdd=new QPushButton("Add \342\206\222", this);
	btnAdd->setToolTip("Add the selected PWADs to the external file list. Selecting a folder adds everything under it.");

	buttonRow->addWidget(btnFolder);
	buttonRow->addWidget(btnRescan);
	buttonRow->addStretch();
	buttonRow->addWidget(btnAdd);
	buttonRow->setSpacing(0);
	column->addLayout(buttonRow);

	column->setContentsMargins(0,0,0,0);
	setContentsMargins(0,0,0,0);

	forwardToLaunch=true;

	watcher=new QFileSystemWatcher(this);

	rescanTimer=new QTimer(this);
	rescanTimer->setSingleShot(true);

	titleTimer=new QTimer(this);
	titleTimer->setSingleShot(true);
	titlesChanged=false;

	QObject::connect(btnFolder, SIGNAL(clicked()), this, SLOT(chooseFolder()));
	QObject::connect(btnRescan, SIGNAL(clicked()), this, SLOT(rescan()));
	QObject::connect(btnAdd, SIGNAL(clicked()), this, SLOT(addSelected()));
	QObject::connect(filter, SIGNAL(textChanged(QString)), this, SLOT(filterChanged(QString)));
	QObject::connect(viewBox, SIGNAL(currentIndexChanged(int)), this, SLOT(viewChanged(int)));
	QObject::connect(tree, SIGNAL(itemActivated(QTreeWidgetItem*,int)), this, SLOT(itemActivated(QTreeWidgetItem*,int)));
	QObject::connect(tree, SIGNAL(customContextMenuRequested(QPoint)), this, SLOT(showMenu(QPoint)));
	QObject::connect(watcher, SIGNAL(directoryChanged(QString)), this, SLOT(treeChanged(QString)));
	QObject::connect(rescanTimer, SIGNAL(timeout()), this, SLOT(rescanTimeout()));
	QObject::connect(titleTimer, SIGNAL(timeout()), this, SLOT(fillTitles()));
}

void ZDLPwadList::rebuild()
{
	ZDLConf *zconf=ZDLConfigurationManager::getActiveConfiguration();
	if (!zconf)
		return;

	if (root.isEmpty())
		zconf->deleteValue("zdl.general", "pwaddir");
	else
		//Inside the uZDL folder the PWAD folder is stored relative to it.
		zconf->setValue("zdl.general", "pwaddir", ZDLPaths::preferRelative(root));
}

void ZDLPwadList::newConfig()
{
	ZDLConf *zconf=ZDLConfigurationManager::getActiveConfiguration();
	if (!zconf)
		return;

	QString conf_root;
	if (zconf->hasValue("zdl.general", "pwaddir"))
		conf_root=ZDLPaths::resolve(zconf->getValue("zdl.general", "pwaddir"));

	//Rescanning is not free and newConfig runs on every refresh, so only walk
	//the tree again when the folder changed or nothing has been scanned yet.
	//Anything appearing on disc afterwards arrives through the watcher.
	if (conf_root==root&&(!found.isEmpty()||root.isEmpty()))
		return;

	root=conf_root;
	scan();
}

void ZDLPwadList::scan()
{
	found.clear();

	if (root.isEmpty()||!QDir(root).exists()) {
		build();
		return;
	}

	QDir root_dir(root);

	QStringList filters;
	for (int i=0; PWAD_EXTENSIONS[i]; i++)
		filters<<PWAD_EXTENSIONS[i];

	QDirIterator it(root, filters, QDir::Files|QDir::Readable, QDirIterator::Subdirectories);
	while (it.hasNext()) {
		it.next();
		Found entry;
		entry.path=it.filePath();
		entry.rel=root_dir.relativeFilePath(entry.path);
		entry.modified=it.fileInfo().lastModified();
		found<<entry;
	}

	watchTree();
	build();
}

//Watch every directory under the root, so a download unpacked into a brand
//new subfolder is noticed as well as one dropped into an existing one.
void ZDLPwadList::watchTree()
{
	if (!watcher->directories().isEmpty())
		watcher->removePaths(watcher->directories());

	if (root.isEmpty()||!QDir(root).exists())
		return;

	QStringList dirs;
	dirs<<root;

	QDirIterator it(root, QDir::Dirs|QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
	while (it.hasNext())
		dirs<<it.next();

	watcher->addPaths(dirs);
}

void ZDLPwadList::treeChanged(const QString &path)
{
	Q_UNUSED(path);
	rescanTimer->start(RESCAN_DELAY_MS);
}

void ZDLPwadList::rescanTimeout()
{
	LOGDATAO() << "PWAD folder changed, rescanning" << Qt::endl;
	scan();
}

void ZDLPwadList::build()
{
	tree->clear();
	pendingTitles.clear();
	textsIn.clear();
	releaseIn.clear();

	if (root.isEmpty()) {
		status->setText("No folder chosen");
		status->setToolTip(QString());
		return;
	}

	if (!QDir(root).exists()) {
		status->setText("Folder is missing");
		status->setToolTip(QDir::toNativeSeparators(root));
		return;
	}

	int mode=viewBox->currentIndex();

	QVector<int> order;
	order.reserve(found.size());
	for (int i=0; i<found.size(); i++)
		order<<i;

	const QVector<Found> &all=found;
	std::sort(order.begin(), order.end(), [&all, mode](int l, int r) {
		if (mode==VIEW_NEWEST&&all[l].modified!=all[r].modified)
			return all[l].modified>all[r].modified;
		return all[l].rel.compare(all[r].rel, Qt::CaseInsensitive)<0;
	});

	if (mode==VIEW_FOLDERS) {
		//Folder rows are made on demand and remembered, so each directory in
		//the relative path becomes one node however many files sit under it.
		QHash<QString, QTreeWidgetItem*> folders;

		foreach (int idx, order) {
			const Found &entry=all[idx];
			QStringList parts=entry.rel.split('/', Qt::SkipEmptyParts);
			if (parts.isEmpty())
				continue;

			QString file=parts.takeLast();

			QTreeWidgetItem *parent=NULL;
			QString sofar;
			foreach (const QString &part, parts) {
				sofar=sofar.isEmpty()?part:sofar+"/"+part;
				QTreeWidgetItem *node=folders.value(sofar, NULL);
				if (!node) {
					node=parent?new QTreeWidgetItem(parent):new QTreeWidgetItem(tree);
					node->setText(0, part);
					node->setData(0, PWAD_FOLDER_ROLE, QDir(root).filePath(sofar));
					folders.insert(sofar, node);
				}
				parent=node;
			}

			QTreeWidgetItem *leaf=parent?new QTreeWidgetItem(parent):new QTreeWidgetItem(tree);
			leaf->setText(COL_NAME, file);
			leaf->setText(COL_MODIFIED, entry.modified.toString("yyyy-MM-dd"));
			leaf->setData(COL_NAME, PWAD_PATH_ROLE, entry.path);
			leaf->setToolTip(COL_NAME, entry.path);
			pendingTitles<<leaf;
		}
	} else {
		foreach (int idx, order) {
			const Found &entry=all[idx];
			QTreeWidgetItem *leaf=new QTreeWidgetItem(tree);
			leaf->setText(COL_NAME, entry.rel);
			leaf->setText(COL_MODIFIED, entry.modified.toString("yyyy-MM-dd"));
			leaf->setData(COL_NAME, PWAD_PATH_ROLE, entry.path);
			leaf->setToolTip(COL_NAME, entry.path);
			pendingTitles<<leaf;
		}
	}

	//The titles found before go in straight away, so that changing the
	//view does not blank them; whether they still hold is seen to after.
	foreach (QTreeWidgetItem *leaf, pendingTitles) {
		QString title=fileTitles.value(leaf->data(COL_NAME, PWAD_PATH_ROLE).toString());
		leaf->setText(COL_TITLE, title);
		leaf->setToolTip(COL_TITLE, title);
	}
	titlesChanged=false;
	if (!pendingTitles.isEmpty())
		titleTimer->start(0);

	status->setText(QString("%1 files").arg(found.size()));
	status->setToolTip(QDir::toNativeSeparators(root));

	applyFilter();
}

//Titles are read after the list is up, a few files at a time, so that a
//library of hundreds holds up neither uZDL's start nor the list's showing.
//A filter typed meanwhile is applied again once they are all in, for it to
//find what they hold.
void ZDLPwadList::fillTitles()
{
	for (int n=0; n<TITLES_PER_TICK&&!pendingTitles.isEmpty(); n++) {
		QTreeWidgetItem *leaf=pendingTitles.takeFirst();
		QString path=leaf->data(COL_NAME, PWAD_PATH_ROLE).toString();
		QString title=titleFor(path);
		if (title.isEmpty())
			fileTitles.remove(path);
		else
			fileTitles.insert(path, title);
		if (leaf->text(COL_TITLE)!=title) {
			leaf->setText(COL_TITLE, title);
			leaf->setToolTip(COL_TITLE, title);
			titlesChanged=true;
		}
	}

	if (!pendingTitles.isEmpty()) {
		titleTimer->start(0);
		return;
	}
	if (titlesChanged&&!filter->text().trimmed().isEmpty())
		applyFilter();
	titlesChanged=false;
}

//The text file that comes with a PWAD gives it its title, as the upload
//template has it: the text file of the same name beside it, or in a
//folder an idgames install made, the release's own, named after its zip,
//which goes for the release's other files as well.
QString ZDLPwadList::titleFor(const QString &file)
{
	QFileInfo fi(file);
	QString dir=fi.absolutePath();

	if (!textsIn.contains(dir)) {
		QStringList texts=QDir(dir).entryList(QStringList()<<"*.txt", QDir::Files);
		textsIn.insert(dir, texts);

		QString release;
		QFile marker(QDir(dir).filePath(IDGAMES_INSTALL_MARKER));
		if (marker.open(QIODevice::ReadOnly|QIODevice::Text)) {
			QString wanted=QFileInfo(QString::fromUtf8(marker.readAll()).trimmed()).completeBaseName()+".txt";
			foreach (const QString &text, texts) {
				if (text.compare(wanted, Qt::CaseInsensitive)==0)
					release=text;
			}
		}
		releaseIn.insert(dir, release);
	}

	QString wanted=fi.completeBaseName()+".txt";
	QString txt=releaseIn.value(dir);
	foreach (const QString &text, textsIn.value(dir)) {
		if (text.compare(wanted, Qt::CaseInsensitive)==0)
			txt=text;
	}
	return txt.isEmpty()?QString():titleOf(QDir(dir).filePath(txt));
}

QString ZDLPwadList::titleOf(const QString &txt)
{
	QFileInfo fi(txt);
	QHash<QString, KeptTitle>::const_iterator kept=textTitles.constFind(txt);
	if (kept!=textTitles.constEnd()&&kept->size==fi.size()&&kept->modified==fi.lastModified())
		return kept->title;

	KeptTitle read;
	read.size=fi.size();
	read.modified=fi.lastModified();
	QFile file(txt);
	if (file.open(QIODevice::ReadOnly)) {
		//UTF-8 where it is that, which a text written lately often is, and
		//Latin-1 otherwise, as the archive's older texts are.
		QByteArray bytes=file.read(TITLE_READ_BYTES);
		QStringDecoder utf8(QStringDecoder::Utf8);
		QString text=utf8(bytes);
		if (utf8.hasError())
			text=QString::fromLatin1(bytes);
		QString searched;
		ZDLIdgamesTab::readTemplate(text, read.title, searched);
	}
	textTitles.insert(txt, read);
	return read.title;
}

void ZDLPwadList::viewChanged(int index)
{
	Q_UNUSED(index);
	build();
}

//Hides anything that does not match, and any folder left with nothing
//visible under it. Returns whether this row survived.
bool ZDLPwadList::filterItem(QTreeWidgetItem *item, const QString &needle)
{
	bool self=needle.isEmpty()||item->text(COL_NAME).contains(needle, Qt::CaseInsensitive)||item->text(COL_TITLE).contains(needle, Qt::CaseInsensitive);
	bool child=false;

	for (int i=0; i<item->childCount(); i++) {
		if (filterItem(item->child(i), needle))
			child=true;
	}

	//A folder whose own name matches keeps everything under it, which is how
	//typing an addon pack's name gets you the whole pack.
	if (self&&item->childCount()) {
		for (int i=0; i<item->childCount(); i++)
			item->child(i)->setHidden(false);
		child=true;
	}

	bool visible=self||child;
	item->setHidden(!visible);

	if (visible&&child&&!needle.isEmpty())
		item->setExpanded(true);

	return visible;
}

void ZDLPwadList::applyFilter()
{
	QString needle=filter->text().trimmed();

	for (int i=0; i<tree->topLevelItemCount(); i++)
		filterItem(tree->topLevelItem(i), needle);
}

void ZDLPwadList::filterChanged(const QString &text)
{
	Q_UNUSED(text);
	applyFilter();
}

void ZDLPwadList::chooseFolder()
{
	QString chosen=QFileDialog::getExistingDirectory(this, "Choose PWAD folder", root.isEmpty()?getWadLastDir():root, QFileDialog::ShowDirsOnly);

	if (chosen.isEmpty())
		return;

	root=QFD_QT_SEP(chosen);
	scan();
	rebuild();
}

void ZDLPwadList::rescan()
{
	scan();
}

//Gathers the files a row stands for: itself if it is a file, everything
//beneath it if it is a folder.
void ZDLPwadList::collectFiles(QTreeWidgetItem *item, QStringList &out)
{
	if (item->isHidden())
		return;

	QString path=item->data(0, PWAD_PATH_ROLE).toString();
	if (!path.isEmpty()) {
		if (!out.contains(path))
			out<<path;
		return;
	}

	for (int i=0; i<item->childCount(); i++)
		collectFiles(item->child(i), out);
}

QStringList ZDLPwadList::selectedFiles()
{
	QStringList files;

	foreach (QTreeWidgetItem *item, tree->selectedItems())
		collectFiles(item, files);

	return files;
}

//What the selected rows stand for on disk: a file row its file, a folder row
//the folder with all it holds, readmes and an install's marker included, and
//a row inside a selected folder nothing more.
QStringList ZDLPwadList::selectedPaths()
{
	QStringList paths;

	foreach (QTreeWidgetItem *item, tree->selectedItems()) {
		if (item->isHidden())
			continue;
		bool inside=false;
		for (QTreeWidgetItem *up=item->parent(); up&&!inside; up=up->parent())
			inside=up->isSelected();
		if (inside)
			continue;

		QString path=item->data(0, PWAD_PATH_ROLE).toString();
		if (path.isEmpty())
			path=item->data(0, PWAD_FOLDER_ROLE).toString();
		if (!path.isEmpty()&&!paths.contains(path))
			paths<<path;
	}

	return paths;
}

//"3 files", "2 folders" or "4 files and folders".
static QString Counted(const QStringList &paths)
{
	int folders=0;
	foreach (const QString &path, paths) {
		if (QFileInfo(path).isDir())
			folders++;
	}
	return QString("%1 %2").arg(paths.size()).arg(folders==0?"files":folders==paths.size()?"folders":"files and folders");
}

void ZDLPwadList::addSelected()
{
	QStringList files=selectedFiles();

	if (files.isEmpty()) {
		QMessageBox::information(this, ZDL_APP_NAME, "Select one or more PWADs, or a folder, to add.");
		return;
	}

	emit filesChosen(files);

	if (!forwardToLaunch)
		return;

	QList<ZDLFileEntry> entries;
	foreach (const QString &file, files)
		entries<<ZDLFileEntry(file, false);

	ZDLLaunchFiles::sendToLaunch(entries, false);
}

void ZDLPwadList::setForwardToLaunch(bool forward)
{
	forwardToLaunch=forward;
}

void ZDLPwadList::itemActivated(QTreeWidgetItem *item, int column)
{
	Q_UNUSED(column);

	if (!item)
		return;

	QString path=item->data(0, PWAD_PATH_ROLE).toString();
	if (path.isEmpty()) {
		//Double clicking a folder opens it rather than adding a dozen files
		//nobody asked for.
		item->setExpanded(!item->isExpanded());
		return;
	}

	emit filesChosen(QStringList()<<path);

	if (!forwardToLaunch)
		return;

	QList<ZDLFileEntry> entries;
	entries<<ZDLFileEntry(path, false);
	ZDLLaunchFiles::sendToLaunch(entries, false);
}

//Right click: what the Add button does, plus the housekeeping a library
//needs now and then. Everything acts on the selection, folders included,
//so a whole pack can be moved or thrown out at once. On empty space there
//is no menu: the selection may be out of view there, and a Delete would
//take what the user cannot see.
void ZDLPwadList::showMenu(const QPoint &pos)
{
	QTreeWidgetItem *item=tree->itemAt(pos);
	if (!item)
		return;
	if (!item->isSelected()) {
		tree->clearSelection();
		item->setSelected(true);
		tree->setCurrentItem(item);
	}

	QStringList files=selectedFiles();
	QStringList paths=selectedPaths();
	if (files.isEmpty()||paths.isEmpty())
		return;

	QMenu menu(this);
	QAction *add=menu.addAction(forwardToLaunch?"Add to external files":"Add to preset");
	QAction *info=menu.addAction("File information...");
	QAction *open=menu.addAction("Open containing folder");
	menu.addSeparator();
	QAction *move=menu.addAction("Move to folder...");
	QAction *remove=menu.addAction(paths.size()==1?QString("Delete"):QString("Delete %1").arg(Counted(paths)));

	QAction *picked=menu.exec(tree->viewport()->mapToGlobal(pos));
	if (!picked)
		return;

	if (picked==add)
		addSelected();
	else if (picked==info)
		ZDLFileInspector::open(this, files.first());
	else if (picked==open)
		QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(files.first()).absolutePath()));
	else if (picked==move)
		moveSelected();
	else if (picked==remove)
		deleteSelected();
}

//Moves the selected files and folders, a folder with all it holds, into a
//folder of the user's choosing, under the library's root or anywhere else.
//A name already taken there is left where it is and reported, never
//overwritten.
void ZDLPwadList::moveSelected()
{
	QStringList paths=selectedPaths();
	if (paths.isEmpty())
		return;

	QString dest=QFileDialog::getExistingDirectory(this, "Move to folder", root, QFileDialog::ShowDirsOnly);
	if (dest.isEmpty())
		return;
	dest=QFD_QT_SEP(dest);

	//A folder being watched can be held open, and these are about to go;
	//the rescan after watches what is left.
	if (!watcher->directories().isEmpty())
		watcher->removePaths(watcher->directories());

	QStringList failed;
	foreach (const QString &path, paths) {
		QFileInfo fi(path);
		QString target=QDir(dest).filePath(fi.fileName());
		if (QFileInfo(target)==fi)
			continue;
		//A folder is renamed into place, which does not reach another drive.
		bool moved=!QFileInfo::exists(target)&&(fi.isDir()?QDir().rename(path, target):QFile::rename(path, target));
		if (!moved)
			failed<<QDir::toNativeSeparators(path);
	}

	scan();

	if (!failed.isEmpty())
		QMessageBox::warning(this, ZDL_APP_NAME, "Not moved, the name being taken there already, the file in use, or a folder going to another drive:\n\n"+failed.join("\n"));
}

//Deletes the selected files and folders, a folder with all it holds, to the
//recycle bin where there is one and for good where there is not, after
//asking.
void ZDLPwadList::deleteSelected()
{
	QStringList paths=selectedPaths();
	if (paths.isEmpty())
		return;

	QString question;
	if (paths.size()==1) {
		QFileInfo fi(paths.first());
		question=QString(fi.isDir()
			?"Delete the folder %1 and everything in it? It goes to the recycle bin where there is one, and is gone for good where there is not."
			:"Delete %1? It goes to the recycle bin where there is one, and is gone for good where there is not.").arg(fi.fileName());
	} else {
		//Named, so that nothing goes unseen: a folder's files the filter
		//hides, or a row scrolled out of view. A long list only in part.
		QStringList names;
		for (int i=0; i<paths.size()&&i<10; i++)
			names<<QDir::toNativeSeparators(QDir(root).relativeFilePath(paths[i]))+(QFileInfo(paths[i]).isDir()?QString(" (the folder and everything in it)"):QString());
		if (paths.size()>10)
			names<<QString("and %1 more").arg(paths.size()-10);
		question=QString("Delete these %1? They go to the recycle bin where there is one, and are gone for good where there is not.\n\n%2").arg(Counted(paths), names.join("\n"));
	}
	if (QMessageBox::warning(this, ZDL_APP_NAME, question, QMessageBox::Yes|QMessageBox::No, QMessageBox::No)!=QMessageBox::Yes)
		return;

	if (!watcher->directories().isEmpty())
		watcher->removePaths(watcher->directories());

	QStringList failed;
	foreach (const QString &path, paths) {
		bool gone=QFile::moveToTrash(path)||(QFileInfo(path).isDir()?QDir(path).removeRecursively():QFile::remove(path));
		if (!gone)
			failed<<QDir::toNativeSeparators(path);
	}

	scan();

	if (!failed.isEmpty())
		QMessageBox::warning(this, ZDL_APP_NAME, "Could not delete:\n\n"+failed.join("\n"));
}
