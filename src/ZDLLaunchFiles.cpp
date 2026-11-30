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

#include <QRegularExpression>
#include <algorithm>
#include "ZDLLaunchFiles.h"
#include "ZDLBuildArgs.h"
#include "ZDLPaths.h"
#include "ZDLConfigurationManager.h"
#include "ZDLMainWindow.h"

extern ZDLMainWindow *mw;

const char *ZDLLaunchFiles::LAUNCH_SECTION = "zdl.save";
const char *ZDLLaunchFiles::BUILD_SECTION = "zdl.build";
const char *ZDLLaunchFiles::PRESET_PREFIX = "zdl.mix";

QList<ZDLFileEntry> ZDLLaunchFiles::read(ZDLConf *zconf, const QString &section)
{
	QList<ZDLFileEntry> entries;

	if (!zconf)
		return entries;

	ZDLSection *sect=zconf->getSection(section);
	if (!sect)
		return entries;

	QVector<ZDLLine*> vctr;
	sect->getRegex("^file[0-9]+d?$", vctr);

	for (int i=0; i<vctr.size(); i++)
		entries<<ZDLFileEntry(vctr[i]->getValue(), vctr[i]->getVariable().endsWith("d", Qt::CaseInsensitive));

	return entries;
}

void ZDLLaunchFiles::write(ZDLConf *zconf, const QString &section, const QList<ZDLFileEntry> &entries)
{
	if (!zconf)
		return;

	ZDLSection *sect=zconf->getSection(section);
	if (sect) {
		QVector<ZDLLine*> vctr;
		sect->getRegex("^file[0-9]+d?$", vctr);

		//The lines handed back are copies, so removal has to go through the
		//configuration rather than the section - same as ZDLFileList does.
		for (int i=0; i<vctr.size(); i++)
			zconf->deleteValue(section, vctr[i]->getVariable());
	}

	for (int i=0; i<entries.size(); i++) {
		QString name=QString("file%1").arg(i);
		if (entries[i].disabled)
			name.append("d");
		//Inside the uZDL folder the entry is stored relative to it.
		zconf->setValue(section, name, ZDLPaths::preferRelative(entries[i].file));
	}
}

void ZDLLaunchFiles::sendToLaunch(const QList<ZDLFileEntry> &entries, bool replace, const QString &port, const QString &iwad, const QString &savedir, const QString &config, const QString &target)
{
	if (entries.isEmpty()&&!replace&&port.isEmpty()&&iwad.isEmpty())
		return;

	//Flush what the panes currently hold, otherwise anything reordered or
	//excluded since the last read is lost when they re-read below.
	mw->writeConfig();

	apply(ZDLConfigurationManager::getActiveConfiguration(), entries, replace, port, iwad, savedir, config, target);

	mw->startRead();
}

void ZDLLaunchFiles::apply(ZDLConf *zconf, const QList<ZDLFileEntry> &entries, bool replace, const QString &port, const QString &iwad, const QString &savedir, const QString &config, const QString &target)
{
	if (!zconf)
		return;
	const QString launch=target.isEmpty()?QString(LAUNCH_SECTION):target;

	QList<ZDLFileEntry> merged;
	if (!replace)
		merged=read(zconf, launch);

	foreach (const ZDLFileEntry &entry, entries) {
		bool present=false;
		foreach (const ZDLFileEntry &existing, merged) {
			//Compared resolved: either side may hold the relative form.
			if (!ZDLPaths::resolve(existing.file).compare(ZDLPaths::resolve(entry.file), Qt::CaseInsensitive)) {
				present=true;
				break;
			}
		}
		if (!present)
			merged<<entry;
	}

	write(zconf, launch, merged);

	if (!port.isEmpty())
		zconf->setValue(launch, "port", port);

	if (!iwad.isEmpty())
		zconf->setValue(launch, "iwad", iwad);

	if (replace) {
		if (savedir.isEmpty())
			zconf->deleteValue(launch, "savedir");
		else
			zconf->setValue(launch, "savedir", savedir);
		if (config.isEmpty())
			zconf->deleteValue(launch, "config");
		else
			zconf->setValue(launch, "config", config);
	}
}

static QString SectionValue(ZDLConf *zconf, const QString &section, const char *key)
{
	return zconf->hasValue(section, key)?zconf->getValue(section, key):QString();
}

void ZDLLaunchFiles::loadPreset(ZDLConf *zconf, const QString &section, const QString &target)
{
	if (!zconf||section.isEmpty())
		return;

	sendToLaunch(read(zconf, section), true,
		SectionValue(zconf, section, "port"),
		SectionValue(zconf, section, "iwad"),
		SectionValue(zconf, section, "savedir"),
		SectionValue(zconf, section, "config"),
		target);
}

void ZDLLaunchFiles::applyPreset(ZDLConf *zconf, const QString &section, const QString &target)
{
	if (!zconf||section.isEmpty())
		return;

	apply(zconf, read(zconf, section), true,
		SectionValue(zconf, section, "port"),
		SectionValue(zconf, section, "iwad"),
		SectionValue(zconf, section, "savedir"),
		SectionValue(zconf, section, "config"),
		target);
}

