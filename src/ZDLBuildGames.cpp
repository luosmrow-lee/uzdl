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

#include <cstring>
#include <algorithm>
#include <functional>
#include <QFile>
#include <QLocale>
#include <QSaveFile>
#include <QStorageInfo>
#include <QMap>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QRegularExpression>
#include "ZDLBuildGames.h"
#include "ZLibPK3.h"
#include "miniz.h"

namespace {

enum Family { DUKE, NAM, WW2GI, REDNECK, BLOOD, SW, POWERSLAVE, WITCHAVEN, TEKWAR, PALADINS, CONVERSIONS, FAMILY_COUNT };

const char *const FAMILY_NAMES[FAMILY_COUNT]={
	"Duke Nukem 3D", "NAM", "WWII GI", "Redneck Rampage", "Blood", "Shadow Warrior", "PowerSlave",
	"Witchaven", "TekWar", "Legend of the Seven Paladins", "Build total conversions"
};

const char *const RUNS_ON[FAMILY_COUNT]={
	"EDuke32, Rednukem, Raze or BuildGDX",
	"EDuke32, Rednukem, Raze or BuildGDX",
	"EDuke32, Rednukem or Raze",
	"Rednukem, Raze or BuildGDX",
	"NBlood, NotBlood, Raze or BuildGDX",
	"VoidSW, Raze or BuildGDX",
	"PCExhumed, Raze or BuildGDX",
	"BuildGDX",
	"BuildGDX",
	"BuildGDX",
	"EDuke32 or Raze"
};

//The base games add-ons name as their dependency.
const quint32 DUKE13=0xBBC9CE44;
const quint32 DUKE15=0xFD3DCFF1;
const quint32 DUKEPP=0xF514A6AC;
const quint32 DUKEWT=0x982AFE4A;
const quint32 BLOOD_OUWB=0xA8FDDA84;
const quint32 SW_REG=0x7545319F;
const quint32 RR=0x19D9BC79;
const quint32 RRRA=0x958018C6;
const quint32 NAM_CRC=0x75C1F07B;
const quint32 WW2GI_CRC=0x907B82BF;

struct Game {
	qint64 size;
	quint32 crc;
	const char *name;
	int family;
	//The CRC32 of the base game an add-on needs; 0 for a game of its own.
	quint32 dependency;
	//Raze's table has it and EDuke32's does not, so EDuke32 does not pick
	//it by its checksum.
	bool razeOnly;
};

//From Raze's engine/grpinfo.txt, with EDuke32's and PCExhumed's tables
//where they differ: EDuke32 has the real CRC32 of Duke!ZONE II for 1.3D,
//and PCExhumed the real sizes of the two demos.
const Game GAMES[]={
	{26524524, DUKE13, "Duke Nukem 3D v1.3D", DUKE, 0},
	{26385383, 0xAA4F6A40, "Duke Nukem 3D (South Korean Censored)", DUKE, 0},
	{44356548, DUKE15, "Duke Nukem 3D: Atomic Edition", DUKE, 0},
	{44356548, DUKEWT, "Duke Nukem 3D: 20th Anniversary World Tour", DUKE, 0},
	{44486702, 0x89792E05, "Duke Nukem 3D: 20th Anniversary World Tour", DUKE, 0, true},
	{44348015, DUKEPP, "Duke Nukem 3D: Plutonium Pak", DUKE, 0},
	{9690241, 0x02F18900, "Duke Nukem 3D Shareware 0.99", DUKE, 0},
	{10429258, 0xA28AA589, "Duke Nukem 3D Shareware 1.0", DUKE, 0},
	{10442980, 0x912E1E8D, "Duke Nukem 3D Shareware 1.1", DUKE, 0},
	{11035779, 0x983AD923, "Duke Nukem 3D Shareware 1.3D", DUKE, 0},
	{10444391, 0xC5F71561, "Duke Nukem 3D Mac Demo", DUKE, 0},
	{10628573, 0x73A15EE7, "Duke Nukem 3D MacUser Demo", DUKE, 0},
	{7926624, 0xA9242158, "Duke it out in D.C. (1.3D)", DUKE, DUKE13},
	{8225517, 0xB79D997F, "Duke it out in D.C.", DUKE, DUKE15},
	{8410183, 0xA8CF80DA, "Duke it out in D.C.", DUKE, DUKE15},
	{8410187, 0x39A692BF, "Duke it out in D.C.", DUKE, DUKE15},
	{8410183, 0x777C77B1, "Duke it out in D.C.", DUKE, DUKE15, true},
	{8410149, 0xC63B6A8B, "Duke it out in D.C.", DUKE, DUKE15},
	{23559381, 0x4A2DBB62, "Duke Caribbean: Life's a Beach (1.3D)", DUKE, DUKE13},
	{22551333, 0x2F4FCCEE, "Duke Caribbean: Life's a Beach (PPak)", DUKE, DUKEPP},
	{22521880, 0xB62B42FD, "Duke Caribbean: Life's a Beach", DUKE, DUKE15},
	{22213819, 0x18F01C5B, "Duke Caribbean: Life's a Beach", DUKE, DUKE15},
	{22397273, 0x65B5F690, "Duke Caribbean: Life's a Beach", DUKE, DUKE15},
	{22201375, 0xB28E883C, "Duke Caribbean: Life's a Beach", DUKE, DUKE15, true},
	{22213795, 0x64CF2351, "Duke Caribbean: Life's a Beach", DUKE, DUKE15},
	{16169365, 0xF1CAE8E4, "Duke: Nuclear Winter", DUKE, DUKE15},
	{10965909, 0xC7EFBFA9, "Duke: Nuclear Winter Demo", DUKE, DUKE15},
	{26135388, 0x82C1B47F, "Duke!ZONE II (1.3D)", DUKE, DUKE13},
	{44100411, 0x7FB6117C, "Duke!ZONE II", DUKE, DUKE15},
	{3186656, 0x1E9516F1, "Duke!ZONE II", DUKE, DUKE15},
	{2112419, 0x7CD82A3B, "Duke Nukem's Penthouse Paradise", DUKE, DUKE15},
	{4247491, 0xCF928A58, "Duke Nukem's Penthouse Paradise", DUKE, DUKE15},
	{43448927, NAM_CRC, "NAM", NAM, 0},
	{44365728, 0x3DE1589A, "NAPALM", NAM, 0},
	{77939508, WW2GI_CRC, "WWII GI", WW2GI, 0},
	{37852572, 0xD1ED8C0C, "Platoon Leader", WW2GI, WW2GI_CRC},
	{141174222, RR, "Redneck Rampage", REDNECK, 0},
	{191798609, RRRA, "Redneck Rampage Rides Again", REDNECK, 0},
	{8200353, 0xB291418F, "Blood v1.0", BLOOD, 0},
	{8231173, 0xC3A99936, "Blood v1.1", BLOOD, 0},
	{9570681, BLOOD_OUWB, "Blood: One Unit Whole Blood", BLOOD, 0},
	{9753361, 0xC6DF85ED, "Blood: Cryptic Passage", BLOOD, BLOOD_OUWB},
	{47536148, SW_REG, "Shadow Warrior", SW, 0},
	{47536148, 0xD4A1E153, "Shadow Warrior (Europe)", SW, 0},
	{47536148, 0x3EE68767, "Shadow Warrior (UK)", SW, 0},
	{47537951, 0x1A8776D2, "Shadow Warrior (Censored)", SW, 0},
	{25702245, 0xDAA6BECE, "Shadow Warrior Shareware 1.0", SW, 0},
	{25833456, 0xF21A6B35, "Shadow Warrior Shareware 1.1", SW, 0},
	{26056769, 0x08A7FA1F, "Shadow Warrior Shareware 1.2", SW, 0},
	{26056769, 0x4227F535, "Shadow Warrior Mac Demo", SW, 0},
	{48698128, 0xA9AAA7B7, "Shadow Warrior: Wanton Destruction", SW, SW_REG},
	{48698128, 0x8B6E8011, "Shadow Warrior: Wanton Destruction", SW, SW_REG},
	{9562689, 0x39893EF4, "Shadow Warrior: Wanton Destruction (ProAsm)", SW, SW_REG},
	{12499012, 0xA1A65BE8, "Shadow Warrior: Twin Dragon", SW, SW_REG},
	{6236287, 0xB5B71277, "Shadow Warrior: Twin Dragon", SW, SW_REG},
	{6235578, 0xACC8DCDE, "Shadow Warrior: Twin Dragon", SW, SW_REG},
	{27020745, 0x303CBD89, "PowerSlave", POWERSLAVE, 0},
	{27108170, 0xE3B172F1, "Exhumed", POWERSLAVE, 0},
	{15904838, 0x1D8C7645, "PowerSlave Demo", POWERSLAVE, 0},
	{16481687, 0x1A6E27FA, "Exhumed Demo", POWERSLAVE, 0},
	{0, 0, NULL, 0, 0, false}
};

//Raze's rules for add-ons in an archive, told by the files they hold, and
//a few more for add-ons no port's table knows in the form they come in.
struct ContentRule {
	const char *name;
	int family;
	quint32 dependency;
	const char *files[6];
	//Raze's own rule, which Raze itself applies to such an archive.
	bool raze;
	const char *runsOn;
};

const ContentRule CONTENT_RULES[]={
	{"Duke: Alien World Order", DUKE, DUKE15, {"FIREFLYTROOPER.CON", "FLAMETHROWER.CON", "MUSIC/E5L1_BULLETDAM.OGG", "SOUND/VO_E5L1_DUKE_CREAMANDSUGAR.OGG", NULL}, true, NULL},
	{"Blood (unknown version)", BLOOD, 0, {"HELP1.QAV", "NORMAL.PLU", "INVERSE.CLU", "COSINE.DAT", "BLOOD.PAL", NULL}, true, NULL},
	{"Blood: Cryptic Passage", BLOOD, BLOOD_OUWB, {"CRYPTIC.INI", "CP01.MAP", "CP02.MAP", NULL}, true, NULL},
	{"Blood: Cryptic Passage", BLOOD, BLOOD_OUWB, {"CRYPTIC/CRYPTIC.INI", "CRYPTIC/CP01.MAP", "CRYPTIC/CP02.MAP", NULL}, true, NULL},
	{"Blood: Cryptic Passage", BLOOD, BLOOD_OUWB, {"ADDONS/CRYPTIC PASSAGE/CRYPTIC.INI", "ADDONS/CRYPTIC PASSAGE/CP01.MAP", "ADDONS/CRYPTIC PASSAGE/CP02.MAP", NULL}, true, NULL},
	{"Redneck Rampage: Suckin' Grits on Route 66", REDNECK, RR, {"TILESA66.ART", "TILESB66.ART", "ROUTE66/CARNIVAL.MAP", "ROUTE66/TRUCKSTP.MAP", "GAME66.CON", NULL}, true, NULL},
	{"Duke Nukem's Penthouse Paradise", DUKE, DUKE15, {"PPAKGAME.CON", "PENTHOUS.MAP", NULL}, false, NULL},
	{"Liquidator 3D", CONVERSIONS, 0, {"LEV10.MAP", "LEV11.MAP", "OFFICE.MAP", "TREE.CON", NULL}, false, NULL},
	{NULL, 0, 0, {NULL}, false, NULL}
};

//By file name: total conversions no port's table has, as the Build Engine
//Games Web Showcase tells them, and the files that pick a game for the
//ports that are given a script or an INI rather than a GRP. A size of 0
//takes any size; a more particular rule comes first.
struct NameRule {
	const char *file;
	qint64 size;
	const char *name;
	int family;
	quint32 dependency;
	const char *runsOn;
};

const NameRule NAME_RULES[]={
	{"liquid.grp", 0, "Liquidator 3D", CONVERSIONS, 0, NULL},
	{"liquid.pak", 0, "Liquidator 3D", CONVERSIONS, 0, NULL},
	{"pirate.grp", 0, "Plunder & Pillage", CONVERSIONS, 0, NULL},
	{"quest1.grp", 0, "Quest for Al-Qa'eda", CONVERSIONS, 0, NULL},
	{"quest2.grp", 0, "Quest for Hussein", CONVERSIONS, 0, NULL},
	{"blood.ini", 10870, "Lenin: First Blood", BLOOD, 0, "NBlood or NotBlood"},
	{"blood.ini", 0, "Blood", BLOOD, 0, "NBlood or NotBlood"},
	{"cryptic.ini", 0, "Blood: Cryptic Passage", BLOOD, BLOOD_OUWB, "NBlood or NotBlood"},
	{NULL, 0, NULL, 0, 0, NULL}
};

//A game a .grpinfo file beside the file describes, as Raze and EDuke32
//read such files from the folders they search.
struct Custom {
	qint64 size;
	quint32 crc;
	QString name;
	int family;
	quint32 dependency;
	//The main script it names, when it is not GAME.CON.
	QString script;
};

//The constant names Raze's own table uses, for a .grpinfo that names one.
quint32 NamedCrc(const QString &name, bool *ok)
{
	static const struct { const char *name; quint32 crc; } names[]={
		{"DUKE13_CRC", DUKE13}, {"DUKE15_CRC", DUKE15}, {"DUKEPP_CRC", DUKEPP},
		{"DUKEWT_CRC", DUKEWT}, {"DUKEWORLDTOUR_CRC", DUKEWT}, {"BLOOD_CRC", BLOOD_OUWB},
		{"SWREG12_CRC", SW_REG}, {"RR_CRC", RR}, {"RRRA_CRC", RRRA},
		{"NAM_CRC", NAM_CRC}, {"WW2GI_CRC", WW2GI_CRC}, {NULL, 0}
	};
	for (int i=0; names[i].name; i++) {
		if (name.compare(names[i].name, Qt::CaseInsensitive)==0) {
			*ok=true;
			return names[i].crc;
		}
	}
	*ok=false;
	return 0;
}

//A number as .grpinfo writes them: hex, decimal, negated, or a name.
quint32 GrpinfoNumber(const QString &text, bool *ok)
{
	QString t=text.trimmed();
	bool negative=t.startsWith('-');
	if (negative)
		t=t.mid(1).trimmed();
	quint64 value;
	if (t.startsWith("0x", Qt::CaseInsensitive))
		value=t.mid(2).toULongLong(ok, 16);
	else if (!t.isEmpty()&&t[0].isDigit())
		value=t.toULongLong(ok, 10);
	else
		value=NamedCrc(t, ok);
	if (!*ok)
		return 0;
	return negative?quint32(0u-quint32(value)):quint32(value);
}

int FamilyOfFlags(const QString &flags, quint32 dependency)
{
	QString f=flags.toUpper();
	if (f.contains("BLOOD"))
		return BLOOD;
	if (f.contains("GAMEFLAG_SW")||f.contains("SWWANTON")||f.contains("SWTWINDRAG"))
		return SW;
	if (f.contains("GAMEFLAG_RR")||f.contains("ROUTE66"))
		return REDNECK;
	if (f.contains("GAMEFLAG_NAM")||f.contains("NAPALM"))
		return NAM;
	if (f.contains("WW2GI"))
		return WW2GI;
	if (f.contains("POWERSLAVE")||f.contains("EXHUMED"))
		return POWERSLAVE;
	for (int i=0; GAMES[i].name; i++) {
		if (GAMES[i].crc==dependency)
			return GAMES[i].family;
	}
	return DUKE;
}

QList<Custom> ReadCustomGames(const QDir &dir, const QStringList &entries)
{
	QList<Custom> out;
	foreach (const QString &entry, entries) {
		QFile file(dir.filePath(entry));
		if (file.size()>262144||!file.open(QIODevice::ReadOnly))
			continue;
		QString text=QString::fromUtf8(file.readAll());
		text.remove(QRegularExpression("//[^\\n]*"));

		QRegularExpressionMatchIterator blocks=QRegularExpression("(?:grpinfo|addon)\\s*\\{([^}]*)\\}", QRegularExpression::CaseInsensitiveOption).globalMatch(text);
		while (blocks.hasNext()) {
			QString body=blocks.next().captured(1);
			QRegularExpressionMatch name=QRegularExpression("\\bname\\s+\"([^\"]*)\"", QRegularExpression::CaseInsensitiveOption).match(body);
			QRegularExpressionMatch size=QRegularExpression("\\bsize\\s+(\\d+)", QRegularExpression::CaseInsensitiveOption).match(body);
			QRegularExpressionMatch crc=QRegularExpression("\\bcrc\\s+(-?\\s*\\w+)", QRegularExpression::CaseInsensitiveOption).match(body);
			QRegularExpressionMatch dep=QRegularExpression("\\bdependency\\s+(-?\\s*\\w+)", QRegularExpression::CaseInsensitiveOption).match(body);
			QRegularExpressionMatch flags=QRegularExpression("\\bflags\\s+([^\\n]+)", QRegularExpression::CaseInsensitiveOption).match(body);
			QRegularExpressionMatch script=QRegularExpression("\\bscriptname\\s+\"([^\"]*)\"", QRegularExpression::CaseInsensitiveOption).match(body);
			if (!name.hasMatch()||!size.hasMatch()||!crc.hasMatch())
				continue;

			bool ok=false;
			Custom game;
			game.name=name.captured(1).trimmed();
			game.size=size.captured(1).toLongLong();
			game.crc=GrpinfoNumber(crc.captured(1), &ok);
			if (!ok||game.name.isEmpty()||game.size<=0)
				continue;
			game.dependency=dep.hasMatch()?GrpinfoNumber(dep.captured(1), &ok):0;
			if (!ok)
				game.dependency=0;
			game.family=FamilyOfFlags(flags.hasMatch()?flags.captured(1):QString(), game.dependency);
			if (script.hasMatch())
				game.script=script.captured(1).trimmed();
			out<<game;
		}
	}
	return out;
}

//The games the .grpinfo files in a folder add. Telling what a file is lists
//its folder for them, and finding a base game tells every file in a folder,
//so a folder of thousands, an add-on's in Downloads, was listed thousands
//of times over. What a folder holds is kept while uZDL runs, for as long as
//the folder and its .grpinfo files keep their times: a file added, removed
//or renamed changes the folder's.
QList<Custom> CustomGames(const QString &folder)
{
	if (folder.isEmpty())
		return QList<Custom>();

	struct Kept {
		QDateTime modified;
		QList<QPair<QString, QDateTime> > files;
		QList<Custom> games;
	};
	static QHash<QString, Kept> kept;

	QFileInfo fi(folder);
	QString key=fi.absoluteFilePath();
	QHash<QString, Kept>::const_iterator found=kept.constFind(key);
	if (found!=kept.constEnd()&&found->modified==fi.lastModified()) {
		bool same=true;
		for (int i=0; i<found->files.size()&&same; i++)
			same=QFileInfo(found->files[i].first).lastModified()==found->files[i].second;
		if (same)
			return found->games;
	}

	QDir dir(folder);
	QStringList entries=dir.entryList(QStringList()<<"*.grpinfo", QDir::Files);
	Kept entry;
	entry.modified=fi.lastModified();
	foreach (const QString &name, entries)
		entry.files<<qMakePair(dir.filePath(name), QFileInfo(dir.filePath(name)).lastModified());
	entry.games=ReadCustomGames(dir, entries);
	kept.insert(key, entry);
	return entry.games;
}

//The name of the game a dependency's CRC32 belongs to.
QString DependencyName(quint32 crc, const QList<Custom> &custom)
{
	if (!crc)
		return QString();
	for (int i=0; GAMES[i].name; i++) {
		if (GAMES[i].crc==crc&&!GAMES[i].dependency)
			return GAMES[i].name;
	}
	foreach (const Custom &game, custom) {
		if (game.crc==crc)
			return game.name;
	}
	return QString("a game with CRC32 0x%1").arg(QString::number(crc, 16).toUpper().rightJustified(8, '0'));
}

ZDLBuildGames::Match MakeMatch(const QString &name, int family, quint32 dependency, const QString &how, const char *runsOn, const QList<Custom> &custom)
{
	ZDLBuildGames::Match match;
	match.name=name;
	match.family=FAMILY_NAMES[family];
	match.how=how;
	match.dependsOn=DependencyName(dependency, custom);
	match.runsOn=runsOn?QString(runsOn):QString(RUNS_ON[family]);
	return match;
}

QStringList ZipEntries(const QString &path)
{
	QStringList names;
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		return names;

	char magic[4];
	if (file.read(magic, 4)!=4||memcmp(magic, "PK\x03\x04", 4))
		return names;

	mz_zip_archive zip;
	memset(&zip, 0, sizeof(zip));
	zip.m_pRead=ZDLZipReadQFile;
	zip.m_pIO_opaque=&file;
	if (!mz_zip_reader_init(&zip, mz_uint64(file.size()), 0))
		return names;

	mz_uint count=mz_zip_reader_get_num_files(&zip);
	for (mz_uint i=0; i<count&&i<200000; i++) {
		char name[1024];
		if (mz_zip_reader_get_filename(&zip, i, name, sizeof(name)))
			names<<QString::fromUtf8(name).replace('\\', '/').toUpper();
	}
	mz_zip_reader_end(&zip);
	return names;
}

//The rule an archive's files answer to, if any.
const ContentRule *ContentRuleFor(const QStringList &entries)
{
	if (entries.isEmpty())
		return NULL;
	for (int i=0; CONTENT_RULES[i].name; i++) {
		bool all=true;
		for (int j=0; CONTENT_RULES[i].files[j]&&all; j++)
			all=entries.contains(QString::fromLatin1(CONTENT_RULES[i].files[j]));
		if (all)
			return &CONTENT_RULES[i];
	}
	return NULL;
}

//A file in a folder by name, whatever its case.
QString FindCaseless(const QString &folder, const QString &name)
{
	QDir dir(folder);
	foreach (const QString &entry, dir.entryList(QDir::Files)) {
		if (entry.compare(name, Qt::CaseInsensitive)==0)
			return dir.filePath(entry);
	}
	return QString();
}

//The games that come as a folder of loose files rather than one archive,
//told by the files the folder holds: for BuildGDX's own games the ones it
//looks for before it starts each, with its name for the game, for its
//-game switch. Witchaven II comes first, since its folder also has most of
//Witchaven's. Liquidator, unpacked from its zip as it often is, runs from
//its folder in EDuke32, which finds its scripts there by itself.
struct FolderRule {
	const char *name;
	int family;
	const char *buildGdx;
	const char *runsOn;
	const char *files[9];
};

const FolderRule FOLDER_RULES[]={
	{"Witchaven II: Blood Vengeance", WITCHAVEN, "WITCHAVEN_2", NULL, {"F_SONGS", "JOESND", "TILES000.ART", "TABLES.DAT", "PALETTE.DAT", "LOOKUP.DAT", "LEVEL1.MAP", NULL}},
	{"Witchaven", WITCHAVEN, "WITCHAVEN", NULL, {"SONGS", "JOESND", "TILES000.ART", "TABLES.DAT", "PALETTE.DAT", "LOOKUP.DAT", "LEVEL1.MAP", NULL}},
	{"William Shatner's TekWar", TEKWAR, "TEKWAR", NULL, {"SMKMM.SMK", "SONGS", "SOUNDS", "TILES000.ART", "TABLES.DAT", "PALETTE.DAT", NULL}},
	{"Legend of the Seven Paladins", PALADINS, "LEGEND_OF_THE_SEVEN_PALADINS", NULL, {"L0ART000.DAT", "L1ART000.DAT", "LMART000.DAT", "PALETTE.DAT", "TABLES.DAT", NULL}},
	{"Liquidator 3D", CONVERSIONS, NULL, NULL, {"LEV10.MAP", "LEV11.MAP", "LEV20.MAP", "OFFICE.MAP", "TREE.CON", "TILES000.ART", "PALETTE.DAT", "TABLES.DAT", NULL}},
	{NULL, 0, NULL, NULL, {NULL}}
};

const FolderRule *FolderGame(const QString &folder)
{
	QSet<QString> names;
	foreach (const QString &entry, QDir(folder).entryList(QDir::Files))
		names.insert(entry.toUpper());
	for (int i=0; FOLDER_RULES[i].name; i++) {
		bool all=true;
		for (int j=0; FOLDER_RULES[i].files[j]&&all; j++)
			all=names.contains(QString::fromLatin1(FOLDER_RULES[i].files[j]));
		if (all)
			return &FOLDER_RULES[i];
	}
	return NULL;
}

//Add-ons that come as loose files in their base game's folder, as the GOG
//and Steam releases ship Route 66: told by their script with the files
//that have to be beside it, and set up by Raze from that folder with a
//switch of its own, which also loads the extra art.
struct LooseAddon {
	const char *script;
	const char *name;
	int family;
	quint32 dependency;
	const char *files[6];
	const char *razeSwitch;
	const char *runsOn;
};

const LooseAddon LOOSE_ADDONS[]={
	{"GAME66.CON", "Redneck Rampage: Suckin' Grits on Route 66", REDNECK, RR, {"TILESA66.ART", "TILESB66.ART", NULL}, "-route66", "Raze or BuildGDX"},
	{"CRYPTIC.INI", "Blood: Cryptic Passage", BLOOD, BLOOD_OUWB, {"CPART07.AR_", "CPART15.AR_", NULL}, "-cryptic", "NBlood, NotBlood, Raze or BuildGDX"},
	{NULL, NULL, 0, 0, {NULL}, NULL, NULL}
};

const LooseAddon *LooseAddonFor(const QString &file)
{
	QFileInfo fi(file);
	if (!fi.isFile())
		return NULL;
	for (int i=0; LOOSE_ADDONS[i].script; i++) {
		if (fi.fileName().compare(QString::fromLatin1(LOOSE_ADDONS[i].script), Qt::CaseInsensitive)!=0)
			continue;
		bool all=true;
		for (int j=0; LOOSE_ADDONS[i].files[j]&&all; j++)
			all=!FindCaseless(fi.absolutePath(), QString::fromLatin1(LOOSE_ADDONS[i].files[j])).isEmpty();
		if (all)
			return &LOOSE_ADDONS[i];
	}
	return NULL;
}

//The games of the other ports BuildGDX starts, by the main file it looks
//for in the game's folder; Rides Again shares Redneck Rampage's file name
//and is told by its size.
struct GdxMain {
	const char *file;
	qint64 size;
	const char *game;
};

const GdxMain GDX_MAIN[]={
	{"DUKE3D.GRP", 0, "DUKE_NUKEM_3D"},
	{"NAM.GRP", 0, "NAM"},
	{"NAPALM.GRP", 0, "NAM"},
	{"REDNECK.GRP", 191798609, "RR_RIDES_AGAIN"},
	{"REDNECK.GRP", 0, "REDNECK_RAMPAGE"},
	{"BLOOD.RFF", 0, "BLOOD"},
	{"SW.GRP", 0, "SHADOW_WARRIOR"},
	{"STUFF.DAT", 0, "POWERSLAVE"},
	{NULL, 0, NULL}
};

//The main scripts of the add-ons EDuke32's table names, which a copy it
//does not know by its checksum still holds.
const char *const ADDON_SCRIPTS[]={"PPAKGAME.CON", "NWINTER.CON", "DZ-GAME.CON", "VACATION.CON", "DUKEDC.CON", "PLATOONL.DEF", "GAME66.CON", NULL};

//The ports a launch is worked out for.
enum PortKind { PORT_EDUKE32, PORT_REDNUKEM, PORT_RAZE };

//Whether the port picks a game of the table by its checksum: EDuke32 the
//Duke games its own table has, Rednukem the Redneck ones, Raze all of the
//table, which is its own.
bool PortKnows(const Game &game, int port)
{
	if (port==PORT_RAZE)
		return true;
	if (port==PORT_REDNUKEM)
		return game.family==REDNECK;
	return (game.family==DUKE||game.family==NAM||game.family==WW2GI)&&!game.razeOnly;
}

//Which base game to load an add-on over, when the add-on does not say:
//Atomic first, as the add-ons of the time were made for it.
int BaseRank(quint32 crc, int family, int port)
{
	if (port==PORT_REDNUKEM)
		return crc==RR?0:crc==RRRA?1:5;
	static const quint32 order[]={DUKE15, DUKEWT, DUKEPP, DUKE13};
	for (int i=0; i<4; i++) {
		if (crc==order[i])
			return i;
	}
	if (family==DUKE)
		return 4;
	if (family==NAM)
		return 5;
	if (family==WW2GI)
		return 6;
	return family==REDNECK?7:9;
}

//One file out of a GRP or a zip, by its name as the archive lists it;
//empty when it is not there or is larger than the limit.
QByteArray EntryData(const QString &path, const QString &entryName, qint64 limit)
{
	QFile file(path);
	char magic[12];
	if (!file.open(QIODevice::ReadOnly)||file.read(magic, 12)!=12)
		return QByteArray();

	if (!memcmp(magic, "KenSilverman", 12)) {
		quint32 count=0;
		if (file.read(reinterpret_cast<char*>(&count), 4)!=4||count>200000)
			return QByteArray();
		QByteArray directory=file.read(qint64(count)*16);
		qint64 offset=16+qint64(count)*16;
		for (quint32 i=0; i<count&&qint64(i)*16+16<=directory.size(); i++) {
			const char *entry=directory.constData()+i*16;
			quint32 size;
			memcpy(&size, entry+12, 4);
			if (QString::fromLatin1(entry, int(qstrnlen(entry, 12))).compare(entryName, Qt::CaseInsensitive)==0) {
				if (qint64(size)>limit||!file.seek(offset))
					return QByteArray();
				return file.read(size);
			}
			offset+=size;
		}
		return QByteArray();
	}

	if (memcmp(magic, "PK\x03\x04", 4))
		return QByteArray();
	mz_zip_archive zip;
	memset(&zip, 0, sizeof(zip));
	zip.m_pRead=ZDLZipReadQFile;
	zip.m_pIO_opaque=&file;
	if (!mz_zip_reader_init(&zip, mz_uint64(file.size()), 0))
		return QByteArray();

	QByteArray out;
	mz_uint count=mz_zip_reader_get_num_files(&zip);
	for (mz_uint i=0; i<count&&i<200000; i++) {
		char name[1024];
		if (!mz_zip_reader_get_filename(&zip, i, name, sizeof(name))||QString::fromUtf8(name).replace('\\', '/').compare(entryName, Qt::CaseInsensitive)!=0)
			continue;
		mz_zip_archive_file_stat stat;
		if (mz_zip_reader_file_stat(&zip, i, &stat)&&qint64(stat.m_uncomp_size)<=limit) {
			size_t size=0;
			void *data=mz_zip_reader_extract_to_heap(&zip, i, &size, 0);
			if (data) {
				out=QByteArray(static_cast<const char*>(data), int(size));
				mz_free(data);
			}
		}
		break;
	}
	mz_zip_reader_end(&zip);
	return out;
}

//An episode name in capitals, as the scripts write them, made readable:
//"PLUG AND PRAY" becomes "Plug and Pray".
QString TitleCase(const QString &text)
{
	static const char *const small[]={"a", "an", "and", "at", "for", "in", "of", "on", "or", "the", "to", NULL};
	QStringList words=text.toLower().split(' ', Qt::SkipEmptyParts);
	for (int i=0; i<words.size(); i++) {
		bool keep=false;
		for (int j=0; small[j]&&i>0&&!keep; j++)
			keep=words[i]==QString::fromLatin1(small[j]);
		if (!keep)
			words[i][0]=words[i][0].toUpper();
	}
	return words.join(' ');
}

//A game file as the port sees it.
struct PortGame {
	bool valid;
	QString path;
	quint32 crc;
	quint32 dependency;
	int family;
	int rank;
	//From a .grpinfo: the main script it names.
	QString script;
};

//Which game a file is to the port, by size and CRC32 against its table
//and the .grpinfo files beside it; only base games when basesOnly. The
//CRC32 is taken only for a size that could match, and once per file.
PortGame IdentifyForPort(const QString &path, int port, bool basesOnly, QHash<QString, quint32> &crcs)
{
	PortGame game;
	game.valid=false;
	game.path=path;
	game.crc=0;
	game.dependency=0;
	game.family=-1;
	game.rank=99;

	QFileInfo fi(path);
	if (!fi.isFile())
		return game;
	qint64 size=fi.size();
	QList<Custom> custom=CustomGames(fi.absolutePath());

	bool sized=false;
	for (int i=0; GAMES[i].name&&!sized; i++)
		sized=GAMES[i].size==size&&PortKnows(GAMES[i], port)&&(!basesOnly||!GAMES[i].dependency);
	foreach (const Custom &entry, custom)
		sized=sized||(entry.size==size&&(!basesOnly||!entry.dependency));
	if (!sized)
		return game;

	QString key=fi.absoluteFilePath();
	quint32 crc;
	if (crcs.contains(key)) {
		crc=crcs.value(key);
	} else {
		bool ok=false;
		crc=ZDLBuildGames::crcOf(key, &ok);
		if (!ok)
			return game;
		crcs.insert(key, crc);
	}

	for (int i=0; GAMES[i].name; i++) {
		const Game &entry=GAMES[i];
		if (entry.size==size&&entry.crc==crc&&PortKnows(entry, port)&&(!basesOnly||!entry.dependency)) {
			game.valid=true;
			game.crc=crc;
			game.dependency=entry.dependency;
			game.family=entry.family;
			game.rank=BaseRank(crc, entry.family, port);
			return game;
		}
	}
	foreach (const Custom &entry, custom) {
		if (entry.size==size&&entry.crc==crc&&(!basesOnly||!entry.dependency)) {
			game.valid=true;
			game.crc=crc;
			game.dependency=entry.dependency;
			game.family=entry.family;
			game.rank=BaseRank(crc, entry.family, port)+10;
			game.script=entry.script;
			return game;
		}
	}
	return game;
}

//Duke's own episodes, which an add-on's scripts often list before its own.
bool IsDukeEpisode(const QString &title)
{
	static const char *const own[]={"L.A. MELTDOWN", "LUNAR APOCALYPSE", "SHRAPNEL CITY", "THE BIRTH", "ALIEN WORLD ORDER", NULL};
	for (int i=0; own[i]; i++) {
		if (title.compare(QString::fromLatin1(own[i]), Qt::CaseInsensitive)==0)
			return true;
	}
	return false;
}

//The episodes a script names with definevolumename, by their number; the
//first naming of a number counts.
void ReadEpisodes(const QByteArray &text, QMap<int, QString> &episodes)
{
	static const QRegularExpression volume("^\\s*definevolumename\\s+(\\d+)\\s+(.+)$", QRegularExpression::CaseInsensitiveOption);
	foreach (QByteArray line, text.split('\n')) {
		int comment=line.indexOf("//");
		if (comment>=0)
			line.truncate(comment);
		QRegularExpressionMatch m=volume.match(QString::fromLatin1(line));
		if (!m.hasMatch())
			continue;
		QString title=m.captured(2).simplified();
		int number=m.captured(1).toInt();
		if (!title.isEmpty()&&!episodes.contains(number))
			episodes.insert(number, title);
	}
}

//A name for an add-on or a mod by the episodes its scripts name: its first
//episode, when that is its own; the name it came with when it keeps
//Duke's episodes first and adds its own after them. Empty without an
//episode of its own.
QString TitleFromEpisodes(const QMap<int, QString> &episodes, const QString &fallback)
{
	bool own=false;
	foreach (const QString &title, episodes)
		own=own||!IsDukeEpisode(title);
	if (!own)
		return QString();
	return IsDukeEpisode(episodes.first())?fallback:TitleCase(episodes.first());
}

//Where a script comes in the reading for episodes: USER.CON at the top,
//the other scripts at the top, USER.CON further down, the rest.
int ScriptOrder(const QString &name)
{
	bool top=!name.contains('/');
	bool user=QFileInfo(name).fileName().compare("USER.CON", Qt::CaseInsensitive)==0;
	return top?(user?0:1):(user?2:3);
}

bool SameFolder(const QString &a, const QString &b)
{
#if defined(Q_OS_WIN)
	return QDir::cleanPath(a).compare(QDir::cleanPath(b), Qt::CaseInsensitive)==0;
#else
	return QDir::cleanPath(a)==QDir::cleanPath(b);
#endif
}

}

