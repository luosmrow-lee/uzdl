/*
 * This file is part of uZDL
 * Copyright (C) 2019  Lcferrum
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
#include "ZLibDir.h"

ZLibDir::ZLibDir(const QString &file):
	file(file)
{}

ZLibDir::~ZLibDir()
{}

//The maps folder of a directory resource, found without regard to case:
//QDir::cd is case sensitive on Linux, where a mod is as likely to carry
//MAPS as maps, while a name filter is not.
static bool CdMaps(QDir &zdir)
{
	QStringList found=zdir.entryList(QStringList("maps"), QDir::Dirs|QDir::NoDotAndDotDot);
	return !found.isEmpty()&&zdir.cd(found.first());
}

QStringList ZLibDir::getMapNames()
{
	QDir zdir(file);
	QStringList map_names;

	foreach (const QFileInfo &zname, zdir.entryInfoList(QDir::Files|QDir::NoDotAndDotDot)) {
		if (ZDLMapFile *mapfile=ZDLMapFile::getMapFile(zname.filePath())) {
			map_names+=mapfile->getMapNames();
			delete mapfile;
		}
	}

	if (CdMaps(zdir)) {
		foreach (const QFileInfo &zname, zdir.entryInfoList(QDir::Files|QDir::NoDotAndDotDot)) {
			map_names<<zname.baseName().left(8).toUpper();
		}
	}

	return map_names;
}

QString ZLibDir::getIwadinfoName()
{
	QDir zdir(file);
	QString iwad_name;
	QStringList iwadinfo_filter;
	iwadinfo_filter<<"iwadinfo"<<"iwadinfo.*"; //QDir::Filter is case insensitive by default
	QFileInfoList iwadinfo_list=zdir.entryInfoList(iwadinfo_filter, QDir::Files|QDir::NoDotAndDotDot);

	if (iwadinfo_list.length()) {
		QFile iwadinfo_file(iwadinfo_list.first().filePath());

		if (iwadinfo_file.open(QIODevice::ReadOnly)) {
			iwad_name=nameFromIwadinfo(QString::fromUtf8(iwadinfo_file.readAll()));
			iwadinfo_file.close();
		}
	}

	return iwad_name;
}

//Every file as a lump name, whatever folder it sits in, as for a pk3; but
//no more of them than a game's folder holds, so that a whole drive or a
//Steam library dropped on the IWAD list does not hold the window up for
//minutes.
QStringList ZLibDir::getLumpNames()
{
	static const int MAX_FILES=20000;
	QStringList names;

	QDirIterator it(file, QDir::Files|QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
	while (it.hasNext()&&names.size()<MAX_FILES) {
		it.next();
		names<<it.fileInfo().baseName().left(8).toUpper();
	}

	return names;
}

bool ZLibDir::isMAPXX()
{
	QDir zdir(file);
	bool is_mapxx=false;

	if (CdMaps(zdir)) {
		foreach (const QString &zname, zdir.entryList(QDir::Files|QDir::NoDotAndDotDot)) {
			if (!zname.compare("map01.wad", Qt::CaseInsensitive)||!zname.compare("map01.map", Qt::CaseInsensitive)) {
				is_mapxx=true;
				break;
			}
		}
	}

	return is_mapxx;
}
