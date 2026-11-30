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

#include "zdlcommon.h"
#include "ZDLMapFile.h"

#include "libwad.h"
#include "ZLibPK3.h"
#include "ZLibDir.h"
#include <QRegularExpression>

union magic_t {
	char n[4];
	qint32 x;
};

const magic_t iwad_m={'I', 'W', 'A', 'D'};
const magic_t pwad_m={'P', 'W', 'A', 'D'};
const magic_t zip_m={'P', 'K', 0x03, 0x04};

ZDLMapFile::~ZDLMapFile()
{}

QString ZDLMapFile::nameFromIwadinfo(const QString &text)
{
	//A block opens with IWad on a line of its own, or IWad {. The blocks are
	//counted one match after another: QString::count counts overlapping
	//matches, one more for every blank line above the block.
	QRegularExpression block("^\\s*IWad\\s*(\\{|$)", QRegularExpression::CaseInsensitiveOption|QRegularExpression::MultilineOption);
	int blocks=0;
	QRegularExpressionMatchIterator it=block.globalMatch(text);
	while (it.hasNext()) {
		it.next();
		blocks++;
	}
	if (blocks!=1)
		return QString();

	QRegularExpression name_re("\\s+Name\\s*=\\s*\"(.+?)\"\\s+", QRegularExpression::CaseInsensitiveOption);
	QRegularExpressionMatch name_m=name_re.match(text);
	return name_m.hasMatch()?name_m.captured(1):QString();
}

ZDLMapFile *ZDLMapFile::getMapFile(QString file)
{
	ZDLMapFile *mapfile=NULL;
	QFileInfo file_info(file);
	QString ext=file_info.completeSuffix();
	QRegularExpression ban_exts(QRegularExpression::anchoredPattern("lmp|txt|cfg|ini|deh|bex|zdl|zds|dsg|esg"), QRegularExpression::CaseInsensitiveOption);	//Blacklist obvious non-map files

	if (file_info.isDir()) {
		mapfile=new ZLibDir(file);
	} else if (ext.length()&&!ban_exts.match(ext).hasMatch()&&file_info.exists()) {	//Only process files with present non-blacklisted extension
		QFile fileio(file);

		if (fileio.open(QIODevice::ReadOnly)) {
			magic_t file_m;

			if (fileio.read(file_m.n, 4)==4) {
				if (file_m.x==iwad_m.x||file_m.x==pwad_m.x)
					mapfile=new DoomWad(file);
				else if (file_m.x==zip_m.x)
					mapfile=new ZLibPK3(file);
			}
		}

		fileio.close();
	}

	return mapfile;
}