bool ZDLBuildGames::isCandidate(const QString &ext)
{
	QString e=ext.toLower();
	return e=="grp"||e=="rff"||e=="dat"||e=="ssi";
}

bool ZDLBuildGames::sizeKnown(qint64 size, const QString &folder)
{
	for (int i=0; GAMES[i].name; i++) {
		if (GAMES[i].size==size)
			return true;
	}
	foreach (const Custom &game, CustomGames(folder)) {
		if (game.size==size)
			return true;
	}
	return false;
}

ZDLBuildGames::Match ZDLBuildGames::bySizeCrc(qint64 size, quint32 crc, const QString &folder)
{
	QList<Custom> custom=CustomGames(folder);
	for (int i=0; GAMES[i].name; i++) {
		if (GAMES[i].size==size&&GAMES[i].crc==crc)
			return MakeMatch(GAMES[i].name, GAMES[i].family, GAMES[i].dependency, "its size and CRC32, as Raze and EDuke32 tell games apart", NULL, custom);
	}
	foreach (const Custom &game, custom) {
		if (game.size==size&&game.crc==crc)
			return MakeMatch(game.name, game.family, game.dependency, "its size and CRC32, by a .grpinfo file beside it", NULL, custom);
	}
	return Match();
}

ZDLBuildGames::Match ZDLBuildGames::byContents(const QString &file)
{
	const ContentRule *rule=ContentRuleFor(ZipEntries(file));
	if (!rule)
		return Match();
	return MakeMatch(rule->name, rule->family, rule->dependency, rule->raze?"the files it holds, by Raze's rules":"the files it holds", rule->runsOn, QList<Custom>());
}

