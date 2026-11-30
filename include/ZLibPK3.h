/*
 * This file is part of uZDL
 * Copyright (C) 2018-2019  Lcferrum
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

#ifndef _ZLIBPK3_H_
#define _ZLIBPK3_H_

#include <QtCore>
#include "ZDLMapFile.h"
#include "miniz.h"

//miniz reads through a QFile, with this as its m_pRead and the QFile as its
//m_pIO_opaque, so that any path a QFile opens will do. miniz's own file
//reading takes the path as narrow text, the ANSI code page on Windows, where
//a folder named in letters outside it, Cyrillic or Arabic on a Western
//system, turns into question marks and the archive reads as empty.
size_t ZDLZipReadQFile(void *opaque, mz_uint64 offset, void *buffer, size_t length);

//A zip opened that way, and closed with this.
class ZDLZipReader {
	public:
		explicit ZDLZipReader(const QString &path);
		~ZDLZipReader();
		bool isOpen() const { return open; }
		mz_zip_archive *archive() { return &zip; }
	private:
		Q_DISABLE_COPY(ZDLZipReader)
		QFile file;
		mz_zip_archive zip;
		bool open;
};

class ZLibPK3: public ZDLMapFile {
	private:
		QString file;
	public:
		ZLibPK3(const QString &file);
		virtual QString getIwadinfoName();
		virtual QStringList getMapNames();
		virtual QStringList getLumpNames();
		virtual bool isMAPXX();
		virtual ~ZLibPK3();
};

#endif
