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

#include "zdlcommon.h"
#include "ZDLPaths.h"
#include "ZDLIWadList.h"
#include "ZDLNameListable.h"
#include "ZDLConfigurationManager.h"
#include "ZDLNameInput.h"
#include "ZDLFileInfo.h"
#include "ZDLFinderDialog.h"
#include "ZDLFileInspector.h"
#include "ZDLLaunchFiles.h"
#include "gph_ast.xpm"

const QString iwad_filters =
	"IWAD files (*.wad" QFD_FILTER_DELIM "*.iwad" QFD_FILTER_DELIM "*.ipk3" QFD_FILTER_DELIM "*.ipk7);;"
	"Build engine games (*.grp" QFD_FILTER_DELIM "*.rff" QFD_FILTER_DELIM "*.dat" QFD_FILTER_DELIM "*.ssi" QFD_FILTER_DELIM "*.zip" QFD_FILTER_DELIM "*.ini" QFD_FILTER_DELIM "*.con" QFD_FILTER_DELIM "*.art);;"
	"All supported archives (*.zip" QFD_FILTER_DELIM "*.pk3" QFD_FILTER_DELIM "*.ipk3" QFD_FILTER_DELIM "*.7z" QFD_FILTER_DELIM "*.pk7" QFD_FILTER_DELIM "*.ipk7" QFD_FILTER_DELIM "*.p7z" QFD_FILTER_DELIM "*.pkz" QFD_FILTER_DELIM "*.pke);;"
	"Specialized archives (*.pk3" QFD_FILTER_DELIM "*.ipk3" QFD_FILTER_DELIM "*.pk7" QFD_FILTER_DELIM "*.ipk7" QFD_FILTER_DELIM "*.p7z" QFD_FILTER_DELIM "*.pkz" QFD_FILTER_DELIM "*.pke);;"
	"All files (" QFD_FILTER_ALL ")";

//Where the file dialogs start: the usual IWAD folder when one is known,
//or the iwads folder beside uZDL while there is none yet.
static QString IwadStartDir(bool dwd_first)
{
	QString dir=getWadLastDir(NULL, dwd_first);
	if (dir.isEmpty()&&QDir(ZDLPaths::iwadsDir()).exists())
		dir=ZDLPaths::iwadsDir();
	return dir;
}

ZDLIWadList::ZDLIWadList(ZDLWidget *parent): ZDLListWidget(parent){
	QPushButton *btnWizardAdd = new QPushButton(this);
	btnWizardAdd->setIcon(QPixmap(glyph_asterisk));
	btnWizardAdd->setToolTip("Add and name item");
	buttonRow->insertWidget(0, btnWizardAdd);

	QPushButton *btnFind = new QPushButton("Find installed", this);
	btnFind->setToolTip("Look where Steam, GOG, the Bethesda launcher and the ports themselves keep IWADs, and offer what is there");
	buttonRow->insertWidget(1, btnFind);

	QObject::connect(btnWizardAdd, SIGNAL(clicked()), this, SLOT(wizardAddButton()));
	QObject::connect(btnFind, SIGNAL(clicked()), this, SLOT(findInstalled()));

	pList->setContextMenuPolicy(Qt::CustomContextMenu);
	QObject::connect(pList, SIGNAL(customContextMenuRequested(QPoint)), this, SLOT(showMenu(QPoint)));
}

void ZDLIWadList::findInstalled(){
	ZDLFinderDialog::run(this, false, true);
}

//Right click on an IWAD: what it is and which release.
void ZDLIWadList::showMenu(const QPoint &pos){
	QListWidgetItem *item = pList->itemAt(pos);
	if (!item)
		return;

	QMenu menu(this);
	QAction *info = menu.addAction("File information...");
	if (menu.exec(pList->viewport()->mapToGlobal(pos)) == info)
		ZDLFileInspector::open(this, ZDLPaths::resolve(((ZDLNameListable*)item)->getFile()));
}