ZDLBuildGames::Match ZDLBuildGames::byName(const QString &file)
{
	QFileInfo fi(file);
	QString name=fi.fileName().toLower();
	for (int i=0; NAME_RULES[i].file; i++) {
		const NameRule &rule=NAME_RULES[i];
		if (name==rule.file&&(!rule.size||fi.size()==rule.size))
			return MakeMatch(rule.name, rule.family, rule.dependency, rule.size?"its file name and size":"its file name", rule.runsOn, QList<Custom>());
	}
	return Match();
}

bool ZDLBuildGames::isBuildGameFile(const QString &path)
{
	static QHash<QString, bool> known;
	QString key=QDir::cleanPath(path);
	QHash<QString, bool>::const_iterator found=known.constFind(key);
	if (found!=known.constEnd())
		return found.value();

	QFileInfo fi(path);
	QString ext=fi.suffix().toLower();
	bool build;
	if (fi.isDir())
		build=true;
	else if (ext=="wad"||ext=="iwad"||ext=="ipk3"||ext=="ipk7"||ext=="pk3"||ext=="pk7"||ext=="pke"||ext=="pkz"||ext=="p7z"||ext=="7z"||ext=="deh"||ext=="bex"||ext=="lmp")
		build=false;
	else if (ext=="zip")
		build=byContents(path).valid()||byScripts(path).valid();
	else
		build=true;
	//A zip that is not there, on a drive not mounted yet, is told again
	//once it is back.
	if (fi.exists())
		known.insert(key, build);
	return build;
}

