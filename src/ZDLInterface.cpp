/*
 * This file is part of uZDL
 * Copyright (C) 2007-2011  Cody Harris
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

#include <QtWidgets>
#include <QApplication>
#include <QProcessEnvironment>
#include <QMainWindow>
#include "ZDLConfigurationManager.h"
#include "ZDLAboutDialog.h"
#include "ZDLFileInspector.h"
#include "ZDLLaunchFiles.h"

#include "ZDLMultiPane.h"
#include "ZDLInterface.h"
#include "ZDLMainWindow.h"
#include "ZDLFilePane.h"
#include "ZDLPwadList.h"
#include "ZDLPresetList.h"
#include "ZDLSettingsPane.h"
#include "ZDLQSplitter.h"

#include "gph_dnt.xpm"
#include "gph_upt.xpm"

extern ZDLMainWindow *mw;
extern QApplication *qapp;

ZDLInterface::ZDLInterface(QWidget *parent):ZDLWidget(parent){
	LOGDATAO() << "New ZDLInterface" << Qt::endl;
	ZDLConfigurationManager::setInterface(this);

	box = new QVBoxLayout(this);


	topSplit = NULL;
	QLayout *tpane = getTopPane();
	QLayout *bpane = getBottomPane();

	mpane = NULL;
	setContentsMargins(4,4,4,4);
	layout()->setContentsMargins(0,0,0,0);

	box->addLayout(tpane);
	box->addLayout(bpane);
	box->setSpacing(2);

	//A QSplitter distributes by sizeHint, and a file list's hint grows with
	//the longest path it holds, which hands nearly everything to the external
	//file list and squeezes the settings pane down to nothing. Its own width
	//is meaningless until the first layout pass, so the split is applied from
	//a zero timer once the widget has been laid out.
	QTimer::singleShot(0, this, SLOT(balanceTopPane()));

	LOGDATAO() << "Done creating interface" << Qt::endl;
}

QLayout *ZDLInterface::getTopPane(){
	QHBoxLayout *box = new QHBoxLayout();

	ZDLQSplitter *split = new ZDLQSplitter(this);
	split->setSizePolicy( QSizePolicy( QSizePolicy::MinimumExpanding, QSizePolicy::MinimumExpanding ));
	QSplitter *rsplit = split->getSplit();


	//The library and the presets are both pickers and neither needs much
	//height, so they share one column rather than taking two. That leaves
	//three columns across instead of four.
	leftStack = new QSplitter(Qt::Vertical, rsplit);

	ZDLPwadList *ppane = new ZDLPwadList(leftStack);
	ZDLPresetList *xpane = new ZDLPresetList(leftStack);
	ZDLFilePane *fpane = new ZDLFilePane(rsplit);
	ZDLSettingsPane *spane = new ZDLSettingsPane(rsplit);

	leftStack->addWidget(ppane);
	leftStack->addWidget(xpane);
	leftStack->setStretchFactor(0, 3);
	leftStack->setStretchFactor(1, 2);

	//addChild does the layout and the configuration wiring together, and
	//these two are laid out by leftStack now. They still have to sit in the
	//widget tree that carries newConfig and rebuild around, so say so.
	ppane->setZParent(split);
	xpane->setZParent(split);

	split->addChild(fpane);
	split->addChild(spane);

	//A QSplitter lays its children out by sizeHint, and a file list's hint
	//grows with the longest path in it, which would hand almost everything to
	//the external file list and push the settings pane off screen. Give the
	//panes a small floor and state the split explicitly instead.
	ppane->setMinimumWidth(90);
	xpane->setMinimumWidth(80);
	leftStack->setMinimumWidth(90);
	fpane->setMinimumWidth(120);
	spane->setMinimumWidth(180);

	//The stacked pickers are for choosing; the external file list and the
	//settings pane are where the work happens, so they take the extra width.
	rsplit->setStretchFactor(0, 2);
	rsplit->setStretchFactor(1, 3);
	rsplit->setStretchFactor(2, 3);

	topSplit = rsplit;
	box->setSpacing(2);
	box->addWidget(rsplit);
	return box;
}

QLayout *ZDLInterface::getBottomPane(){
	QVBoxLayout *box = new QVBoxLayout();
	QVBoxLayout *box_inside_box = new QVBoxLayout();
	QLabel *ecla = new QLabel("Extra command line arguments",this);
	ecla->setSizePolicy( QSizePolicy( QSizePolicy::Minimum, QSizePolicy::Fixed));
	extraArgs = new QLineEdit(this);
	QLayout *pan = getButtonPane();
	layout()->setContentsMargins(0,0,0,0);
	setContentsMargins(0,0,0,0);
	box_inside_box->addWidget(ecla);
	box_inside_box->addWidget(extraArgs);
	box_inside_box->setSpacing(2);
	box->addLayout(box_inside_box);
	box->addLayout(pan);
	box->setSpacing(4);
	return box;
}

void ZDLInterface::balanceTopPane(){
	if (!topSplit)
		return;

	//Same problem vertically: the tree's height hint swallows the column and
	//leaves the presets a sliver, so state the split unless one was stored.
	if (leftStack&&!restoreSplitterSizes("splitleft", leftStack)) {
		int height=leftStack->height();
		if (height>200) {
			QList<int> stack;
			stack<<height*60/100<<height*40/100;
			leftStack->setSizes(stack);
		}
	}

	//Whatever the panes were dragged to last time wins over the default. A
	//layout stored by the four column build has the wrong number of entries
	//and is ignored, so this falls through to the new default once.
	if (restoreSplitterSizes("splitlaunch", topSplit))
		return;

	int width=topSplit->width();
	if (width<200)
		return;

	//Pickers, external files, settings.
	QList<int> sizes;
	sizes<<width*26/100<<width*36/100<<width*38/100;
	topSplit->setSizes(sizes);
}

void ZDLInterface::exitzdl(){
	LOGDATAO() << "Closing ZDL" << Qt::endl;
	mw->close();
}

void ZDLInterface::importCurrentConfig(){
	LOGDATAO() << "Asking if they'd really like to import" << Qt::endl;
	QString text("Are you sure you'd like to <b>replace</b> the current <b>global</b> configurationw with the one currently loaded?");
	QMessageBox::StandardButton btnrc = QMessageBox::warning(this, ZDL_APP_NAME, text, QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
	if(btnrc != QMessageBox::Yes){
		LOGDATAO() << "They said no, bailing" << Qt::endl;
		return;
	}
	ZDLConfiguration *conf = ZDLConfigurationManager::getConfiguration();
	ZDLConf *zconf = ZDLConfigurationManager::getActiveConfiguration();
	QString userConfPath = conf->getPath(ZDLConfiguration::CONF_USER);
	QFileInfo userConf(userConfPath);
	if(!userConf.exists()){
		LOGDATAO() << "File " << userConfPath << " doesn't exist" << Qt::endl;
		QDir dir = userConf.dir();
		if(!dir.exists()){
			LOGDATAO() << "Nor does it's path" << Qt::endl;
			if(!dir.mkpath(dir.absolutePath())){
				LOGDATAO() << "Couldn't create the path, bailing" << Qt::endl;
				QMessageBox::critical(this, ZDL_APP_NAME, QString("Unable to create the directories for a global user configuration at ")+dir.absolutePath());
				return;
			}
		}
	}
	LOGDATAO() << "Triggering write" << Qt::endl;
	mw->writeConfig();
	if(zconf->writeINI(userConfPath) != 0){
		LOGDATAO() << "Couldn't write to configuration file " << userConfPath << Qt::endl;
		QMessageBox::critical(this, ZDL_APP_NAME, QString("Unable to write the configuration file at ")+userConfPath);
		return;
	}
	ZDLConfigurationManager::setConfigFileName(userConfPath);
	LOGDATAO() << "Triggering read" << Qt::endl;
	mw->startRead();
}

QLayout *ZDLInterface::getButtonPane(){
	QHBoxLayout *box = new QHBoxLayout();

	QPushButton *btnExit = new QPushButton("Exit", this);
	btnZDL = new QPushButton(ZDL_APP_NAME, this);
	btnEpr = new QPushButton(this);
	btnLaunch = new QPushButton("Launch", this);

	QMenu *context = new QMenu(btnZDL);
	QMenu *actions = new QMenu("Actions",context);

	QAction *showCommandline = actions->addAction("Show command line");
	QAction *clearAllPWadsAction = actions->addAction("Clear external file list");
	QAction *clearAllFieldsAction = actions->addAction("Clear all fields");
	clearAllFieldsAction->setShortcut(QKeySequence::New);
	QAction *clearEverythingAction = actions->addAction("Clear everything");
	actions->addSeparator();
#if !defined(NO_IMPORT)
	QAction *actImportCurrentConfig = actions->addAction("Import current config");
#endif
	QAction *clearCurrentGlobalConfig = actions->addAction("Clear current global config");
	clearCurrentGlobalConfig->setEnabled(false);	

	//QAction *newDMFlagger = actions->addAction("New DMFlag picker");

	context->addMenu(actions);
	context->addSeparator();
	QAction *loadZdlFileAction = context->addAction("Load .zdl");
	loadZdlFileAction->setShortcut(QKeySequence::Open);
	QAction *saveZdlFileAction = context->addAction("Save .zdl");
	saveZdlFileAction->setShortcut(QKeySequence::Save);
	context->addSeparator();
	QAction *loadAction = context->addAction("Load .ini");
	QAction *saveAction = context->addAction("Save .ini");
	portableAction = context->addAction("Portable mode");
	portableAction->setCheckable(true);
	ZDLConfiguration *conf = ZDLConfigurationManager::getConfiguration();
	portableAction->setChecked(conf && conf->isPortable());
	portableAction->setToolTip("Keep the configuration in uzdl_portable.ini beside uZDL, so that the folder can be moved or copied whole");
	context->addSeparator();
	QAction *inspectAction = context->addAction("File information...");
	inspectAction->setToolTip("What a WAD, archive, patch, demo or source port is and holds");
	context->addSeparator();
	QAction *aboutAction = context->addAction("About");
	aboutAction->setShortcut(QKeySequence::HelpContents);

	connect(loadAction, SIGNAL(triggered()), this, SLOT(loadConfigFile()));
	connect(saveAction, SIGNAL(triggered()), this, SLOT(saveConfigFile()));
	connect(loadZdlFileAction, SIGNAL(triggered()), this, SLOT(loadZdlFile()));
	connect(saveZdlFileAction, SIGNAL(triggered()), this, SLOT(saveZdlFile()));
	//triggered rather than toggled: putting the tick back after a refusal
	//must not come round here again.
	connect(portableAction, SIGNAL(triggered(bool)), this, SLOT(togglePortable(bool)));
	connect(aboutAction, SIGNAL(triggered()), this, SLOT(aboutClick()));
#if !defined(NO_IMPORT)
	connect(actImportCurrentConfig, SIGNAL(triggered()), this, SLOT(importCurrentConfig()));
#endif

	connect(clearAllPWadsAction, SIGNAL(triggered()), this, SLOT(clearAllPWads()));
	connect(clearAllFieldsAction, SIGNAL(triggered()), this, SLOT(clearAllFields()));
	connect(clearEverythingAction, SIGNAL(triggered()), this, SLOT(clearEverything()));

	connect(showCommandline, SIGNAL(triggered()),this,SLOT(showCommandline()));
	connect(inspectAction, SIGNAL(triggered()),this,SLOT(inspectFile()));
	//connect(newDMFlagger, SIGNAL(triggered()),this,SLOT(showNewDMFlagger()));
	connect(btnExit, SIGNAL(clicked()), this, SLOT(exitzdl()));

	btnZDL->setMenu(context);

	int minBtnWidth = 50;

	btnExit->setMinimumWidth(minBtnWidth-15);
	btnZDL->setMinimumWidth(minBtnWidth-15);
	btnEpr->setMinimumWidth(20);
	btnLaunch->setMinimumWidth(minBtnWidth);
	
	btnExit->setMinimumHeight(26);
	btnZDL->setMinimumHeight(26);
	btnLaunch->setMinimumHeight(26);
	//26 is a cherry-picked value for Win32 system font
	//On other OSes we can have fonts with greater sizes so text buttons will be taller than 26 but glyph button will remain the same
	//To accomodate this, we set minimum height for glyph button dynamically
	btnEpr->setMinimumHeight(btnLaunch->sizeHint().height());

	connect(btnLaunch, SIGNAL( clicked() ), this, SLOT(launch()));

	setContentsMargins(0,0,0,0);
	layout()->setContentsMargins(0,0,0,0);
	box->addWidget(btnExit, 1);
	box->addWidget(btnZDL, 1);
	box->addStretch(2);
	box->addWidget(btnEpr, 1);
	box->addWidget(btnLaunch, 1);
	box->setSpacing(4);
	connect(btnEpr, SIGNAL(clicked()), this, SLOT(mclick()));
	return box;
}

void ZDLInterface::clearAllPWads(){
	LOGDATAO() << "Clearing all PWads" << Qt::endl;
	mw->writeConfig();
	ZDLConf *zconf = ZDLConfigurationManager::getActiveConfiguration();
	ZDLSection *section = zconf->getSection("zdl.save");
	if (section){
		QVector <ZDLLine*> vctr;
		section->getRegex("^file[0-9]+d?$", vctr);
		for(int i = 0; i < vctr.size(); i++){
			zconf->deleteValue("zdl.save", vctr[i]->getVariable());
		}
	}
	mw->startRead();
}

void ZDLInterface::clearEverything(){
	LOGDATAO() << "Clearing everything question" << Qt::endl;
	QString text("Warning!\n\nIf you proceed, you will lose <b>EVERYTHING</b>!\n All IWAD, PWAD, and source port settings will be wiped.\n\nWould you like to continue?");
	QMessageBox::StandardButton btnrc = QMessageBox::warning(this, ZDL_APP_NAME, text, QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
	if(btnrc != QMessageBox::Yes){
		return;
	}
	LOGDATAO() << "They said yes, clearing..." << Qt::endl;
	ZDLConf *zconf = ZDLConfigurationManager::getActiveConfiguration();
	ZDLConfigurationManager::setActiveConfiguration(new ZDLConf());
	delete zconf;
	LOGDATAO() << "Clearing done" << Qt::endl;
	mw->startRead();

}

void ZDLInterface::clearAllFields(){
	LOGDATAO() << "Clearing all of zdl.save" << Qt::endl;
	mw->writeConfig();
	ZDLConf *zconf = ZDLConfigurationManager::getActiveConfiguration();
	zconf->deleteSectionByName("zdl.save");
	mw->startRead();
	LOGDATAO() << "Complete" << Qt::endl;
}

void ZDLInterface::launch(){
	LOGDATAO() << "Launching" << Qt::endl;
	mw->launch();
}

void ZDLInterface::inspectFile(){
	ZDLFileInspector::open(this);
}

void ZDLInterface::buttonPaneNewConfig(){
	ZDLConf *zconf = ZDLConfigurationManager::getActiveConfiguration();
	ZDLSection *section = zconf->getSection("zdl.save");
	if (section){
		QVector<ZDLLine*> vctr;
		section->getRegex("^dlgmode$", vctr);
		for(int i = 0; i < vctr.size(); i++){
			if (vctr[i]->getValue().compare("open",Qt::CaseInsensitive) == 0){
				btnEpr->setIcon(QPixmap(glyph_up_trg));
			}else{
				btnEpr->setIcon(QPixmap(glyph_down_trg));
			}
		}
		if (vctr.size() < 1){
			btnEpr->setIcon(QPixmap(glyph_down_trg));
		}
	}else{
		btnEpr->setIcon(QPixmap(glyph_down_trg));
	}

}

void ZDLInterface::mclick(){
	writeConfig();
	ZDLConf *zconf = ZDLConfigurationManager::getActiveConfiguration();
	int stat;
	if(zconf->hasValue("zdl.save","dlgmode")){
		QString txt = zconf->getValue("zdl.save","dlgmode",&stat);
		if(txt == "closed"){
			btnEpr->setIcon(QPixmap(glyph_up_trg));
			zconf->setValue("zdl.save", "dlgmode", "open");
		}else{
			zconf->setValue("zdl.save", "dlgmode", "closed");
			btnEpr->setIcon(QPixmap(glyph_down_trg));
		}
	}else{
		btnEpr->setIcon(QPixmap(glyph_up_trg));
		zconf->setValue("zdl.save", "dlgmode", "open");
	}
	startRead();
}

void ZDLInterface::sendSignals(){
	rebuild();
	emit buildParent(this);
	emit buildChildren(this);
}

void ZDLInterface::saveConfigFile(){
	LOGDATAO() << "Saving config file" << Qt::endl;
	//Every tab, the Build Engine and uZDL settings tabs too: the read
	//after the save puts back on show only what was written.
	mw->writeConfig();
	ZDLConf *zconf = ZDLConfigurationManager::getActiveConfiguration();
	QString filters =
		"INI files (*.ini);;"
		"All files (" QFD_FILTER_ALL ")";

	QString lastDir = getIniLastDir(zconf);
	QString fileName = QFileDialog::getSaveFileName(this, "Save configuration", lastDir, filters);

	if(!fileName.isNull() && !fileName.isEmpty()){
		QFileInfo fi(fileName);
		if(!fi.fileName().contains(".")){
			fileName += ".ini";
		}
		ZDLConfigurationManager::setConfigFileName(fileName);
		saveIniLastDir(fileName, zconf);
		zconf->writeINI(fileName);
		mw->startRead();
	}

}

//Portable mode switched from the menu: the configuration moves between
//uzdl_portable.ini beside uZDL and the per-user file, and is written from
//then on to where it moved. Turning it on leaves the per-user file as it
//was; turning it off replaces the per-user file with the configuration as
//it stands, which is the one the user has been working in.
void ZDLInterface::togglePortable(bool on){
	ZDLConfiguration *conf = ZDLConfigurationManager::getConfiguration();
	if (!conf || on == conf->isPortable()){
		portableAction->setChecked(conf && conf->isPortable());
		return;
	}

	QString portablePath = QDir::toNativeSeparators(ZDLConfiguration::portableConfigPath());
	QString userPath = QDir::toNativeSeparators(ZDLConfiguration::userConfigPath());
	QString text = on
		? QString("Turn portable mode on?\n\nThe configuration is written to\n%1\nand kept there from now on. The per-user file at\n%2\nis left as it is.").arg(portablePath, userPath)
		: QString("Turn portable mode off?\n\nThe configuration is written to the per-user file\n%1\nreplacing what is there, and\n%2\nis moved to the recycle bin, or removed where there is none.").arg(userPath, portablePath);
	if (QMessageBox::question(this, ZDL_APP_NAME, text, QMessageBox::Yes|QMessageBox::No, QMessageBox::Yes) != QMessageBox::Yes){
		portableAction->setChecked(!on);
		return;
	}

	//Everything the panes hold goes into the configuration first, as for
	//Save .ini.
	mw->writeConfig();
	ZDLConf *zconf = ZDLConfigurationManager::getActiveConfiguration();
	QString target = on ? ZDLConfiguration::portableConfigPath() : ZDLConfiguration::userConfigPath();
	QDir().mkpath(QFileInfo(target).absolutePath());
	if (zconf->writeINI(target) != 0){
		QMessageBox::warning(this, ZDL_APP_NAME, QString("The configuration could not be written to\n%1").arg(QDir::toNativeSeparators(target))
			+ (on ? "\n\nPortable mode needs a folder uZDL can write to; one under Program Files will not do." : ""));
		portableAction->setChecked(!on);
		return;
	}

	if (!on){
		QString portable = ZDLConfiguration::portableConfigPath();
		if (!QFile::moveToTrash(portable) && !QFile::remove(portable)){
			QMessageBox::warning(this, ZDL_APP_NAME, "uzdl_portable.ini could not be removed, so portable mode stays on. The per-user file holds a copy of the configuration now.");
			portableAction->setChecked(true);
			return;
		}
	}

	ZDLConfigurationManager::setConfigFileName(target);
	conf->setPortable(on);
	//Ticked here too, for a switch made from the uZDL settings tab.
	portableAction->setChecked(on);
	mw->startRead();
}

void ZDLInterface::loadConfigFile(){
	LOGDATAO() << "Loading config file" << Qt::endl;
	ZDLConf *zconf = ZDLConfigurationManager::getActiveConfiguration();
	QString filters =
		"INI files (*.ini);;"
		"All files (" QFD_FILTER_ALL ")";

	QString lastDir = getIniLastDir(zconf);
	QString fileName = QFileDialog::getOpenFileName(this, "Load configuration", lastDir, filters);
	if(!fileName.isNull() && !fileName.isEmpty()){
		QFileInfo fi(fileName);
				if(!fi.fileName().contains(".")){
						fileName += ".ini";
				}
		ZDLConf* tconf = new ZDLConf();
		ZDLConfigurationManager::setConfigFileName(fileName);
		tconf->readINI(fileName);
		//Into the configuration just loaded, which is the one written out
		//from now on; the old one was being written to after its delete.
		saveIniLastDir(fileName, tconf);
		ZDLConfigurationManager::setActiveConfiguration(tconf);
		delete zconf;

		mw->startRead();
	}

}

void ZDLInterface::loadZdlFile(){
	LOGDATAO() << "Loading ZDL file" << Qt::endl;
	QString filters =
		"ZDL files (*.zdl);;"
		"All files (" QFD_FILTER_ALL ")";

	QString fileName = QFileDialog::getOpenFileName(this, "Load ZDL", getZdlLastDir(), filters);
	if(!fileName.isNull() && !fileName.isEmpty()){
		//Into the tab it was made for: a .zdl naming a Build port goes to
		//the Build Engine tab, which is brought up to show it. What every
		//tab holds is written first, since all of them are read back after,
		//and only the one the file goes to is replaced.
		mw->writeConfig();
		ZDLConf *current = ZDLConfigurationManager::getActiveConfiguration();
		ZDLConf *newConf = new ZDLConf();
		newConf->readINI(fileName);
		QString target = ZDLLaunchFiles::loadZdl(current, newConf);
		saveZdlLastDir(fileName);
		delete newConf;
		mw->startRead();
		if (!target.isEmpty())
			mw->showLaunchTab(target);
	}
}

void ZDLInterface::saveZdlFile(){
	LOGDATAO() << "Saving ZDL File" << Qt::endl;
	sendSignals();
	QString filters =
		"ZDL files (*.zdl);;"
		"All files (" QFD_FILTER_ALL ")";

	QString fileName = QFileDialog::getSaveFileName(this, "Save ZDL", getZdlLastDir(), filters);
	if(!fileName.isNull() && !fileName.isEmpty()){
		ZDLConf *current = ZDLConfigurationManager::getActiveConfiguration();
		ZDLConf *copy = new ZDLConf();
		for(int i = 0; i < current->sections.size(); i++){
			if(current->sections[i]->getName().compare("zdl.save") == 0){
				copy->addSection(current->sections[i]->clone());
				if(!fileName.contains(".")){
					fileName = fileName + QString(".zdl");
				}
				saveZdlLastDir(fileName);
				copy->writeINI(fileName);
			}
		}
	}

}

void ZDLInterface::aboutClick(){
	LOGDATAO() << "Opening About dialog" << Qt::endl;
	ZDLAboutDialog zad(this);
	zad.exec();
}

void ZDLInterface::showCommandline(){
	LOGDATAO() << "Showing command line" << Qt::endl;
	writeConfig();

	QString exec=mw->getExecutable();

	if (exec.isEmpty()) {
		QMessageBox::critical(this, ZDL_APP_NAME, "Please select a source port");
		return;
	}

	QFileInfo exec_fi(exec);

	QMessageBox msgBox(this);
	msgBox.setWindowTitle("Command line and environment");
	QString dwd;
	QString args=mw->getArgumentsString();
	if (args.length())
		args="\n\nArguments: "+args;
	if (QProcessEnvironment::systemEnvironment().contains("DOOMWADDIR"))
		dwd="\n\nDOOMWADDIR: "+QDir::fromNativeSeparators(QProcessEnvironment::systemEnvironment().value("DOOMWADDIR"));
	msgBox.setText("Executable: "+exec_fi.fileName()+args+"\n\nWorking directory: "+exec_fi.canonicalPath()+dwd);
	msgBox.setStandardButtons(QMessageBox::Cancel);
	QPushButton *launch_btn=msgBox.addButton("Execute", QMessageBox::AcceptRole);
	msgBox.setDefaultButton(launch_btn);
	msgBox.setEscapeButton(QMessageBox::Cancel);
	msgBox.exec();

	if (msgBox.clickedButton()==launch_btn) {
		LOGDATAO() << "Asked to launch" << Qt::endl;
		mw->launch();
		return;
	}
	LOGDATAO() << "Done" << Qt::endl;
}

void ZDLInterface::rebuild(){
	LOGDATAO() << "Saving config" << Qt::endl;
	saveSplitterSizes("splitlaunch", topSplit);
	saveSplitterSizes("splitleft", leftStack);
	ZDLConf *zconf = ZDLConfigurationManager::getActiveConfiguration();
	if(extraArgs->text().length() > 0){
		zconf->setValue("zdl.save", "extra", extraArgs->text());

	}else{
		zconf->deleteValue("zdl.save", "extra");
	}
}

void ZDLInterface::bottomPaneNewConfig(){
	ZDLConf *zconf = ZDLConfigurationManager::getActiveConfiguration();
	if(zconf->hasValue("zdl.save", "extra")){
		int stat;
		QString rc = zconf->getValue("zdl.save", "extra", &stat);
		if(rc.length() > 0){
			extraArgs->setText(rc);
		}
	}else{
		extraArgs->setText("");
	}
}

//Called when there's a change to the configuration that we need to look at.
//The button changed the configuration, and then notifies us that we need
//to look at the configuration to see what we need to do.
void ZDLInterface::newConfig(){
	LOGDATAO() << "Loading new config" << Qt::endl;
	buttonPaneNewConfig();
	bottomPaneNewConfig();
	//Grab our configuration
	ZDLConf *zconf = ZDLConfigurationManager::getActiveConfiguration();
	//Grab our section in the configuration
	ZDLSection *section = zconf->getSection("zdl.save");
	//Do we have it?
	if (section&&!section->findVariable("dlgmode").compare("open", Qt::CaseInsensitive)) {
		if(mpane == NULL){
			mpane = new ZDLMultiPane(this);
			mpane->setLaunchButton(btnLaunch);
			mpane->setSizePolicy( QSizePolicy( QSizePolicy::Minimum, QSizePolicy::Maximum ));
			mpane->newConfig();
		}
		box->addWidget(mpane);
		mpane->setVisible(true);
	} else {
		if (mpane) {
			mpane->setVisible(false);
			box->removeWidget(mpane);
		}
		bool ok;
		if (section&&section->findVariable("gametype").toInt(&ok, 10)) {
			if (section&&section->findVariable("players").toInt(&ok, 10))
				btnLaunch->setText("Host");
			else
				btnLaunch->setText("Join");
		} else {
			btnLaunch->setText("Launch");
		}
	}
	this->update();
}



void ZDLInterface::startRead(){
	emit readChildren(this);
	newConfig();
}

void ZDLInterface::writeConfig(){
	rebuild();
	emit buildChildren(this);
}