QString ZDLLaunchFiles::loadZdl(ZDLConf *zconf, ZDLConf *zdl)
{
	ZDLSection *from=zdl?zdl->getSection(LAUNCH_SECTION):NULL;
	if (!zconf||!from)
		return QString();

	//By its port or game, and failing both by isBuildZdl: a Build preset of
	//mods alone would otherwise go to the Doom Engine tab, in place of that
	//tab's own launch configuration.
	QString target=ZDLBuildArgs::isBuildChoice(zconf, SectionValue(zdl, LAUNCH_SECTION, "port"), SectionValue(zdl, LAUNCH_SECTION, "iwad"), isBuildZdl(zdl))
		?QString(BUILD_SECTION):QString(LAUNCH_SECTION);

	zconf->deleteSectionByName(target);
	QVector<ZDLLine*> lines;
	from->getRegex(".+", lines);
	foreach (ZDLLine *line, lines) {
		//The mark says which tab, and is no part of the launch.
		if (line->getVariable().compare("engine", Qt::CaseInsensitive)!=0)
			zconf->setValue(target, line->getVariable(), line->getValue());
	}
	return target;
}

void ZDLLaunchFiles::markBuild(ZDLConf *zconf, const QString &section, bool build)
{
	if (!zconf)
		return;
	if (build)
		zconf->setValue(section, "engine", "build");
	else
		zconf->deleteValue(section, "engine");
}

bool ZDLLaunchFiles::markedBuild(ZDLConf *zconf, const QString &section)
{
	return zconf&&zconf->hasValue(section, "engine")&&zconf->getValue(section, "engine")=="build";
}

bool ZDLLaunchFiles::isBuildZdl(ZDLConf *zdl)
{
	if (markedBuild(zdl, LAUNCH_SECTION))
		return true;

	//GRPs, scripts, definitions, maps, art: none of them a Doom port loads.
	static const QStringList buildOnly=QStringList()<<"grp"<<"con"<<"def"<<"map"<<"rff"<<"art"<<"ssi";
	QList<ZDLFileEntry> entries=read(zdl, LAUNCH_SECTION);
	if (entries.isEmpty())
		return false;
	foreach (const ZDLFileEntry &entry, entries) {
		if (!buildOnly.contains(QFileInfo(entry.file).suffix().toLower()))
			return false;
	}
	return true;
}

QString ZDLLaunchFiles::presetSection(ZDLConf *zconf, const QString &name)
{
	//The editor refuses a name already in use, but a configuration from
	//before it did can hold two presets called the same. Of those the newest
	//that holds any files wins: the usual way to end up with a pair is Save
	//as preset done twice, the first time over an empty list.
	QString found;
	bool foundFiles=false;

	foreach (const QString &section, presetSections(zconf)) {
		QString called=zconf->hasValue(section, "name")?zconf->getValue(section, "name"):section;
		if (called.compare(name, Qt::CaseInsensitive))
			continue;

		bool hasFiles=!read(zconf, section).isEmpty();
		if (hasFiles||!foundFiles) {
			found=section;
			foundFiles=hasFiles;
		}
	}

	return found;
}

void ZDLLaunchFiles::storeChoices(ZDLConf *zconf, const QString &section, const QString &port, const QString &iwad, const QString &savedir, const QString &config)
{
	if (!zconf)
		return;

	struct { const char *key; QString value; } choices[]={
		{"port", port},
		{"iwad", iwad},
		{"savedir", savedir},
		{"config", config}
	};

	for (size_t i=0; i<sizeof(choices)/sizeof(choices[0]); i++) {
		if (choices[i].value.isEmpty())
			zconf->deleteValue(section, choices[i].key);
		else
			zconf->setValue(section, choices[i].key, choices[i].value);
	}
}

QStringList ZDLLaunchFiles::presetSections(ZDLConf *zconf)
{
	QStringList names;

	if (!zconf)
		return names;

	QRegularExpression mix_re(QRegularExpression::anchoredPattern(QString(PRESET_PREFIX)+"([0-9]+)"), QRegularExpression::CaseInsensitiveOption);
	QList<int> ids;

	for (int i=0; i<zconf->sections.size(); i++) {
		QRegularExpressionMatch mix_m=mix_re.match(zconf->sections[i]->getName());
		if (mix_m.hasMatch())
			ids<<mix_m.captured(1).toInt();
	}

	std::sort(ids.begin(), ids.end());

	foreach (int id, ids)
		names<<QString(PRESET_PREFIX)+QString::number(id);

	return names;
}

QString ZDLLaunchFiles::newPresetSection(ZDLConf *zconf)
{
	int next=0;

	foreach (const QString &name, presetSections(zconf)) {
		int id=name.mid(qstrlen(PRESET_PREFIX)).toInt();
		if (id>=next)
			next=id+1;
	}

	return QString(PRESET_PREFIX)+QString::number(next);
}

void ZDLLaunchFiles::renamed(const char *key, const QString &from, const QString &to)
{
	ZDLConf *zconf=ZDLConfigurationManager::getActiveConfiguration();
	if (!zconf||!mw||from==to)
		return;

	mw->writeConfig();
	QStringList sections=presetSections(zconf);
	sections<<LAUNCH_SECTION<<BUILD_SECTION;
	foreach (const QString &section, sections) {
		if (zconf->hasValue(section, key)&&zconf->getValue(section, key)==from)
			zconf->setValue(section, key, to);
	}
	QTimer::singleShot(0, mw, []{ mw->startRead(); });
}