bool ZDLBuildGames::isFamily(const QString &family)
{
	return familyOrder(family)<99;
}

int ZDLBuildGames::familyOrder(const QString &family)
{
	for (int i=0; i<FAMILY_COUNT; i++) {
		if (family==FAMILY_NAMES[i])
			return 10+i;
	}
	return 99;
}

//Launching a Build game asks for the CRC32 of the game and of every base
//game of a known size around it and in the library, hundreds of megabytes
//read whole, and every Launch and Show command line asked again, as did
//File information and Find installed for theirs. Each file's is kept while
//uZDL runs, by its path, for as long as the file keeps its size and time.
struct KeptCrc {
	qint64 size;
	QDateTime modified;
	quint32 crc;
};

static QHash<QString, KeptCrc> &KeptCrcs()
{
	static QHash<QString, KeptCrc> kept;
	return kept;
}

bool ZDLBuildGames::keptCrc(const QString &file, quint32 &crc)
{
	QFileInfo fi(file);
	QHash<QString, KeptCrc>::const_iterator found=KeptCrcs().constFind(fi.absoluteFilePath());
	if (found==KeptCrcs().constEnd()||found->size!=fi.size()||found->modified!=fi.lastModified())
		return false;
	crc=found->crc;
	return true;
}

void ZDLBuildGames::keepCrc(const QString &file, quint32 crc)
{
	QFileInfo fi(file);
	KeptCrc entry;
	entry.size=fi.size();
	entry.modified=fi.lastModified();
	entry.crc=crc;
	KeptCrcs().insert(fi.absoluteFilePath(), entry);
}

quint32 ZDLBuildGames::crcOf(const QString &file, bool *ok)
{
	if (ok)
		*ok=false;
	quint32 kept;
	if (keptCrc(file, kept)) {
		if (ok)
			*ok=true;
		return kept;
	}

	QFile f(file);
	if (!f.open(QIODevice::ReadOnly))
		return 0;

	mz_ulong crc=MZ_CRC32_INIT;
	QByteArray buffer(1<<20, 0);
	qint64 length;
	while ((length=f.read(buffer.data(), buffer.size()))>0)
		crc=mz_crc32(crc, reinterpret_cast<const unsigned char*>(buffer.constData()), size_t(length));
	bool whole=f.atEnd();
	if (ok)
		*ok=whole;
	if (whole)
		keepCrc(file, quint32(crc));
	return quint32(crc);
}

