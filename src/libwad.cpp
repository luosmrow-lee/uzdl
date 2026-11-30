/*
 * This file is part of uZDL
 * Copyright (C) 2007-2012  Cody Harris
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

#include <QRegularExpression>
#include <cstring>
#include "libwad.h"

struct wadinfo_t {
	char identification[4];
	int numlumps;
	int infotableofs;
};

struct filelump_t {
	int filepos;
	int size;
	union {
		char name[8];
		struct {
			qint32 x1;
			qint32 x2;
		};
	};
};

union name8_t {
	char name[8];
	struct {
		qint32 x1;
		qint32 x2;
	};
};

const name8_t things_lump={'T', 'H', 'I', 'N', 'G', 'S', '\0', '\0'};
const name8_t textmap_lump={'T', 'E', 'X', 'T', 'M', 'A', 'P', '\0'};
const name8_t iwadinfo_lump={'I', 'W', 'A', 'D', 'I', 'N', 'F', 'O'};
const name8_t map01_lump={'M', 'A', 'P', '0', '1', '\0', '\0', '\0'};

#define NAME8_CMP(f, l) (f.x1==l.x1&&f.x2==l.x2)

//The lump directory of a WAD. The count and the place in the header are
//checked first, since a file that only starts like a WAD can say anything
//there, and a count taken on trust once sized an allocation of gigabytes.
//Empty when the directory is not all in the file.
static QVector<filelump_t> ReadDirectory(QFile &wad)
{
	QVector<filelump_t> lumps;
	wadinfo_t header;
	if (wad.read((char*)&header, sizeof(wadinfo_t))!=sizeof(wadinfo_t)||header.numlumps<=0||header.numlumps>=1000000||header.infotableofs<0)
		return lumps;
	qint64 length=qint64(sizeof(filelump_t))*header.numlumps;
	if (header.infotableofs+length>wad.size()||!wad.seek(header.infotableofs))
		return lumps;
	lumps.resize(header.numlumps);
	if (wad.read((char*)lumps.data(), length)!=length)
		lumps.clear();
	return lumps;
}

//A lump's name, which ends at the first NUL before its eighth character.
//Qt 6 keeps NULs in a string made from all eight bytes, and the map list
//passed them on after MAP01 and the like, where they cut the command line
//short on Windows.
static QString LumpName(const char *name)
{
	return QString::fromLatin1(name, int(qstrnlen(name, 8))).toUpper();
}

DoomWad::DoomWad(const QString &file):
	file(file)
{}

DoomWad::~DoomWad()
{}

QStringList DoomWad::getMapNames() {
	QFile wad(file);
	QStringList map_names;

	if (wad.open(QIODevice::ReadOnly)) {
		const QVector<filelump_t> fileinfo=ReadDirectory(wad);
		name8_t prev_lump_name;
		bool prev_lump=false;

		for (int i=0; i<fileinfo.size(); i++) {
			if (NAME8_CMP(fileinfo[i], things_lump)||NAME8_CMP(fileinfo[i], textmap_lump)) {
				if (prev_lump) {
					map_names<<LumpName(prev_lump_name.name);
					prev_lump=false;
				}
			} else {
				prev_lump_name.x1=fileinfo[i].x1;
				prev_lump_name.x2=fileinfo[i].x2;
				prev_lump=true;
			}
		}

		wad.close();
	}

	return map_names;
}

QString DoomWad::getIwadinfoName()
{
	QFile wad(file);
	QString iwad_name;

	if (wad.open(QIODevice::ReadOnly)) {
		const QVector<filelump_t> fileinfo=ReadDirectory(wad);
		for (int i=0; i<fileinfo.size(); i++) {
			//IWADINFO is a few lines of text: a size below nought or beyond
			//any of that belongs to no IWADINFO.
			const filelump_t &lump=fileinfo[i];
			if (!NAME8_CMP(lump, iwadinfo_lump)||lump.size<0||lump.size>1024*1024||lump.filepos<0||!wad.seek(lump.filepos))
				continue;
			QByteArray text=wad.read(lump.size);
			if (text.size()==lump.size)
				iwad_name=nameFromIwadinfo(QString::fromUtf8(text.constData(), int(qstrnlen(text.constData(), size_t(text.size())))));
		}

		wad.close();
	}

	return iwad_name;
}

QStringList DoomWad::getLumpNames()
{
	QFile wad(file);
	QStringList names;

	if (wad.open(QIODevice::ReadOnly)) {
		const QVector<filelump_t> fileinfo=ReadDirectory(wad);
		names.reserve(fileinfo.size());
		for (int i=0; i<fileinfo.size(); i++)
			names<<LumpName(fileinfo[i].name);

		wad.close();
	}

	return names;
}

bool DoomWad::isMAPXX()
{
	QFile wad(file);
	bool is_mapxx=false;

	if (wad.open(QIODevice::ReadOnly)) {
		const QVector<filelump_t> fileinfo=ReadDirectory(wad);
		for (int i=0; i<fileinfo.size(); i++) {
			//In original ZDoom code only global namespace is checked for 'MAP01' lump
			//Global namespace includes lumps outside of any markers
			if (NAME8_CMP(fileinfo[i], map01_lump)) {
				is_mapxx=true;
				break;
			}
		}

		wad.close();
	}

	return is_mapxx;
}
