/*
 * This file is part of uZDL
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

#include <cstring>
#include <QRegularExpression>
#include "ZLibPK3.h"

size_t ZDLZipReadQFile(void *opaque, mz_uint64 offset, void *buffer, size_t length)
{
	QFile *file=static_cast<QFile*>(opaque);
	if (!file->seek(qint64(offset)))
		return 0;
	qint64 read=file->read(static_cast<char*>(buffer), qint64(length));
	return read<0?0:size_t(read);
}

ZDLZipReader::ZDLZipReader(const QString &path):
	file(path), open(false)
{
	memset(&zip, 0, sizeof(zip));
	if (!file.open(QIODevice::ReadOnly))
		return;
	zip.m_pRead=ZDLZipReadQFile;
	zip.m_pIO_opaque=&file;
	open=mz_zip_reader_init(&zip, mz_uint64(file.size()), 0);
}

ZDLZipReader::~ZDLZipReader()
{
	if (open)
		mz_zip_reader_end(&zip);
}

ZLibPK3::ZLibPK3(const QString &file):
	file(file)
{}

ZLibPK3::~ZLibPK3()
{}

QStringList ZLibPK3::getMapNames()
{
	ZDLZipReader reader(file);
	mz_zip_archive *zip_archive=reader.archive();
	QStringList map_names;

	if (reader.isOpen()) {
		if (mz_uint fnum=mz_zip_reader_get_num_files(zip_archive)) {
			mz_zip_archive_file_stat file_stat;
			mz_uint mapinfo_idx;
			bool mapinfo=false;
			bool zmapinfo=false;

			for (mz_uint i=0; i<fnum; i++) {
				if (!mz_zip_reader_is_file_a_directory(zip_archive, i)&&mz_zip_reader_file_stat(zip_archive, i, &file_stat)) {
					QFileInfo zname(file_stat.m_filename);
					if (!zname.path().compare("maps", Qt::CaseInsensitive)) {
						map_names<<zname.baseName().left(8).toUpper();
					} else if (!zname.path().compare(".")) {
						if (!mapinfo&&!zmapinfo&&!zname.baseName().compare("mapinfo", Qt::CaseInsensitive)) {
							mapinfo=true;
							mapinfo_idx=i;
						} else if (!zmapinfo&&!zname.baseName().compare("zmapinfo", Qt::CaseInsensitive)) {
							zmapinfo=true;
							mapinfo_idx=i;
						}
					}
				}
			}

			if (mapinfo||zmapinfo) {
				size_t buf_len;
				void *buf;

				if ((buf=mz_zip_reader_extract_to_heap(zip_archive, mapinfo_idx, &buf_len, 0))) {
					QByteArray char_buf=QByteArray::fromRawData((const char*)buf, buf_len);

					foreach (const QString &str, QString(char_buf).split(QRegularExpression("[\r\n]"), Qt::SkipEmptyParts)) {
						QRegularExpression name_re("^\\s*map\\s+([^\\s]+)(\\s+.*)?$", QRegularExpression::CaseInsensitiveOption);
						QRegularExpressionMatch name_m=name_re.match(str);
						if (name_m.hasMatch())
							map_names<<name_m.captured(1).left(8).toUpper();
					}

					mz_free(buf);
				}
			}
		}
	}

	return map_names;
}

QString ZLibPK3::getIwadinfoName()
{
	ZDLZipReader reader(file);
	mz_zip_archive *zip_archive=reader.archive();
	QString iwad_name;

	if (reader.isOpen()) {
		if (mz_uint fnum=mz_zip_reader_get_num_files(zip_archive)) {
			mz_zip_archive_file_stat file_stat;

			for (mz_uint i=0; i<fnum; i++) {
				if (!mz_zip_reader_is_file_a_directory(zip_archive, i)&&mz_zip_reader_file_stat(zip_archive, i, &file_stat)) {
					QFileInfo zname(file_stat.m_filename);
					if (!zname.baseName().compare("iwadinfo", Qt::CaseInsensitive)&&!zname.path().compare(".")) {
						size_t buf_len;
						void *buf;
						if ((buf=mz_zip_reader_extract_to_heap(zip_archive, i, &buf_len, 0))) {
							QByteArray char_buf=QByteArray::fromRawData((const char*)buf, buf_len);
							iwad_name=nameFromIwadinfo(QString::fromUtf8(char_buf));
							mz_free(buf);
						}
						break;
					}
				}
			}
		}
	}

	return iwad_name;
}

//Every entry as a lump name, whatever folder it sits in: the rules that
//use these name lumps at the root, in graphics/ and under maps/, and an
//accidental match from some other folder is too unlikely to guard against.
QStringList ZLibPK3::getLumpNames()
{
	ZDLZipReader reader(file);
	mz_zip_archive *zip_archive=reader.archive();
	QStringList names;

	if (reader.isOpen()) {
		mz_uint fnum=mz_zip_reader_get_num_files(zip_archive);
		mz_zip_archive_file_stat file_stat;

		for (mz_uint i=0; i<fnum; i++) {
			if (!mz_zip_reader_is_file_a_directory(zip_archive, i)&&mz_zip_reader_file_stat(zip_archive, i, &file_stat)) {
				QFileInfo zname(file_stat.m_filename);
				names<<zname.baseName().left(8).toUpper();
			}
		}
	}

	return names;
}

bool ZLibPK3::isMAPXX()
{
	ZDLZipReader reader(file);
	mz_zip_archive *zip_archive=reader.archive();
	bool is_mapxx=false;

	if (reader.isOpen()) {
		if (mz_uint fnum=mz_zip_reader_get_num_files(zip_archive)) {
			mz_zip_archive_file_stat file_stat;

			for (mz_uint i=0; i<fnum; i++) {
				if (!mz_zip_reader_is_file_a_directory(zip_archive, i)&&mz_zip_reader_file_stat(zip_archive, i, &file_stat)) {
					QFileInfo zname(file_stat.m_filename);
					if (!zname.path().compare("maps", Qt::CaseInsensitive)&&(!zname.fileName().compare("map01.wad", Qt::CaseInsensitive)||!zname.fileName().compare("map01.map", Qt::CaseInsensitive))) {
						is_mapxx=true;
						break;
					}
				}
			}
		}
	}

	return is_mapxx;
}