QList<QPair<QString, qint64> > ZDLBuildGames::grpEntries(const QString &file)
{
	QList<QPair<QString, qint64> > entries;
	QFile f(file);
	if (!f.open(QIODevice::ReadOnly))
		return entries;

	char magic[12];
	quint32 count=0;
	if (f.read(magic, 12)!=12||memcmp(magic, "KenSilverman", 12)||f.read(reinterpret_cast<char*>(&count), 4)!=4)
		return entries;
	if (count>200000)
		return entries;

	QByteArray directory=f.read(qint64(count)*16);
	for (quint32 i=0; i<count&&qint64(i)*16+16<=directory.size(); i++) {
		const char *entry=directory.constData()+i*16;
		quint32 size;
		memcpy(&size, entry+12, 4);
		entries<<qMakePair(QString::fromLatin1(entry, int(qstrnlen(entry, 12))), qint64(size));
	}
	return entries;
}

QStringList ZDLBuildGames::entryNames(const QString &file)
{
	QStringList names=ZipEntries(file);
	if (names.isEmpty()) {
		QList<QPair<QString, qint64> > entries=grpEntries(file);
		for (int i=0; i<entries.size(); i++)
			names<<entries[i].first.toUpper();
	}
	return names;
}

ZDLBuildGames::Match ZDLBuildGames::byFolder(const QString &path)
{
	QFileInfo fi(path);
	bool dir=fi.isDir();
	const FolderRule *rule=FolderGame(dir?fi.absoluteFilePath():fi.absolutePath());
	if (!rule)
		return Match();

	//A file speaks for the folder when it is one of the game's own: one the
	//rule names, or its tiles, data, maps, scripts or definitions.
	if (!dir) {
		QString name=fi.fileName().toUpper();
		QString ext=fi.suffix().toUpper();
		bool own=ext=="ART"||ext=="DAT"||ext=="MAP"||ext=="CON"||ext=="DEF";
		for (int j=0; rule->files[j]&&!own; j++)
			own=name==QString::fromLatin1(rule->files[j]);
		if (!own)
			return Match();
	}
	QString how=rule->buildGdx?"the files %1, as BuildGDX tells the game":"the files %1";
	return MakeMatch(rule->name, rule->family, 0, how.arg(dir?"it holds":"in its folder"), rule->runsOn, QList<Custom>());
}

QString ZDLBuildGames::folderGameFile(const QString &path)
{
	QFileInfo fi(path);
	QString folder=fi.isDir()?fi.absoluteFilePath():fi.absolutePath();
	if (!FolderGame(folder))
		return QString();
	QString tables=FindCaseless(folder, "TABLES.DAT");
	return tables.isEmpty()?fi.absoluteFilePath():QFileInfo(tables).absoluteFilePath();
}

QString ZDLBuildGames::buildGdxGame(const QString &path)
{
	QFileInfo fi(path);
	QString folder=fi.isDir()?fi.absoluteFilePath():fi.absolutePath();
	const FolderRule *rule=FolderGame(folder);
	if (rule&&rule->buildGdx)
		return QString::fromLatin1(rule->buildGdx);

	//The chosen file first, when it is a game's main file, so that NAM.GRP
	//beside DUKE3D.GRP starts NAM; then whatever main file the folder has.
	QString chosen=fi.isDir()?QString():fi.fileName();
	for (int pass=0; pass<2; pass++) {
		for (int i=0; GDX_MAIN[i].file; i++) {
			QString name=QString::fromLatin1(GDX_MAIN[i].file);
			QString candidate;
			if (pass==0)
				candidate=chosen.compare(name, Qt::CaseInsensitive)==0?fi.absoluteFilePath():QString();
			else
				candidate=FindCaseless(folder, name);
			if (candidate.isEmpty())
				continue;
			if (GDX_MAIN[i].size&&QFileInfo(candidate).size()!=GDX_MAIN[i].size)
				continue;
			return QString::fromLatin1(GDX_MAIN[i].game);
		}
	}
	return QString();
}

//The base games at hand for a file: in the folder it is in, and elsewhere
//in the library, the files of the IWAD list.
static void BasesAround(const QString &folder, const QString &self, const QStringList &library, int port, QHash<QString, quint32> &crcs, QList<PortGame> &here, QList<PortGame> &elsewhere)
{
	foreach (const QFileInfo &entry, QDir(folder).entryInfoList(QDir::Files)) {
		if (SameFolder(entry.absoluteFilePath(), self))
			continue;
		PortGame game=IdentifyForPort(entry.absoluteFilePath(), port, true, crcs);
		if (game.valid)
			here<<game;
	}
	foreach (const QString &path, library) {
		QFileInfo entry(path);
		if (!entry.isFile()||SameFolder(entry.absolutePath(), folder))
			continue;
		PortGame game=IdentifyForPort(entry.absoluteFilePath(), port, true, crcs);
		if (game.valid)
			elsewhere<<game;
	}
}

//The base game for a script picked as the game, a mod's above all: beside
//it, in the two folders above, or elsewhere in the library, nearest first
//and by rank within each, Atomic first for EDuke32 and Raze, Redneck
//Rampage for Rednukem. Empty when there is none.
static QString BaseFor(const QString &file, const QStringList &library, int port)
{
	QFileInfo fi(file);
	QHash<QString, quint32> crcs;
	QList<PortGame> here, elsewhere, above;
	BasesAround(fi.absolutePath(), fi.absoluteFilePath(), library, port, crcs, here, elsewhere);
	QDir dir(fi.absolutePath());
	for (int level=0; level<2&&dir.cdUp(); level++) {
		foreach (const QFileInfo &entry, dir.entryInfoList(QDir::Files)) {
			PortGame game=IdentifyForPort(entry.absoluteFilePath(), port, true, crcs);
			if (game.valid)
				above<<game;
		}
	}
	for (int pass=0; pass<3; pass++) {
		const QList<PortGame> &list=pass==0?here:pass==1?above:elsewhere;
		const PortGame *best=NULL;
		for (int i=0; i<list.size(); i++) {
			if (list[i].rank<7&&(!best||list[i].rank<best->rank))
				best=&list[i];
		}
		if (best)
			return best->path;
	}
	return QString();
}

//The add-on's main script, where the port would not find it by itself: the
//one its .grpinfo names, or one of the known add-ons' among its files.
static QString AddonScript(const QString &file, const QString &named, bool raze)
{
	if (!named.isEmpty())
		return named;
	QFileInfo fi(file);
	QStringList names;
	if (fi.isDir()) {
		foreach (const QString &entry, QDir(file).entryList(QDir::Files))
			names<<entry.toUpper();
	} else {
		names=ZDLBuildGames::entryNames(file);
	}
	//Raze's own script first, which an add-on made for every port carries
	//beside the others.
	if (raze&&names.contains("RAZE.CON"))
		return "RAZE.CON";
	for (int i=0; ADDON_SCRIPTS[i]; i++) {
		if (names.contains(QString::fromLatin1(ADDON_SCRIPTS[i])))
			return QString::fromLatin1(ADDON_SCRIPTS[i]);
	}
	return QString();
}

ZDLBuildGames::DukeLaunch ZDLBuildGames::forDukePorts(const QString &file, const QStringList &library, bool redneck)
{
	DukeLaunch launch;
	QFileInfo fi(file);
	QString folder=fi.absolutePath();
	int port=redneck?PORT_REDNUKEM:PORT_EDUKE32;
	QHash<QString, quint32> crcs;
	PortGame self=IdentifyForPort(fi.absoluteFilePath(), port, false, crcs);
	QList<PortGame> here, elsewhere;
	BasesAround(folder, fi.absoluteFilePath(), library, port, crcs, here, elsewhere);

	//A game the port knows is picked by its own name, once the port can
	//find the base game an add-on needs: beside it, or in the folder of
	//the library's copy, which is then searched too.
	const PortGame *base=NULL;
	if (self.valid&&self.dependency) {
		for (int i=0; i<here.size()&&!base; i++)
			base=here[i].crc==self.dependency?&here[i]:NULL;
		for (int i=0; i<elsewhere.size()&&!base; i++)
			base=elsewhere[i].crc==self.dependency?&elsewhere[i]:NULL;
	}
	if (self.valid&&(!self.dependency||base)) {
		launch.gameGrp=fi.fileName();
		if (base&&!SameFolder(QFileInfo(base->path).absolutePath(), folder))
			launch.folders<<QFileInfo(base->path).absolutePath();
		return launch;
	}

	//Any other file the port does not pick when it finds a game it knows:
	//it starts that game instead. So the file is loaded with -g over a base
	//game picked by name, the one beside it first. A total conversion,
	//which needs none, only takes the one beside it, to keep the port from
	//starting a game of its own choosing; with none, the file is named as
	//the game as well, which the port takes when it finds no other.
	Match named=byName(file);
	bool conversion=named.valid()&&named.family==QString::fromLatin1(FAMILY_NAMES[CONVERSIONS]);
	for (int i=0; i<here.size(); i++) {
		if (!base||here[i].rank<base->rank)
			base=&here[i];
	}
	for (int i=0; i<elsewhere.size()&&!conversion&&!here.size(); i++) {
		if (!base||elsewhere[i].rank<base->rank)
			base=&elsewhere[i];
	}
	if (base) {
		launch.gameGrp=QFileInfo(base->path).fileName();
		if (!SameFolder(QFileInfo(base->path).absolutePath(), folder))
			launch.folders<<QFileInfo(base->path).absolutePath();
	} else {
		launch.gameGrp=fi.fileName();
	}
	launch.overlay=fi.absoluteFilePath();
	launch.script=AddonScript(file, self.script, false);
	return launch;
}

namespace {
QString BaseNear(const QString &file, const QStringList &library, quint32 dependency, int family);

//The first episode a Blood INI defines, its lines in the match's first
//group; no match for an INI that defines none, which no add-on's is.
QRegularExpressionMatch FirstEpisode(const QString &text)
{
	static const QRegularExpression episode("^\\s*\\[Episode1\\]\\s*$((?:(?!^\\s*\\[)[\\s\\S])*)", QRegularExpression::MultilineOption|QRegularExpression::CaseInsensitiveOption);
	return episode.match(text);
}
}

QString ZDLBuildGames::looseAddonBase(const QString &file, const QStringList &library)
{
	const LooseAddon *addon=LooseAddonFor(file);
	if (!addon)
		return QString();
	return BaseNear(file, library, addon->dependency, addon->family);
}

QString ZDLBuildGames::bloodAddonBase(const QString &file, const QStringList &library)
{
	if (!byBloodIni(file).valid())
		return QString();
	return BaseNear(file, library, BLOOD_OUWB, BLOOD);
}