void ZDLIWadList::wizardAddButton(){
	ZDLIwadInfo zdl_fi;
	ZDLNameInput diag(this, IwadStartDir(true), &zdl_fi, true, false);
	diag.setWindowTitle("Add IWAD");
	diag.setFilter(iwad_filters);
	if (diag.exec()){
		saveWadLastDir(ZDLPaths::resolve(diag.getFile()));
		insert(new ZDLNameListable(pList, 1001, diag.getFile(), diag.getName()), -1);
	}
}

void ZDLIWadList::newConfig(){
	pList->clear();
	ZDLConf *zconf = ZDLConfigurationManager::getActiveConfiguration();
	ZDLSection *section = zconf->getSection("zdl.iwads");
	if (section){
		QVector<ZDLLine*> fileVctr;
		section->getRegex("^i[0-9]+f$", fileVctr);
		
		for(int i = 0; i < fileVctr.size(); i++){
			QString value = fileVctr[i]->getVariable();
			
			QString number = "^i";
			number.append(value.mid(1, value.length()-2));
			number.append("n$");
			
			QVector<ZDLLine*> nameVctr;
			section->getRegex(number, nameVctr);
			if (nameVctr.size() == 1){
				QString disName = nameVctr[0]->getValue();
				QString fileName = fileVctr[i]->getValue();
				ZDLNameListable *zList = new ZDLNameListable(pList, 1001, fileName, disName);
				insert(zList, -1);
			}
		}
	}
}


void ZDLIWadList::rebuild(){
	ZDLConf *zconf = ZDLConfigurationManager::getActiveConfiguration();
	ZDLSection *section = zconf->getSection("zdl.iwads");
	if (section){
		zconf->deleteSection("zdl.iwads");
	}
	
	for(int i = 0; i < count(); i++){
		QListWidgetItem *itm = pList->item(i);
		ZDLNameListable* fitm = (ZDLNameListable*)itm;
		
		zconf->setValue("zdl.iwads", QString("i").append(QString::number(i)).append("n"), fitm->getName());
		zconf->setValue("zdl.iwads", QString("i").append(QString::number(i)).append("f"), fitm->getFile());
	}
	
}

void ZDLIWadList::newDrop(QStringList fileList){
	LOGDATAO() << "newDrop" << Qt::endl;	
	for (int i=0; i<fileList.size(); i++)
		insert(new ZDLNameListable(pList, 1001, ZDLPaths::preferRelative(fileList[i]), ZDLIwadInfo(fileList[i]).GetFileDescription()), -1);
}

void ZDLIWadList::addButton(){
	LOGDATAO() << "Adding new IWADs" << Qt::endl;

	QStringList fileNames = QFileDialog::getOpenFileNames(this, "Add IWADs", IwadStartDir(false), iwad_filters);
	for(int i = 0; i < fileNames.size(); i++){
		LOGDATAO() << "Adding file " << fileNames[i] << Qt::endl;
		saveWadLastDir(fileNames[i]);
		insert(new ZDLNameListable(pList, 1001, ZDLPaths::preferRelative(QFD_QT_SEP(fileNames[i])), ZDLIwadInfo(fileNames[i]).GetFileDescription()), -1);
	}
}

void ZDLIWadList::editButton(QListWidgetItem * item){
	if (item){
		ZDLNameListable *zitem = (ZDLNameListable*)item;
		ZDLIwadInfo zdl_fi;
		ZDLNameInput diag(this, IwadStartDir(true), &zdl_fi, true, false);
		diag.setWindowTitle("Edit IWAD");
		diag.setFilter(iwad_filters);
		diag.basedOff(zitem);
		if(diag.exec()){
			QString before = zitem->getName();
			saveWadLastDir(ZDLPaths::resolve(diag.getFile()));
			zitem->setDisplayName(diag.getName());
			zitem->setFile(diag.getFile());
			ZDLLaunchFiles::renamed("iwad", before, diag.getName());
		}
	}
}

