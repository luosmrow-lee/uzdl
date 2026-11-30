/*
 * This file is part of uZDL
 * Copyright (C) 2007-2010  Cody Harris
 * Copyright (C) 2018-2019  Lcferrum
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
 
#include "ZDLSourcePortList.h"
#include "ZDLPaths.h"
#include "ZDLNameListable.h"
#include "ZDLConfigurationManager.h"
#include "ZDLNameInput.h"
#include "ZDLFileInfo.h"
#include "ZDLFinderDialog.h"
#include "ZDLFileInspector.h"
#include "ZDLRazeSetup.h"
#include "ZDLLaunchFiles.h"
#include "gph_ast.xpm"

#if defined(Q_OS_WIN)
	const QString src_filters = "Executables (*.exe);;All files (*.*)";
#elif defined(Q_OS_MACOS)
	const QString src_filters = "Applications (*.app);;All files (*)";
#else
	const QString src_filters = "All files (*)";
#endif

//Where the file dialogs start: the last folder used, or the sourceports
//folder while there is no last folder yet.
static QString SrcStartDir()
{
	QString dir=getSrcLastDir();
	if (dir.isEmpty()&&QDir(ZDLPaths::sourcePortsDir()).exists())
		dir=ZDLPaths::sourcePortsDir();
	return dir;
}

ZDLSourcePortList::ZDLSourcePortList(ZDLWidget *parent): ZDLListWidget(parent){
	QPushButton *btnWizardAdd = new QPushButton(this);
	btnWizardAdd->setIcon(QPixmap(glyph_asterisk));
	btnWizardAdd->setToolTip("Add and name item");
	buttonRow->insertWidget(0, btnWizardAdd);

	QPushButton *btnFind = new QPushButton("Find installed", this);
	btnFind->setToolTip("Look where source ports get installed or unpacked, and offer what is there");
	buttonRow->insertWidget(1, btnFind);

	QObject::connect(btnWizardAdd, SIGNAL(clicked()), this, SLOT(wizardAddButton()));
	QObject::connect(btnFind, SIGNAL(clicked()), this, SLOT(findInstalled()));

	pList->setContextMenuPolicy(Qt::CustomContextMenu);
	QObject::connect(pList, SIGNAL(customContextMenuRequested(QPoint)), this, SLOT(showMenu(QPoint)));
	pList->viewport()->installEventFilter(this);
}

//A port's tooltip: its file, and on Windows the version the executable says
//it is, read afresh as the tooltip comes up, so that a port that updated
//itself shows its new number. Not for every port as the list is filled:
//reading it opens the executable, which an antivirus checks the first time
//it is opened after each update of its own, and with a long list that made
//uZDL take seconds to start. Elsewhere the version may mean asking the
//package manager, which is no thing to wait on for a tooltip.
bool ZDLSourcePortList::eventFilter(QObject *watched, QEvent *event){
#if defined(Q_OS_WIN)
	if (watched == pList->viewport() && event->type() == QEvent::ToolTip){
		if (QListWidgetItem *item = pList->itemAt(static_cast<QHelpEvent*>(event)->pos())){
			QString resolved = ZDLPaths::resolve(((ZDLNameListable*)item)->getFile());
			QString version = ZDLAppInfo(resolved).GetVersion();
			item->setToolTip(QDir::toNativeSeparators(resolved) + (version.isEmpty() ? QString() : " (version " + version + ")"));
		}
	}
#endif
	return ZDLListWidget::eventFilter(watched, event);
}

void ZDLSourcePortList::findInstalled(){
	ZDLFinderDialog::run(this, true, false);
}

//Right click on a port: its version and what its executable says of itself.
void ZDLSourcePortList::showMenu(const QPoint &pos){
	QListWidgetItem *item = pList->itemAt(pos);
	if (!item)
		return;

	QString stored = ((ZDLNameListable*)item)->getFile();
	QMenu menu(this);
	QAction *info = menu.addAction("Details...");
	//For a Raze, the setup on demand: again after a no, or after the games
	//moved.
	QAction *raze = ZDLRazeSetup::isRaze(ZDLPaths::resolve(stored)) ? menu.addAction("Set up Raze for uZDL...") : NULL;
	QAction *picked = menu.exec(pList->viewport()->mapToGlobal(pos));
	if (picked == info)
		ZDLFileInspector::open(this, ZDLPaths::resolve(stored));
	else if (raze && picked == raze)
		ZDLRazeSetup::setUpNow(this, stored);
}

void ZDLSourcePortList::wizardAddButton(){
	ZDLAppInfo zdl_fi;
	ZDLNameInput diag(this, SrcStartDir(), &zdl_fi, false, true);
	diag.setWindowTitle("Add source port");
	diag.setFilter(src_filters);
	if (diag.exec()){
		saveSrcLastDir(ZDLPaths::resolve(diag.getFile()));
		ZDLNameListable *added=new ZDLNameListable(pList, 1001, diag.getFile(), diag.getName());
		added->setParams(diag.getParams());
		insert(added, -1);
		ZDLRazeSetup::setUpAdded(this, diag.getFile());
	}
}

void ZDLSourcePortList::newConfig(){
	pList->clear();
	ZDLConf *zconf = ZDLConfigurationManager::getActiveConfiguration();
	ZDLSection *section = zconf->getSection("zdl.ports");
	if (section){
		QVector<ZDLLine*> fileVctr;
		section->getRegex("^p[0-9]+f$", fileVctr);
		
		for(int i = 0; i < fileVctr.size(); i++){
			QString value = fileVctr[i]->getVariable();
			
			QString number = "^p";
			number.append(value.mid(1, value.length()-2));
			number.append("n$");
			
			QVector <ZDLLine*> nameVctr;
			section->getRegex(number, nameVctr);
			if (nameVctr.size() == 1){
				QString disName = nameVctr[0]->getValue();
				QString fileName = fileVctr[i]->getValue();
				ZDLNameListable *zList = new ZDLNameListable(pList, 1001, fileName, disName);

				QVector<ZDLLine*> paramVctr;
				section->getRegex(QString(number).replace("n$", "p$"), paramVctr);
				if (paramVctr.size() == 1)
					zList->setParams(paramVctr[0]->getValue());

				insert(zList, -1);
			}
		}
	}
}


void ZDLSourcePortList::rebuild(){
	ZDLConf *zconf = ZDLConfigurationManager::getActiveConfiguration();
	ZDLSection *section = zconf->getSection("zdl.ports");
	if (section){
		zconf->deleteSection("zdl.ports");
	}
	
	for(int i = 0; i < count(); i++){
		QListWidgetItem *itm = pList->item(i);
		ZDLNameListable* fitm = (ZDLNameListable*)itm;
		QString sid=QString("p%1n").arg(i);
		zconf->setValue("zdl.ports", sid, fitm->getName());
		sid[sid.size()-1]='f';
		zconf->setValue("zdl.ports", sid, fitm->getFile());
		if (!fitm->getParams().isEmpty()) {
			sid[sid.size()-1]='p';
			zconf->setValue("zdl.ports", sid, fitm->getParams());
		}
	}
}

void ZDLSourcePortList::newDrop(QStringList fileList){
	LOGDATAO() << "newDrop" << Qt::endl;	
	for (int i=0; i<fileList.size(); i++) {
		//Dropped and multi-added files take the dialog's default: relative when
		//inside the uZDL folder. Edit can turn that off per port.
		insert(new ZDLNameListable(pList, 1001, ZDLPaths::preferRelative(fileList[i]), ZDLAppInfo(fileList[i]).GetFileDescription()), -1);
		ZDLRazeSetup::setUpAdded(this, fileList[i]);
	}
}


void ZDLSourcePortList::addButton(){
	LOGDATAO() << "Adding new source ports" << Qt::endl;

	QStringList fileNames = QFileDialog::getOpenFileNames(this, "Add source ports", SrcStartDir(), src_filters);
	for(int i = 0; i < fileNames.size(); i++){
		LOGDATAO() << "Adding file " << fileNames[i] << Qt::endl;
		saveSrcLastDir(fileNames[i]);
		insert(new ZDLNameListable(pList, 1001, ZDLPaths::preferRelative(QFD_QT_SEP(fileNames[i])), ZDLAppInfo(fileNames[i]).GetFileDescription()), -1);
		ZDLRazeSetup::setUpAdded(this, QFD_QT_SEP(fileNames[i]));
	}
}

void ZDLSourcePortList::editButton(QListWidgetItem * item){
	if (item){
		ZDLNameListable *zitem = (ZDLNameListable*)item;
		ZDLAppInfo zdl_fi;
		ZDLNameInput diag(this, SrcStartDir(), &zdl_fi, false, true);
		diag.setWindowTitle("Edit source port");
		diag.setFilter(src_filters);
		diag.basedOff(zitem);
		if(diag.exec()){
			QString before = zitem->getName();
			saveSrcLastDir(ZDLPaths::resolve(diag.getFile()));
			zitem->setDisplayName(diag.getName());
			zitem->setFile(diag.getFile());
			zitem->setParams(diag.getParams());
			ZDLRazeSetup::setUpAdded(this, diag.getFile());
			//Picking the executable again names the port anew, its version
			//and all; what named it by the old name follows.
			ZDLLaunchFiles::renamed("port", before, diag.getName());
		}
	}
}