ZDLBuildGames::Match ZDLBuildGames::byBloodIni(const QString &file)
{
	//Blood's own INI is Blood itself, and Cryptic Passage's is told by the
	//art beside it; any other with a first episode is an add-on, as NBlood
	//takes the INIs it offers.
	QFileInfo fi(file);
	if (!fi.isFile()||fi.suffix().compare("ini", Qt::CaseInsensitive)!=0||fi.fileName().compare("BLOOD.INI", Qt::CaseInsensitive)==0||fi.size()>4*1024*1024)
		return Match();
	QFile ini(file);
	if (!ini.open(QIODevice::ReadOnly))
		return Match();
	QString text=QString::fromLatin1(ini.readAll());
	QRegularExpressionMatch episode=FirstEpisode(text);
	if (!episode.hasMatch())
		return Match();

	//Named after its folder when it has one of its own, as add-ons are
	//shipped; in Blood's own folder, after its first episode.
	QString title=fi.absoluteDir().dirName();
	if (!FindCaseless(fi.absolutePath(), "BLOOD.RFF").isEmpty()||title.isEmpty()) {
		QRegularExpressionMatch named=QRegularExpression("^\\s*Title\\s*=\\s*(.*?)\\s*$", QRegularExpression::MultilineOption|QRegularExpression::CaseInsensitiveOption).match(episode.captured(1));
		title=named.hasMatch()&&!named.captured(1).isEmpty()?named.captured(1):fi.completeBaseName();
	}
	return MakeMatch("Blood add-on: "+title, BLOOD, BLOOD_OUWB, "its INI, which defines episodes of its own", "NBlood, NotBlood or BuildGDX", QList<Custom>());
}

QString ZDLBuildGames::bloodModIni(const QString &folder)
{
	QString found;
	foreach (const QFileInfo &entry, QDir(folder).entryInfoList(QDir::Files)) {
		if (entry.suffix().compare("ini", Qt::CaseInsensitive)!=0)
			continue;
		if (!byBloodIni(entry.absoluteFilePath()).valid()&&!byLooseFiles(entry.absoluteFilePath()).valid())
			continue;
		//More than one: which to play is the user's to say.
		if (!found.isEmpty())
			return QString();
		found=entry.absoluteFilePath();
	}
	return found;
}

namespace {

//The files of a Blood RFF, each its name and its kind, in capitals: E1M1
//and MAP. Empty for any other file.
QList<QPair<QString, QString> > RffEntries(const QString &file)
{
	QList<QPair<QString, QString> > entries;
	QFile f(file);
	if (!f.open(QIODevice::ReadOnly))
		return entries;

	//The header: the mark, the version, where the directory is and how
	//many files it lists. From version 3 on the directory is encrypted, as
	//NBlood's resource.cpp undoes it.
	char header[16];
	if (f.read(header, 16)!=16||memcmp(header, "RFF\x1a", 4))
		return entries;
	quint16 version;
	quint32 offset, count;
	memcpy(&version, header+4, 2);
	memcpy(&offset, header+8, 4);
	memcpy(&count, header+12, 4);
	if (count==0||count>100000||!f.seek(offset))
		return entries;
	QByteArray directory=f.read(qint64(count)*48);
	if (directory.size()!=qint64(count)*48)
		return entries;
	if ((version&0xff00)==0x300) {
		char *data=directory.data();
		quint16 key=quint16(offset+(version&0xff)*offset);
		for (int i=0; i<directory.size(); i++, key++)
			data[i]=char(data[i]^(key>>1));
	}

	//Each entry has the kind of its file at 33, three letters, and its
	//name at 36, eight.
	for (quint32 i=0; i<count; i++) {
		const char *entry=directory.constData()+i*48;
		entries<<qMakePair(QString::fromLatin1(entry+36, int(qstrnlen(entry+36, 8))).toUpper(),
			QString::fromLatin1(entry+33, int(qstrnlen(entry+33, 3))).toUpper());
	}
	return entries;
}

}

int ZDLBuildGames::rffRoles(const QString &file)
{
	QSet<QString> kinds;
	QList<QPair<QString, QString> > entries=RffEntries(file);
	for (int i=0; i<entries.size(); i++)
		kinds<<entries[i].second;
	int roles=0;
	if (kinds.contains("SEQ")&&kinds.contains("QAV"))
		roles|=RFF_GAME;
	if (kinds.contains("SFX")&&kinds.contains("RAW"))
		roles|=RFF_SOUNDS;
	return roles;
}

ZDLBuildGames::BloodAddon ZDLBuildGames::bloodAddonFiles(const QString &ini)
{
	//Not for Blood's own INI, beside which a BLOOD.DEF is the one NBlood
	//loads anyway.
	BloodAddon addon;
	if (!byBloodIni(ini).valid())
		return addon;
	QFileInfo fi(ini);
	addon.def=FindCaseless(fi.absolutePath(), fi.completeBaseName()+".DEF");
	if (!FindCaseless(fi.absolutePath(), "BLOOD.RFF").isEmpty())
		return addon;

	//Blood's own names need no switch: NBlood finds the add-on's files by
	//them first, since its folder is named after Blood's and so searched
	//before it. More than one of a role leaves which to the user, who can
	//put the one in the mods list.
	QStringList games, sounds;
	foreach (const QFileInfo &entry, QDir(fi.absolutePath()).entryInfoList(QDir::Files)) {
		QString name=entry.fileName();
		if (entry.suffix().compare("rff", Qt::CaseInsensitive)!=0||name.compare("BLOOD.RFF", Qt::CaseInsensitive)==0||name.compare("SOUNDS.RFF", Qt::CaseInsensitive)==0||name.compare("GUI.RFF", Qt::CaseInsensitive)==0)
			continue;
		int roles=rffRoles(entry.absoluteFilePath());
		if (roles&RFF_GAME)
			games<<entry.absoluteFilePath();
		if (roles&RFF_SOUNDS)
			sounds<<entry.absoluteFilePath();
	}
	if (games.size()==1)
		addon.gameRff=games.first();
	if (sounds.size()==1)
		addon.soundRff=sounds.first();
	return addon;
}

namespace {

//A file of a zip, under the folder it is played from: its path there, its
//size, and its place in the zip.
struct ZipAddonFile {
	QString path;
	qint64 size;
	mz_uint index;
};

//What a zip holds to unpack, kept while uZDL runs for as long as the zip
//keeps its size and time: the folder in it that holds the mod, which may be
//the zip's top, nothing; for NBlood, an add-on's INI under that; and the
//files under it. Not valid for a zip that cannot be unpacked whole.
struct ZipAddon {
	qint64 size;
	QDateTime modified;
	bool valid;
	QString root;
	QString ini;
	QList<ZipAddonFile> files;
	ZipAddon(): size(0), valid(false) {}
};

//Whether a file at the top of a zip, beside the folder that holds the mod,
//only comes with it, read by people rather than ports: a text or a picture,
//or what Windows and macOS leave in folders.
bool Companion(const QString &name)
{
	static const char *const kinds[]={"txt", "md", "nfo", "diz", "doc", "docx", "rtf", "pdf", "htm", "html", "url",
		"jpg", "jpeg", "png", "gif", "bmp", "webp", NULL};
	QString lower=name.toLower();
	if (lower=="desktop.ini"||lower=="thumbs.db"||lower==".ds_store")
		return true;
	QString ext=lower.section('.', -1);
	if (ext==lower)
		return false;
	for (int i=0; kinds[i]; i++) {
		if (ext==kinds[i])
			return true;
	}
	return false;
}

//The folder in a zip that holds all of it, its companions aside, through any
//folders that hold only one more. Empty for a zip with files the ports read
//at its top, more than one folder there, or nothing but companions in it;
//and macOS's __MACOSX folder is no folder of the mod's.
QString ModFolder(const QList<ZipAddonFile> &files)
{
	QString root;
	for (;;) {
		QSet<QString> folders;
		bool loose=false;
		foreach (const ZipAddonFile &file, files) {
			if (!file.path.startsWith(root))
				continue;
			QString rest=file.path.mid(root.size());
			int slash=rest.indexOf('/');
			if (slash<0)
				loose=loose||!Companion(rest);
			else if (!root.isEmpty()||rest.left(slash).compare("__MACOSX", Qt::CaseInsensitive)!=0)
				folders.insert(rest.left(slash+1));
		}
		if (loose||folders.size()!=1)
			break;
		root+=*folders.constBegin();
	}
	foreach (const ZipAddonFile &file, files) {
		if (!root.isEmpty()&&file.path.startsWith(root)&&!Companion(file.path.section('/', -1)))
			return root;
	}
	return QString();
}

//Whether a path in a zip, unpacked, stays inside the folder it goes to:
//relative, with no way up out of it, and none of the colons Windows reads as
//a drive or a stream.
bool StaysInside(const QString &path)
{
	if (path.isEmpty()||path.startsWith('/')||path.contains(':'))
		return false;
	foreach (const QString &part, path.split('/')) {
		if (part.isEmpty()||part=="."||part=="..")
			return false;
	}
	return true;
}

//Of the INIs side by side that define episodes, the one an add-on is played
//by, whatever its name: the only one, or the only one beside the base
//game's own INI, which NBlood reads only when told no other. Any more leave
//which to play to the user, as two in a folder do.
QString OneIni(const QStringList &found)
{
	if (found.size()==1)
		return found.first();
	QStringList own;
	foreach (const QString &ini, found) {
		if (ini.section('/', -1).compare("BLOOD.INI", Qt::CaseInsensitive)!=0)
			own<<ini;
	}
	return own.size()==1?own.first():QString();
}

//The INI that defines episodes at the top of the folders under folder that
//hold any, by the same rule as in a zip; empty when there is none, or no
//one. Up to 20000 files are looked at.
QString FolderAddonIni(const QString &folder)
{
	QMap<int, QStringList> inis;
	QDir base(folder);
	int budget=20000;
	QDirIterator it(folder, QDir::Files, QDirIterator::Subdirectories);
	while (it.hasNext()&&budget-->0) {
		QString path=it.next();
		if (path.endsWith(".ini", Qt::CaseInsensitive)&&it.fileInfo().size()<=4*1024*1024)
			inis[int(base.relativeFilePath(path).count('/'))]<<path;
	}
	for (QMap<int, QStringList>::const_iterator depth=inis.constBegin(); depth!=inis.constEnd(); ++depth) {
		QStringList found;
		foreach (const QString &path, depth.value()) {
			QFile file(path);
			if (file.open(QIODevice::ReadOnly)&&FirstEpisode(QString::fromLatin1(file.readAll())).hasMatch())
				found<<path;
		}
		if (!found.isEmpty())
			return OneIni(found);
	}
	return QString();
}

ZipAddon ReadZipAddon(const QString &zip, bool bloodAddons)
{
	ZipAddon addon;
	ZDLZipReader reader(zip);
	if (!reader.isOpen())
		return addon;
	mz_zip_archive *archive=reader.archive();
	mz_uint count=mz_zip_reader_get_num_files(archive);
	if (count>200000)
		return addon;

	//Every file by its path, and the INIs among them by how deep they lie.
	QList<ZipAddonFile> files;
	QMap<int, QList<int> > inis;
	for (mz_uint i=0; i<count; i++) {
		mz_zip_archive_file_stat stat;
		if (!mz_zip_reader_file_stat(archive, i, &stat)||stat.m_is_directory)
			continue;
		ZipAddonFile file;
		file.path=QString::fromUtf8(stat.m_filename).replace('\\', '/');
		file.size=qint64(stat.m_uncomp_size);
		file.index=i;
		if (bloodAddons&&file.path.endsWith(".ini", Qt::CaseInsensitive)&&file.size<=4*1024*1024)
			inis[int(file.path.count('/'))]<<int(files.size());
		files<<file;
	}

	//For NBlood, an add-on's INI is the one that defines episodes at the top
	//of the folders that hold any, not those further down. See OneIni for
	//two side by side.
	QString ini;
	for (QMap<int, QList<int> >::const_iterator depth=inis.constBegin(); depth!=inis.constEnd(); ++depth) {
		QStringList found;
		foreach (int at, depth.value()) {
			size_t size=0;
			void *data=mz_zip_reader_extract_to_heap(archive, files[at].index, &size, 0);
			if (!data)
				continue;
			QString text=QString::fromLatin1(static_cast<const char*>(data), qsizetype(size));
			mz_free(data);
			if (FirstEpisode(text).hasMatch())
				found<<files[at].path;
		}
		if (found.isEmpty())
			continue;
		ini=OneIni(found);
		break;
	}

	//The folder it is played from: the INI's, or else the one that holds
	//all of the zip, or else the zip's top. Two INIs side by side leave
	//which to play to the user, as they do in a folder in the list.
	QString root=ini.isEmpty()?ModFolder(files):ini.left(ini.lastIndexOf('/')+1);

	//All that is under it, which has to unpack whole: a file that is
	//encrypted, packed in a way miniz cannot undo, or would land outside the
	//folder leaves the zip to be played as it is, as does a zip with nothing
	//in it. What macOS leaves in a zip is no part of it.
	foreach (const ZipAddonFile &file, files) {
		if (!file.path.startsWith(root))
			continue;
		if (root.isEmpty()&&file.path.startsWith("__MACOSX/", Qt::CaseInsensitive))
			continue;
		mz_zip_archive_file_stat stat;
		if (!mz_zip_reader_file_stat(archive, file.index, &stat)||stat.m_is_encrypted||!stat.m_is_supported)
			return addon;
		ZipAddonFile under=file;
		under.path=file.path.mid(root.size());
		if (!StaysInside(under.path))
			return addon;
		addon.files<<under;
	}
	addon.valid=!addon.files.isEmpty();
	addon.root=root;
	addon.ini=ini.mid(root.size());
	return addon;
}

ZipAddon ZipAddonOf(const QFileInfo &fi, bool bloodAddons)
{
	static QHash<QString, ZipAddon> kept;
	QString path=fi.absoluteFilePath();
	QString key=(bloodAddons?"blood|":"|")+path;
	QHash<QString, ZipAddon>::const_iterator found=kept.constFind(key);
	if (found!=kept.constEnd()&&found->size==fi.size()&&found->modified==fi.lastModified())
		return *found;
	ZipAddon addon=ReadZipAddon(path, bloodAddons);
	addon.size=fi.size();
	addon.modified=fi.lastModified();
	kept.insert(key, addon);
	return addon;
}

//A file being unpacked, written as miniz hands it over, with the bytes
//written so far counted and told.
struct Unpacking {
	QSaveFile *file;
	const std::function<bool(qint64)> *progress;
	qint64 done;
	bool stopped;
};

size_t UnpackChunk(void *opaque, mz_uint64 offset, const void *buffer, size_t length)
{
	Q_UNUSED(offset);
	Unpacking *unpacking=static_cast<Unpacking*>(opaque);
	if (unpacking->file->write(static_cast<const char*>(buffer), qint64(length))!=qint64(length))
		return 0;
	unpacking->done+=qint64(length);
	if (*unpacking->progress&&!(*unpacking->progress)(unpacking->done)) {
		unpacking->stopped=true;
		return 0;
	}
	return length;
}

QString DataSize(qint64 bytes)
{
	return QLocale::system().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

}

ZDLBuildGames::ZippedAddon ZDLBuildGames::zippedAddon(const QString &zip, bool bloodAddons)
{
	ZippedAddon addon;
	QFileInfo fi(zip);
	if (fi.suffix().compare("zip", Qt::CaseInsensitive)!=0||!fi.isFile()||fi.completeBaseName().isEmpty())
		return addon;
	ZipAddon contents=ZipAddonOf(fi, bloodAddons);
	if (!contents.valid)
		return addon;

	addon.folder=fi.absoluteDir().filePath(fi.completeBaseName());
	addon.addonFolder=QDir::cleanPath(addon.folder+"/"+contents.root);
	addon.bloodAddon=!contents.ini.isEmpty();

	//What is unpacked is played as the user left it: an add-on NBlood plays
	//by its INI, by the zip's INI while it is there, or else by the one that
	//took its place, as when the zip holds a copy of it at the top and the
	//user took that out.
	QDir folder(addon.addonFolder);
	QString under;
	if (addon.bloodAddon&&QFileInfo(folder.filePath(contents.ini)).isFile()) {
		addon.playFolder=addon.addonFolder;
	} else if (addon.bloodAddon&&folder.exists()) {
		QString ini=FolderAddonIni(addon.addonFolder);
		if (!ini.isEmpty()) {
			addon.playFolder=QFileInfo(ini).absolutePath();
			under=folder.relativeFilePath(addon.playFolder);
			under=under=="."?QString():under+"/";
		}
	}
	foreach (const ZipAddonFile &file, contents.files) {
#if defined(Q_OS_WIN)
		if (!file.path.startsWith(under, Qt::CaseInsensitive))
#else
		if (!file.path.startsWith(under))
#endif
			continue;
		addon.files++;
		if (!QFileInfo::exists(folder.filePath(file.path))) {
			addon.missing<<file.path;
			addon.missingBytes+=file.size;
		}
	}
	//Any other from its folder once any of it is there.
	if (!addon.bloodAddon&&addon.missing.size()<addon.files)
		addon.playFolder=addon.addonFolder;
	return addon;
}

QString ZDLBuildGames::bloodAddonIni(const QString &file)
{
	QFileInfo fi(file);
	QString ini;
	if (fi.isDir()) {
		ini=bloodModIni(fi.absoluteFilePath());
		if (!ini.isEmpty()&&byLooseFiles(ini).valid())
			ini.clear();
	} else if (fi.isFile()&&fi.suffix().compare("zip", Qt::CaseInsensitive)==0) {
		ini=ZipAddonOf(fi, true).ini;
	}
	return ini.section('/', -1);
}

bool ZDLBuildGames::unpackZippedAddon(const QString &zip, bool bloodAddons, const std::function<bool(qint64)> &progress, QString *error)
{
	ZippedAddon addon=zippedAddon(zip, bloodAddons);
	if (addon.unpacked())
		return true;
	QString failure;
	if (!addon.valid())
		failure="it holds nothing uZDL can unpack";

	//Room for it, asked of the drive first rather than run out of half way.
	if (failure.isEmpty()) {
		QString existing=addon.folder;
		while (!QFileInfo::exists(existing)) {
			QString parent=QFileInfo(existing).absolutePath();
			if (parent==existing)
				break;
			existing=parent;
		}
		QStorageInfo drive(existing);
		if (drive.isValid()&&drive.bytesAvailable()>=0&&drive.bytesAvailable()<addon.missingBytes)
			failure=QString("it needs %1 and %2 has %3 free").arg(DataSize(addon.missingBytes), QDir::toNativeSeparators(drive.rootPath()), DataSize(drive.bytesAvailable()));
	}

	ZDLZipReader reader(zip);
	if (failure.isEmpty()&&!reader.isOpen())
		failure="the zip could not be read";

	QSet<QString> missing(addon.missing.begin(), addon.missing.end());
	QDir folder(addon.addonFolder);
	Unpacking unpacking={NULL, &progress, 0, false};
	ZipAddon contents=ZipAddonOf(QFileInfo(zip), bloodAddons);
	for (int i=0; i<contents.files.size()&&failure.isEmpty(); i++) {
		const ZipAddonFile &file=contents.files[i];
		if (!missing.contains(file.path))
			continue;
		QString target=folder.filePath(file.path);
		QSaveFile out(target);
		if (!QDir().mkpath(QFileInfo(target).absolutePath())||!out.open(QIODevice::WriteOnly)) {
			failure=QString("%1 could not be written").arg(QDir::toNativeSeparators(target));
			break;
		}
		unpacking.file=&out;
		if (!mz_zip_reader_extract_to_callback(reader.archive(), file.index, UnpackChunk, &unpacking, 0)) {
			out.cancelWriting();
			failure=unpacking.stopped?QString("it was stopped"):QString("%1 in it could not be unpacked").arg(file.path);
			break;
		}
		if (!out.commit())
			failure=QString("%1 could not be written").arg(QDir::toNativeSeparators(target));
	}
	if (!failure.isEmpty()&&error)
		*error=failure;
	return failure.isEmpty();
}

QStringList ZDLBuildGames::mapNames(const QString &path)
{
	QStringList names;
	QFileInfo fi(path);
	QString ext=fi.suffix().toLower();

	//A folder's own maps, loose: a mod's, or a game's that comes as one.
	QString folder;
	if (fi.isDir())
		folder=fi.absoluteFilePath();
	else if (ext=="con"||byFolder(path).valid())
		folder=fi.absolutePath();
	if (!folder.isEmpty()) {
		foreach (const QFileInfo &entry, QDir(folder).entryInfoList(QStringList()<<"*.map", QDir::Files))
			names<<entry.completeBaseName().toUpper();
		return names;
	}

	//A Blood INI: the maps its episodes list, Map1 = e1m1.
	if (ext=="ini") {
		QFile ini(path);
		if (fi.size()>4*1024*1024||!ini.open(QIODevice::ReadOnly))
			return names;
		static const QRegularExpression map("^\\s*Map\\d+\\s*=\\s*([^\\s;]+)", QRegularExpression::CaseInsensitiveOption);
		bool episode=false;
		foreach (const QString &line, QString::fromLatin1(ini.readAll()).split('\n')) {
			QString trimmed=line.trimmed();
			if (trimmed.startsWith('['))
				episode=trimmed.startsWith("[Episode", Qt::CaseInsensitive);
			QRegularExpressionMatch m=map.match(line);
			if (episode&&m.hasMatch())
				names<<m.captured(1).toUpper();
		}
		return names;
	}

	//Blood's RFF: the files of the kind MAP.
	if (ext=="rff") {
		QList<QPair<QString, QString> > entries=RffEntries(path);
		for (int i=0; i<entries.size(); i++) {
			if (entries[i].second=="MAP")
				names<<entries[i].first;
		}
		return names;
	}

	//A GRP or zip: its .map files, a zip's with the folder they are in.
	foreach (const QString &entry, entryNames(path)) {
		if (entry.endsWith(".MAP"))
			names<<entry.left(entry.size()-4);
	}
	return names;
}

namespace {

//The base game of an add-on: the game it was made for, then any game of
//its family; beside it first each time, then in the two folders above it,
//then elsewhere in the library.
QString BaseNear(const QString &file, const QStringList &library, quint32 dependency, int family)
{
	QFileInfo fi(file);
	QHash<QString, quint32> crcs;
	QList<PortGame> here, elsewhere;
	BasesAround(fi.absolutePath(), fi.absoluteFilePath(), library, PORT_RAZE, crcs, here, elsewhere);

	//An add-on folder inside its game's folder, as Fresh Supply keeps
	//Cryptic Passage in addons\Cryptic Passage: the two folders above it,
	//nearest first, before the rest of the library.
	QList<PortGame> above;
	QDir dir(fi.absolutePath());
	for (int level=0; level<2&&dir.cdUp(); level++) {
		foreach (const QFileInfo &entry, dir.entryInfoList(QDir::Files)) {
			PortGame game=IdentifyForPort(entry.absoluteFilePath(), PORT_RAZE, true, crcs);
			if (game.valid)
				above<<game;
		}
	}
	above<<elsewhere;

	//The game it was made for, then any game of its family: beside it
	//first each time.
	for (int pass=0; pass<4; pass++) {
		const QList<PortGame> &list=pass%2==0?here:above;
		for (int i=0; i<list.size(); i++) {
			if (pass<2?list[i].crc==dependency:list[i].family==family)
				return list[i].path;
		}
	}
	return QString();
}

}

ZDLBuildGames::Match ZDLBuildGames::byLooseFiles(const QString &file)
{
	const LooseAddon *addon=LooseAddonFor(file);
	if (!addon)
		return Match();
	return MakeMatch(addon->name, addon->family, addon->dependency, "its script with the add-on's files beside it", addon->runsOn, QList<Custom>());
}

ZDLBuildGames::RazeLaunch ZDLBuildGames::forRaze(const QString &file, const QStringList &library)
{
	RazeLaunch launch;
	launch.iwad=file;
	QFileInfo fi(file);

	//An add-on of loose files with its base game, Route 66 or Cryptic
	//Passage: Raze's own switch for it, over the base game. Raze reads loose
	//files from the folder of the game it is given, so an add-on kept apart
	//from its base game goes in by -file; with no base game found, Raze's
	//switch names the base game's file for it to look up itself.
	if (const LooseAddon *addon=LooseAddonFor(file)) {
		QString base=looseAddonBase(file, library);
		launch.iwad=base;
		if (!base.isEmpty()&&!SameFolder(QFileInfo(base).absolutePath(), fi.absolutePath()))
			launch.file=fi.absolutePath();
		launch.switches<<QString::fromLatin1(addon->razeSwitch);
		return launch;
	}

	//What is to be loaded over a base game: a folder that is a total
	//conversion, Liquidator unpacked; a conversion Raze's table does not
	//have; an add-on in a form Raze does not know, told by what it holds or
	//by the episodes its scripts name. Anything else Raze picks by itself,
	//or is no Duke game at all, and goes as it is.
	QString overlay;
	Match folderGame=byFolder(file);
	if (folderGame.valid()) {
		if (folderGame.family!=QString::fromLatin1(FAMILY_NAMES[CONVERSIONS]))
			return launch;
		overlay=fi.isDir()?fi.absoluteFilePath():fi.absolutePath();
	} else if (byModScripts(file).valid()) {
		//A mod of loose files picked by its main script: its folder over a
		//Duke game, and that script as the main one.
		QString base=BaseFor(file, library, PORT_RAZE);
		if (base.isEmpty())
			return launch;
		launch.iwad=base;
		launch.file=fi.absolutePath();
		launch.script=fi.fileName();
		return launch;
	} else if (fi.isFile()) {
		QHash<QString, quint32> crcs;
		if (IdentifyForPort(fi.absoluteFilePath(), PORT_RAZE, false, crcs).valid)
			return launch;
		Match named=byName(file);
		const ContentRule *rule=ContentRuleFor(ZipEntries(file));
		if (named.valid()&&named.family==QString::fromLatin1(FAMILY_NAMES[CONVERSIONS]))
			overlay=fi.absoluteFilePath();
		else if (rule&&!rule->raze)
			overlay=fi.absoluteFilePath();
		else if (!rule&&byScripts(file).valid())
			overlay=fi.absoluteFilePath();
	}
	if (overlay.isEmpty())
		return launch;

	//Raze always needs a game of its own to load these over: one of the Duke
	//games, Atomic first, the one beside the file before one elsewhere in
	//the library.
	QHash<QString, quint32> crcs;
	QList<PortGame> here, elsewhere;
	QString folder=fi.isDir()?QFileInfo(overlay).absolutePath():fi.absolutePath();
	BasesAround(folder, fi.absoluteFilePath(), library, PORT_RAZE, crcs, here, elsewhere);
	const PortGame *base=NULL;
	for (int pass=0; pass<2&&!base; pass++) {
		const QList<PortGame> &list=pass==0?here:elsewhere;
		for (int i=0; i<list.size(); i++) {
			if (list[i].rank<7&&(!base||list[i].rank<base->rank))
				base=&list[i];
		}
	}
	if (!base)
		return launch;

	launch.iwad=base->path;
	launch.file=overlay;
	launch.script=AddonScript(overlay, QString(), true);
	return launch;
}

ZDLBuildGames::Match ZDLBuildGames::byScripts(const QString &file)
{
	//A playable add-on has maps, and scripts that name its episodes.
	QStringList names=entryNames(file);
	bool maps=false;
	QStringList scripts;
	foreach (const QString &name, names) {
		QString ext=QFileInfo(name).suffix().toUpper();
		if (ext=="MAP")
			maps=true;
		else if (ext=="CON")
			scripts<<name;
	}
	if (!maps||scripts.isEmpty())
		return Match();

	//USER.CON and the scripts at the top first, where the episodes are
	//named; an add-on can carry dozens more of its own below them.
	std::stable_sort(scripts.begin(), scripts.end(), [](const QString &a, const QString &b) {
		return ScriptOrder(a)<ScriptOrder(b);
	});
	QMap<int, QString> episodes;
	for (int i=0; i<scripts.size()&&i<24; i++)
		ReadEpisodes(EntryData(file, scripts[i], 1024*1024), episodes);
	QString title=TitleFromEpisodes(episodes, QFileInfo(file).completeBaseName().replace('_', ' '));
	if (title.isEmpty())
		return Match();
	return MakeMatch("Duke Nukem 3D add-on: "+title, DUKE, DUKE15, "the episodes of its own its scripts define", NULL, QList<Custom>());
}

ZDLBuildGames::Match ZDLBuildGames::byModScripts(const QString &file)
{
	//The main script of the folder: EDUKE.CON, which EDuke32 takes first,
	//or GAME.CON where there is none.
	QFileInfo fi(file);
	if (!fi.isFile())
		return Match();
	QString folder=fi.absolutePath();
	QString name=fi.fileName().toUpper();
	bool eduke=!FindCaseless(folder, "EDUKE.CON").isEmpty();
	if (!(name=="EDUKE.CON"||(name=="GAME.CON"&&!eduke)))
		return Match();

	//Maps of its own, in the folder or a folder just below it.
	QDir dir(folder);
	bool maps=false;
	foreach (const QFileInfo &entry, dir.entryInfoList(QDir::Files|QDir::Dirs|QDir::NoDotAndDotDot)) {
		if (entry.isDir()) {
			foreach (const QFileInfo &inner, QDir(entry.absoluteFilePath()).entryInfoList(QDir::Files))
				maps=maps||inner.suffix().compare("map", Qt::CaseInsensitive)==0;
		} else {
			maps=maps||entry.suffix().compare("map", Qt::CaseInsensitive)==0;
		}
		if (maps)
			break;
	}
	if (!maps)
		return Match();

	//The episodes its scripts name, USER.CON first.
	QStringList scripts;
	foreach (const QString &entry, dir.entryList(QDir::Files)) {
		if (QFileInfo(entry).suffix().compare("con", Qt::CaseInsensitive)==0)
			scripts<<entry.toUpper();
	}
	std::stable_sort(scripts.begin(), scripts.end(), [](const QString &a, const QString &b) {
		return ScriptOrder(a)<ScriptOrder(b);
	});
	QMap<int, QString> episodes;
	for (int i=0; i<scripts.size()&&i<24; i++) {
		QFile script(FindCaseless(folder, scripts[i]));
		if (script.size()<=1024*1024&&script.open(QIODevice::ReadOnly))
			ReadEpisodes(script.readAll(), episodes);
	}
	QString title=TitleFromEpisodes(episodes, dir.dirName());
	if (title.isEmpty())
		return Match();
	return MakeMatch("Duke Nukem 3D mod: "+title, DUKE, DUKE15, "its main script, in a folder with maps and episodes of its own", "EDuke32", QList<Custom>());
}

QString ZDLBuildGames::modFolderScript(const QString &folder)
{
	if (!QFileInfo(folder).isDir())
		return QString();
	QString script=FindCaseless(folder, "EDUKE.CON");
	if (script.isEmpty())
		script=FindCaseless(folder, "GAME.CON");
	return !script.isEmpty()&&byModScripts(script).valid()?script:QString();
}

QString ZDLBuildGames::scriptBase(const QString &file, const QStringList &library, bool redneck)
{
	return BaseFor(file, library, redneck?PORT_REDNUKEM:PORT_EDUKE32);
}
