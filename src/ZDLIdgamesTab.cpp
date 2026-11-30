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

#include <QtNetwork>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <QDataStream>
#include <QDesktopServices>
#include <QSaveFile>
#include "ZDLIdgamesTab.h"
#include "ZDLPaths.h"
#include "ZDLConfigurationManager.h"
#include "miniz.h"

//Mirrors of the idgames archive. These serve the tree and the listings over
//plain HTTPS, unlike the API, which refuses non-browser clients.
static const char *IDGAMES_MIRRORS[]={
	"https://youfailit.net/pub/idgames",
	"https://ftpmirror1.infania.net/pub/idgames",
	"https://www.gamers.org/pub/idgames",
	NULL
};

//Filling the view with all twenty odd thousand entries costs more than it is
//worth; a search matching this many wants narrowing anyway.
#define MAX_RESULTS 800

//Days after its newest entry that the index is said to be old: some weeks'
//uploads are missing from it by then.
#define INDEX_OLD_DAYS 30

//Cache marker. Bumped when the stored layout changes, so an older file is
//discarded rather than misread.
#define INDEX_CACHE_MAGIC "#uzdl-idgames 2"

//How many days back each entry of the age filter reaches. 0 means no limit.
static const int AGE_DAYS[]={0, 1, 7, 30, 90, 365};

#define COL_NAME 0
#define COL_TITLE 1
#define COL_TYPE 2
#define COL_DATE 3
#define COL_SIZE 4
#define COL_INSTALLED 5

//The kept texts' file starts with this line; the rest is compressed.
#define TEXT_CACHE_MAGIC "#uzdl-idgames-texts 1\n"

//Between one background read and the next: a few a second at most from
//one uZDL, about what a person clicking down the list asks for.
#define READ_PAUSE_MS 300

//The kept texts are written out every so many, so that uZDL ending
//unexpectedly loses little of the reading.
#define TEXTS_SAVE_EVERY 50

#define ENTRY_INDEX_ROLE (Qt::UserRole+1)
//Date and size sort by their real values; comparing the display text would
//order 9 MB after 10 KB and 2026-01 after 2025-12 only by luck.
#define ENTRY_SORT_ROLE  (Qt::UserRole+2)

QString ZDLIdgamesEntry::category() const
{
	int slash=path.indexOf('/');
	return slash>0?path.left(slash):QString("(root)");
}

QString ZDLIdgamesEntry::name() const
{
	int slash=path.lastIndexOf('/');
	return slash>=0?path.mid(slash+1):path;
}

QString ZDLIdgamesEntry::directory() const
{
	int slash=path.lastIndexOf('/');
	return slash>=0?path.left(slash):QString();
}

bool ZDLIdgamesEntry::staging() const
{
	return path.startsWith("newstuff/")||path.startsWith("incoming");
}

//QDir::isEmpty() defaults to AllEntries|NoDotAndDotDot, which excludes hidden
//and system files - a folder holding only a desktop.ini or a .git would be
//reported empty and unpacked into.
static bool DirHasContent(const QDir &dir)
{
	return dir.exists()&&!dir.isEmpty(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System);
}

static bool MarkerMatches(const QDir &dir, const QString &path)
{
	QFile marker(dir.filePath(IDGAMES_INSTALL_MARKER));
	if (!marker.open(QIODevice::ReadOnly|QIODevice::Text))
		return false;

	QString stored=QString::fromUtf8(marker.readAll()).trimmed();
	marker.close();

	return stored==path;
}

//These mirrors answer 200 with an HTML error page when a file is missing,
//which is why parseListing checks what it got rather than the status. A
//description can be written to disk, so it needs the same suspicion.
static bool IsWebPage(const QString &text)
{
	QString head=text.left(200).trimmed().toLower();
	return head.startsWith("<!doctype html")||head.startsWith("<html")||head.startsWith("<?xml");
}

//The upload template's fields that the search goes by: Title, Author, and
//Description, each with the lines that carry it on, indented under it or,
//for a field left empty on its own line, the lines that follow. A text with
//neither a title nor a description, free-form or with an author's name
//alone, is searched whole.
void ZDLIdgamesTab::readTemplate(const QString &text, QString &title, QString &searched)
{
	static const QRegularExpression field("^([A-Za-z][^:]{0,40}?)\\s*:(.*)$");
	QString author, description;
	QString *open=NULL;
	//The field was left empty on its own line: its text follows, indented
	//or not, until a blank line or the next field.
	bool below=false;

	foreach (QString line, text.split('\n')) {
		if (line.endsWith('\r'))
			line.chop(1);
		QString bare=line.trimmed();
		if (open) {
			if (bare.isEmpty()&&open->isEmpty())
				continue;
			bool indented=!bare.isEmpty()&&(line[0]==' '||line[0]=='\t');
			if (indented||(below&&!bare.isEmpty()&&!field.match(line).hasMatch())) {
				*open=open->isEmpty()?bare:*open+" "+bare;
				continue;
			}
		}
		open=NULL;
		QRegularExpressionMatch m=field.match(line);
		if (!m.hasMatch())
			continue;
		QString key=m.captured(1).trimmed().toLower();
		QString value=m.captured(2).trimmed();
		if (key=="title"&&title.isEmpty())
			open=&title;
		else if (key=="author"&&author.isEmpty())
			open=&author;
		else if (key=="description"&&description.isEmpty())
			open=&description;
		if (open) {
			*open=value;
			below=value.isEmpty();
		}
	}

	if (title.isEmpty()&&description.isEmpty())
		searched=text;
	else
		searched=title+"\n"+author+"\n"+description;
}

static QString HumanSize(qint64 bytes)
{
	if (bytes>=1024*1024)
		return QString("%1 MB").arg(bytes/(1024.0*1024.0), 0, 'f', 1);
	return QString("%1 KB").arg(qMax((qint64)1, bytes/1024));
}

//Sorts on the value behind the cell rather than the text drawn in it, so
//clicking the Size or Modified header orders numerically and chronologically.
class ZDLIdgamesItem: public QTreeWidgetItem {
	public:
		ZDLIdgamesItem(QTreeWidget *parent): QTreeWidgetItem(parent) {}

		virtual bool operator<(const QTreeWidgetItem &other) const
		{
			int col=treeWidget()?treeWidget()->sortColumn():COL_NAME;

			if (col==COL_SIZE)
				return data(COL_SIZE, ENTRY_SORT_ROLE).toLongLong()<other.data(COL_SIZE, ENTRY_SORT_ROLE).toLongLong();
			if (col==COL_DATE)
				return data(COL_DATE, ENTRY_SORT_ROLE).toDate()<other.data(COL_DATE, ENTRY_SORT_ROLE).toDate();

			return text(col).compare(other.text(col), Qt::CaseInsensitive)<0;
		}
};

//tinfl handles raw deflate; the gzip wrapper around it has to come off first.
static QByteArray Gunzip(const QByteArray &in)
{
	if (in.size()<18)
		return QByteArray();

	const unsigned char *p=(const unsigned char*)in.constData();
	if (p[0]!=0x1f||p[1]!=0x8b||p[2]!=8)
		return QByteArray();

	int flg=p[3];
	qsizetype pos=10;

	if (flg&4) {															//FEXTRA
		if (pos+2>in.size())
			return QByteArray();
		pos+=2+(p[pos]|(p[pos+1]<<8));
	}
	if (flg&8) { while (pos<in.size()&&p[pos]) pos++; pos++; }				//FNAME
	if (flg&16) { while (pos<in.size()&&p[pos]) pos++; pos++; }				//FCOMMENT
	if (flg&2) pos+=2;														//FHCRC

	//The last 8 bytes are the CRC32 and the uncompressed size, not deflate data.
	if (pos>=in.size()-8)
		return QByteArray();

	size_t out_len=0;
	void *out=tinfl_decompress_mem_to_heap(in.constData()+pos, (size_t)(in.size()-pos-8), &out_len, 0);
	if (!out)
		return QByteArray();

	QByteArray result((const char*)out, (qsizetype)out_len);
	mz_free(out);

	return result;
}

ZDLIdgamesTab::ZDLIdgamesTab(QWidget *parent): ZDLWidget(parent)
{
	LOGDATAO() << "New ZDLIdgamesTab" << Qt::endl;

	nam=new QNetworkAccessManager(this);
	indexAge=NULL;
	indexReply=NULL;
	textReply=NULL;
	fileReply=NULL;
	readReply=NULL;

	detailsIndex=-1;
	queueCurrent=-1;
	queueTotal=0;
	queueDone=0;
	textsLoaded=false;
	textsUnsaved=0;
	readSize=0;
	readListed=0;

	readTimer=new QTimer(this);
	readTimer->setSingleShot(true);

	QVBoxLayout *column=new QVBoxLayout(this);
	column->setSpacing(4);

	QHBoxLayout *topRow=new QHBoxLayout();
	topRow->addWidget(new QLabel("Mirror", this));
	mirrorBox=new QComboBox(this);
	for (int i=0; IDGAMES_MIRRORS[i]; i++)
		mirrorBox->addItem(IDGAMES_MIRRORS[i]);
	mirrorBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	topRow->addWidget(mirrorBox);
	btnUpdate=new QPushButton("Update index", this);
	btnUpdate->setToolTip("Fetch the archive listing from the mirror. About 400 KB; only needed occasionally.");
	topRow->addWidget(btnUpdate);
	column->addLayout(topRow);

	QHBoxLayout *filterRow=new QHBoxLayout();
	filterRow->addWidget(new QLabel("Type", this));
	categoryBox=new QComboBox(this);
	filterRow->addWidget(categoryBox);

	filterRow->addWidget(new QLabel("Added", this));
	ageBox=new QComboBox(this);
	ageBox->addItem("Any time");
	ageBox->addItem("Last 24 hours");
	ageBox->addItem("Last 7 days");
	ageBox->addItem("Last 30 days");
	ageBox->addItem("Last 90 days");
	ageBox->addItem("Last year");
	ageBox->setToolTip("Measured from the newest upload the index knows about, not from today");
	filterRow->addWidget(ageBox);

	filterRow->addWidget(new QLabel("Sort", this));
	sortBox=new QComboBox(this);
	sortBox->addItem("Name");
	sortBox->addItem("Newest first");
	sortBox->addItem("Largest first");
	sortBox->setToolTip("Also picks which entries survive the display limit; the column headers re-sort what is shown");
	filterRow->addWidget(sortBox);

	filterRow->addWidget(new QLabel("Search", this));
	searchBox=new QLineEdit(this);
	searchBox->setPlaceholderText("Part of a file or folder name");
	searchBox->setClearButtonEnabled(true);
	filterRow->addWidget(searchBox, 1);
	readTexts=new QCheckBox("Search descriptions", this);
	readTexts->setToolTip("Also find entries by the title, author or description in their text files.\n"
		"While this is on, the text files of the entries listed are read in the background, one at a time, "
		"and kept, so each is read once. Pick a type, an age or a sort to choose which entries get read.");
	filterRow->addWidget(readTexts);
	btnSearchDoomworld=new QToolButton(this);
	btnSearchDoomworld->setText("Search Doomworld");
	btnSearchDoomworld->setToolTip("Search the titles of the whole archive on Doomworld, in your browser, for the words typed;\n"
		"the arrow searches authors, descriptions or whole text files instead");
	btnSearchDoomworld->setPopupMode(QToolButton::MenuButtonPopup);
	QMenu *fields=new QMenu(btnSearchDoomworld);
	static const char *const FIELDS[][2]={{"title", "Titles"}, {"author", "Authors"}, {"description", "Descriptions"}, {"textfile", "Whole text files"}};
	for (const auto &f: FIELDS)
		fields->addAction(f[1])->setData(QString::fromLatin1(f[0]));
	btnSearchDoomworld->setMenu(fields);
	filterRow->addWidget(btnSearchDoomworld);
	column->addLayout(filterRow);

	indexAge=new QLabel(this);
	indexAge->setWordWrap(true);
	indexAge->setTextFormat(Qt::RichText);
	indexAge->hide();
	column->addWidget(indexAge);

	idgamesSplit=new QSplitter(this);
	QSplitter *split=idgamesSplit;

	results=new QTreeWidget(split);
	results->setColumnCount(6);
	results->setHeaderLabels(QStringList()<<"Name"<<"Title"<<"Type"<<"Modified"<<"Size"<<"Installed");
	results->setRootIsDecorated(false);
	results->setUniformRowHeights(true);
	results->setSelectionMode(QAbstractItemView::ExtendedSelection);
	results->setSortingEnabled(true);
	results->header()->setStretchLastSection(false);
	results->header()->setSectionResizeMode(COL_NAME, QHeaderView::ResizeToContents);
	results->header()->setSectionResizeMode(COL_TITLE, QHeaderView::Stretch);
	results->header()->setSectionResizeMode(COL_TYPE, QHeaderView::ResizeToContents);
	results->header()->setSectionResizeMode(COL_DATE, QHeaderView::ResizeToContents);
	results->header()->setSectionResizeMode(COL_SIZE, QHeaderView::ResizeToContents);
	results->header()->setSectionResizeMode(COL_INSTALLED, QHeaderView::ResizeToContents);
	results->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);

	details=new QPlainTextEdit(split);
	details->setReadOnly(true);
	details->setLineWrapMode(QPlainTextEdit::NoWrap);
	details->setPlaceholderText("Select an entry to read its description");
	details->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);

	split->addWidget(results);
	split->addWidget(details);
	split->setStretchFactor(0, 3);
	split->setStretchFactor(1, 2);
	column->addWidget(split, 1);

	QHBoxLayout *bottomRow=new QHBoxLayout();
	status=new QLabel(this);
	status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	bottomRow->addWidget(status, 1);
	btnDoomworld=new QPushButton("Open on Doomworld", this);
	btnDoomworld->setToolTip("Open the selected entry's page on Doomworld in your browser: reviews, screenshots and votes, which the mirrors do not carry");
	btnDoomworld->setEnabled(false);
	bottomRow->addWidget(btnDoomworld);
	btnDownload=new QPushButton("Download and install", this);
	btnDownload->setToolTip("Download the selected entries and unpack them into the PWAD folder, one after another");
	bottomRow->addWidget(btnDownload);
	column->addLayout(bottomRow);

	setContentsMargins(4,4,4,4);

	QObject::connect(btnUpdate, SIGNAL(clicked()), this, SLOT(updateIndex()));
	QObject::connect(btnDownload, SIGNAL(clicked()), this, SLOT(download()));
	QObject::connect(btnDoomworld, SIGNAL(clicked()), this, SLOT(openDoomworld()));
	QObject::connect(searchBox, SIGNAL(textChanged(QString)), this, SLOT(filterChanged()));
	QObject::connect(categoryBox, SIGNAL(currentIndexChanged(int)), this, SLOT(filterChanged()));
	QObject::connect(ageBox, SIGNAL(currentIndexChanged(int)), this, SLOT(filterChanged()));
	QObject::connect(sortBox, SIGNAL(currentIndexChanged(int)), this, SLOT(sortChanged(int)));
	QObject::connect(mirrorBox, SIGNAL(currentIndexChanged(int)), this, SLOT(mirrorChanged(int)));
	QObject::connect(results, SIGNAL(itemSelectionChanged()), this, SLOT(entrySelected()));
	QObject::connect(readTexts, SIGNAL(toggled(bool)), this, SLOT(readTextsToggled(bool)));
	QObject::connect(btnSearchDoomworld, SIGNAL(clicked()), this, SLOT(searchDoomworld()));
	QObject::connect(fields, SIGNAL(triggered(QAction*)), this, SLOT(searchDoomworld(QAction*)));
	QObject::connect(readTimer, SIGNAL(timeout()), this, SLOT(readNext()));
	QObject::connect(indexAge, SIGNAL(linkActivated(QString)), this, SLOT(updateIndex()));
}

//Mirrors are volunteer-run and some are old Apache setups. Identify the
//client honestly, and stay on HTTP/1.1: Qt 6 negotiates HTTP/2 over TLS by
//default and not every mirror handles it well.
static QNetworkRequest IdgamesRequest(const QUrl &url)
{
	QNetworkRequest request(url);
	request.setHeader(QNetworkRequest::UserAgentHeader, QString("uZDL/") + ZDL_VERSION_STRING);
	request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
	return request;
}

//Reports the HTTP status alongside Qt's message, so a refusal by the mirror
//is distinguishable from a connection that never got there.
static QString ReplyError(QNetworkReply *reply)
{
	int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
	QString where=reply->url().toString();
	if (status)
		return QString("HTTP %1 from %2").arg(status).arg(where);
	return reply->errorString()+" ("+where+")";
}

QString ZDLIdgamesTab::mirror()
{
	QString base=mirrorBox->currentText();
	while (base.endsWith("/"))
		base.chop(1);
	return base;
}

//The index lives beside the configuration, so a portable install carries its
//cached archive listing along with everything else.
QString ZDLIdgamesTab::indexCachePath()
{
	QFileInfo conf(ZDLConfigurationManager::getConfigFileName());
	QString dir=conf.absolutePath();
	if (dir.isEmpty())
		dir=ZDLPaths::appDir();
	return QDir(dir).filePath("idgames.idx");
}

//The texts read so far, beside the index.
QString ZDLIdgamesTab::textCachePath()
{
	return QFileInfo(indexCachePath()).absoluteDir().filePath("idgames-texts.dat");
}

void ZDLIdgamesTab::loadTexts()
{
	if (textsLoaded)
		return;
	textsLoaded=true;

	QFile file(textCachePath());
	if (!file.open(QIODevice::ReadOnly))
		return;
	QByteArray magic(TEXT_CACHE_MAGIC);
	if (file.read(magic.size())!=magic)
		return;

	QByteArray body=qUncompress(file.readAll());
	QDataStream in(body);
	in.setVersion(QDataStream::Qt_6_0);
	quint32 count=0;
	in>>count;
	for (quint32 i=0; i<count; i++) {
		QString path;
		ZDLIdgamesText kept;
		QByteArray bytes;
		in>>path>>kept.size>>kept.date>>bytes;
		if (in.status()!=QDataStream::Ok)
			break;
		//One read meanwhile is newer than the file.
		if (texts.contains(path))
			continue;
		kept.text=QString::fromLatin1(bytes);
		readTemplate(kept.text, kept.title, kept.searched);
		texts.insert(path, kept);
	}
}

void ZDLIdgamesTab::saveTexts()
{
	if (!textsLoaded||!textsUnsaved)
		return;

	QByteArray body;
	QDataStream out(&body, QIODevice::WriteOnly);
	out.setVersion(QDataStream::Qt_6_0);
	out<<quint32(texts.size());
	for (QHash<QString, ZDLIdgamesText>::const_iterator it=texts.constBegin(); it!=texts.constEnd(); ++it)
		out<<it.key()<<it->size<<it->date<<it->text.toLatin1();

	//Fast rather than small: it is written again every so many texts.
	QSaveFile file(textCachePath());
	if (!file.open(QIODevice::WriteOnly)) {
		LOGDATAO() << "Could not keep the idgames texts at " << textCachePath() << Qt::endl;
		return;
	}
	file.write(TEXT_CACHE_MAGIC);
	file.write(qCompress(body, 1));
	if (file.commit())
		textsUnsaved=0;
}

void ZDLIdgamesTab::rememberText(const QString &path, qint64 size, const QDate &date, const QString &text)
{
	loadTexts();
	ZDLIdgamesText &kept=texts[path];
	kept.size=size;
	kept.date=date;
	kept.text=text;
	kept.title.clear();
	kept.searched.clear();
	readTemplate(text, kept.title, kept.searched);

	if (QTreeWidgetItem *row=rowOf.value(path)) {
		row->setText(COL_TITLE, kept.title);
		row->setToolTip(COL_TITLE, kept.title);
	}

	if (++textsUnsaved>=TEXTS_SAVE_EVERY)
		saveTexts();
}

const ZDLIdgamesText *ZDLIdgamesTab::textFor(const ZDLIdgamesEntry &entry) const
{
	QHash<QString, ZDLIdgamesText>::const_iterator it=texts.constFind(entry.path);
	if (it==texts.constEnd()||it->size!=entry.size||it->date!=entry.date)
		return NULL;
	return &it.value();
}

//What is left to read of the entries listed, in the order listed. Called
//whenever the listing changes, so that the reading follows what is shown.
void ZDLIdgamesTab::scheduleReading()
{
	readQueue.clear();
	readListed=0;

	if (readTexts->isChecked()&&textsLoaded) {
		for (int i=0; i<results->topLevelItemCount(); i++) {
			int idx=results->topLevelItem(i)->data(COL_NAME, ENTRY_INDEX_ROLE).toInt();
			if (idx<0||idx>=entries.size())
				continue;
			readListed++;
			if (!textFor(entries[idx])&&entries[idx].path!=readPath)
				readQueue<<idx;
		}
	}

	if (readQueue.isEmpty())
		readTimer->stop();
	else if (!readReply&&!readTimer->isActive()&&!readingPaused())
		readTimer->start(READ_PAUSE_MS);
	showStatus();
}

//Not while the tab is out of sight, nor while the mirror is fetching an
//index or a batch of downloads for the user, nor after it failed a read.
bool ZDLIdgamesTab::readingPaused()
{
	return !isVisible()||indexReply||fileReply||queueTotal>0||!readError.isEmpty();
}

void ZDLIdgamesTab::readNext()
{
	if (readReply||readingPaused())
		return;

	while (!readQueue.isEmpty()) {
		int idx=readQueue.takeFirst();
		if (idx<0||idx>=entries.size()||textFor(entries[idx]))
			continue;

		const ZDLIdgamesEntry &entry=entries[idx];
		readPath=entry.path;
		readSize=entry.size;
		readDate=entry.date;

		QString txt=entry.path;
		txt.chop(4);
		txt.append(".txt");
		readReply=nam->get(IdgamesRequest(QUrl(mirror()+"/"+txt)));
		QObject::connect(readReply, SIGNAL(finished()), this, SLOT(readDone()));
		break;
	}
	showStatus();
}

void ZDLIdgamesTab::readDone()
{
	QNetworkReply *reply=readReply;
	readReply=NULL;
	if (!reply)
		return;
	reply->deleteLater();
	QString path=readPath;
	readPath.clear();

	if (reply->error()==QNetworkReply::OperationCanceledError)
		return;

	if (reply->error()!=QNetworkReply::NoError) {
		//An entry without a text is kept as such, so it is not asked for
		//again; any other failure is the mirror's, and the reading stops.
		if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()!=404) {
			readError=ReplyError(reply);
			showStatus();
			return;
		}
		rememberText(path, readSize, readDate, QString());
	} else {
		QString text=QString::fromLatin1(reply->readAll());
		rememberText(path, readSize, readDate, IsWebPage(text)?QString():text);
	}

	if (!readQueue.isEmpty()&&!readingPaused())
		readTimer->start(READ_PAUSE_MS);
	showStatus();
}

//The listing's line, and how far the reading of its descriptions has come.
//A download or an index fetch has the status bar to itself meanwhile.
void ZDLIdgamesTab::showStatus()
{
	if (indexReply||queueTotal>0)
		return;

	QString line=listStatus;
	if (readTexts->isChecked()&&readListed>0) {
		int done=readListed-readQueue.size()-(readReply?1:0);
		if (!readError.isEmpty())
			line+=" - reading descriptions stopped: "+readError;
		else if (done<readListed)
			line+=QString(" - reading descriptions, %1 of %2").arg(done).arg(readListed);
		else
			line+=" - descriptions read";
	}
	status->setText(line);
}

void ZDLIdgamesTab::readTextsToggled(bool on)
{
	searchBox->setPlaceholderText(on?"Part of a file name, or a title, author or description":"Part of a file or folder name");
	readError.clear();
	//Stored straight away, as the mirror is.
	rebuild();
	filterChanged();
}

void ZDLIdgamesTab::showEvent(QShowEvent *event)
{
	ZDLWidget::showEvent(event);
	if (!textsLoaded) {
		loadTexts();
		//The titles kept, and the search by them, come with the texts.
		filterChanged();
	} else {
		scheduleReading();
	}
}

void ZDLIdgamesTab::hideEvent(QHideEvent *event)
{
	ZDLWidget::hideEvent(event);
	readTimer->stop();
	saveTexts();
}

QStringList ZDLIdgamesTab::mirrors()
{
	QStringList list;
	for (int i=0; IDGAMES_MIRRORS[i]; i++)
		list<<IDGAMES_MIRRORS[i];
	return list;
}

void ZDLIdgamesTab::rebuild()
{
	saveSplitterSizes("splitidgames", idgamesSplit);

	ZDLConf *zconf=ZDLConfigurationManager::getActiveConfiguration();
	if (zconf) {
		zconf->setValue("zdl.general", "idgamesmirror", mirrorBox->currentText());
		zconf->setValue("zdl.general", "idgamestexts", readTexts->isChecked()?"1":"0");
	}

	//With the configuration, which is what uZDL writes as it closes.
	saveTexts();
}

void ZDLIdgamesTab::newConfig()
{
	restoreSplitterSizes("splitidgames", idgamesSplit);

	ZDLConf *zconf=ZDLConfigurationManager::getActiveConfiguration();

	if (zconf&&zconf->hasValue("zdl.general", "idgamesmirror")) {
		int idx=mirrorBox->findText(zconf->getValue("zdl.general", "idgamesmirror"));
		if (idx>=0)
			mirrorBox->setCurrentIndex(idx);
	}

	bool reading=zconf&&zconf->hasValue("zdl.general", "idgamestexts")&&zconf->getValue("zdl.general", "idgamestexts")=="1";
	if (readTexts->isChecked()!=reading) {
		readTexts->blockSignals(true);
		readTexts->setChecked(reading);
		readTexts->blockSignals(false);
		searchBox->setPlaceholderText(reading?"Part of a file name, or a title, author or description":"Part of a file or folder name");
	}

	scanInstalled();

	if (entries.isEmpty()) {
		if (loadCachedIndex())
			populate();
		else
			status->setText("No index yet - press Update index");
	} else {
		markInstalled();
	}
}

bool ZDLIdgamesTab::loadCachedIndex()
{
	QFile file(indexCachePath());
	if (!file.open(QIODevice::ReadOnly|QIODevice::Text))
		return false;

	QTextStream in(&file);

	//An index written by an older build has no dates in it; discard it rather
	//than show a listing that cannot be sorted or filtered by age.
	QString header=in.readLine();
	if (!header.startsWith(INDEX_CACHE_MAGIC)) {
		file.close();
		return false;
	}

	entries.clear();
	indexDate=QDate();

	while (!in.atEnd()) {
		QStringList parts=in.readLine().split("\t");
		if (parts.size()<3)
			continue;
		ZDLIdgamesEntry entry;
		entry.path=parts[0];
		entry.size=parts[1].toLongLong();
		entry.date=QDate::fromString(parts[2], Qt::ISODate);
		if (entry.date.isValid()&&(!indexDate.isValid()||entry.date>indexDate))
			indexDate=entry.date;
		entries<<entry;
	}

	file.close();

	return !entries.isEmpty();
}

void ZDLIdgamesTab::saveCachedIndex()
{
	QFile file(indexCachePath());
	if (!file.open(QIODevice::WriteOnly|QIODevice::Truncate|QIODevice::Text)) {
		LOGDATAO() << "Could not cache index at " << indexCachePath() << Qt::endl;
		return;
	}

	QTextStream out(&file);
	out<<INDEX_CACHE_MAGIC<<"\n";
	foreach (const ZDLIdgamesEntry &entry, entries)
		out<<entry.path<<"\t"<<entry.size<<"\t"<<entry.date.toString(Qt::ISODate)<<"\n";

	file.close();
}

//fullsort lists the whole archive as "YYYY/MM/DD  size  path". It is used in
//preference to ls-laR because that one prints a clock time instead of a year
//for anything uploaded recently, which leaves no way to sort by date.
bool ZDLIdgamesTab::parseListing(const QByteArray &listing)
{
	QVector<ZDLIdgamesEntry> parsed;
	QDate newest;

	QRegularExpression line_re("^(\\d{4})/(\\d{2})/(\\d{2})\\s+(\\d+)\\s+(.+)$");

	foreach (const QString &raw, QString::fromUtf8(listing).split('\n')) {
		QRegularExpressionMatch line_m=line_re.match(raw.trimmed());
		if (!line_m.hasMatch())
			continue;

		QString path=line_m.captured(5).trimmed();
		if (!path.endsWith(".zip", Qt::CaseInsensitive))
			continue;

		ZDLIdgamesEntry entry;
		entry.path=path;
		entry.size=line_m.captured(4).toLongLong();
		entry.date=QDate(line_m.captured(1).toInt(), line_m.captured(2).toInt(), line_m.captured(3).toInt());
		if (entry.date.isValid()&&(!newest.isValid()||entry.date>newest))
			newest=entry.date;

		parsed<<entry;
	}

	//Mirrors answer 200 with an HTML error page when a file is missing, and
	//that sails through Gunzip untouched. Committing it would clear the view
	//while leaving rows on screen pointing into an empty vector.
	if (parsed.isEmpty())
		return false;

	entries=parsed;
	indexDate=newest;

	//Indices into the old vector mean nothing now.
	detailsIndex=-1;
	detailsText.clear();

	dropStagingDuplicates();

	return true;
}

//Recent uploads are hardlinked into newstuff and incoming as well as their
//real category, so the archive lists them twice. Drop the staging copy when
//the same file is already filed properly. Matching on name alone would be
//wrong: about a thousand names occur legitimately in more than one category,
//so the size has to agree too - and since these are hardlinks, it does.
void ZDLIdgamesTab::dropStagingDuplicates()
{
	QSet<QString> filed;

	foreach (const ZDLIdgamesEntry &entry, entries) {
		if (!entry.staging())
			filed.insert(entry.name().toLower()+"/"+QString::number(entry.size));
	}

	QVector<ZDLIdgamesEntry> kept;
	kept.reserve(entries.size());

	foreach (const ZDLIdgamesEntry &entry, entries) {
		if (entry.staging()&&filed.contains(entry.name().toLower()+"/"+QString::number(entry.size)))
			continue;
		kept<<entry;
	}

	LOGDATAO() << "Index: " << entries.size() << " entries, " << (entries.size()-kept.size()) << " staging duplicates dropped" << Qt::endl;

	entries=kept;
}

void ZDLIdgamesTab::populate()
{
	//Rebuild the type list from what the index actually holds.
	QString wanted=categoryBox->currentText();
	QStringList cats;
	foreach (const ZDLIdgamesEntry &entry, entries) {
		if (!cats.contains(entry.category()))
			cats<<entry.category();
	}
	cats.sort(Qt::CaseInsensitive);

	categoryBox->blockSignals(true);
	categoryBox->clear();
	categoryBox->addItem("All");
	categoryBox->addItems(cats);
	int keep=categoryBox->findText(wanted);
	categoryBox->setCurrentIndex(keep>=0?keep:0);
	categoryBox->blockSignals(false);

	showIndexAge();
	filterChanged();
}

//How far apart two colours are to the eye, from 1 to 21, as the Web Content
//Accessibility Guidelines reckon it; text wants 4.5 or more.
static double Contrast(const QColor &a, const QColor &b)
{
	auto luminance=[](const QColor &c) {
		auto linear=[](double v) { return v<=0.04045?v/12.92:std::pow((v+0.055)/1.055, 2.4); };
		return 0.2126*linear(c.redF())+0.7152*linear(c.greenF())+0.0722*linear(c.blueF());
	};
	double la=luminance(a), lb=luminance(b);
	return (qMax(la, lb)+0.05)/(qMin(la, lb)+0.05);
}

//The index is as new as the last Update index: what was uploaded since is
//not in it, and "Added" counts back from its own newest entry. Its newest
//entry is as good a date for it as any, the archive taking uploads most
//days of the year.
void ZDLIdgamesTab::showIndexAge()
{
	qint64 days=indexDate.isValid()?indexDate.daysTo(QDate::currentDate()):0;
	if (entries.isEmpty()||indexReply||days<INDEX_OLD_DAYS) {
		indexAge->hide();
		return;
	}
	//Qt draws links in the dark theme in a light shade of the Windows accent
	//colour, which for a grey accent is a grey too dim to read against the
	//window; the link has the text's own colour then, underlined still. The
	//tab's palette rather than the note's, which a change of theme reaches
	//after the tab's changeEvent.
	QPalette colours=palette();
	QColor link=colours.color(QPalette::Link);
	if (Contrast(link, colours.color(QPalette::Window))<4.5)
		link=colours.color(QPalette::WindowText);
	indexAge->setText(QString("The index ends at %1, %2 days ago, so what was uploaded since is missing from it. "
		"<a href=\"update\" style=\"color:%3\">Update index</a> fetches the archive's listing as it is now, about 400 KB.")
		.arg(indexDate.toString(Qt::ISODate)).arg(days).arg(link.name()));
	indexAge->show();
}

void ZDLIdgamesTab::changeEvent(QEvent *event)
{
	ZDLWidget::changeEvent(event);
	if (event->type()==QEvent::PaletteChange&&indexAge)
		showIndexAge();
}

void ZDLIdgamesTab::sortChanged(int index)
{
	Q_UNUSED(index);
	filterChanged();
}

//Written straight away rather than waiting for writeConfig. Leaving the tab
//calls newConfig on the way back, which reloads the combo from the stored
//value - so a choice that was never stored silently reverts.
void ZDLIdgamesTab::mirrorChanged(int index)
{
	Q_UNUSED(index);
	rebuild();
	//Another mirror may well answer where this one failed.
	readError.clear();
	scheduleReading();
}

void ZDLIdgamesTab::filterChanged()
{
	QString needle=searchBox->text().trimmed();
	QString cat=categoryBox->currentIndex()<=0?QString():categoryBox->currentText();

	int age_idx=ageBox->currentIndex();
	int days=(age_idx>=0&&age_idx<(int)(sizeof(AGE_DAYS)/sizeof(AGE_DAYS[0])))?AGE_DAYS[age_idx]:0;

	//Measured from the newest thing in the index rather than from today: a
	//month-old index would otherwise answer "last 7 days" with nothing at all
	//and look broken.
	QDate cutoff;
	if (days>0&&indexDate.isValid())
		cutoff=indexDate.addDays(-days);

	QVector<int> matched;
	matched.reserve(entries.size());

	//With Search descriptions on, an entry is also found by its title,
	//author or description, when its text has been read.
	bool described=readTexts->isChecked()&&textsLoaded;

	for (int i=0; i<entries.size(); i++) {
		const ZDLIdgamesEntry &entry=entries[i];

		if (!cat.isEmpty()&&entry.category()!=cat)
			continue;
		if (!needle.isEmpty()&&!entry.path.contains(needle, Qt::CaseInsensitive)) {
			const ZDLIdgamesText *kept=described?textFor(entry):NULL;
			if (!kept||!kept->searched.contains(needle, Qt::CaseInsensitive))
				continue;
		}
		if (cutoff.isValid()&&(!entry.date.isValid()||entry.date<cutoff))
			continue;

		matched<<i;
	}

	const QVector<ZDLIdgamesEntry> &all=entries;
	int mode=sortBox->currentIndex();

	//This ordering decides which entries survive the display limit. The tree
	//re-sorts whatever made it through when a header is clicked.
	std::sort(matched.begin(), matched.end(), [&all, mode](int l, int r) {
		if (mode==1) {
			if (all[l].date!=all[r].date)
				return all[l].date>all[r].date;
		} else if (mode==2) {
			if (all[l].size!=all[r].size)
				return all[l].size>all[r].size;
		}
		return all[l].path.compare(all[r].path, Qt::CaseInsensitive)<0;
	});

	//Filling a sorted tree re-sorts on every insert; switch it off meanwhile.
	results->setSortingEnabled(false);
	results->clear();
	rowOf.clear();

	int shown=qMin(matched.size(), MAX_RESULTS);
	for (int n=0; n<shown; n++) {
		const ZDLIdgamesEntry &entry=all[matched[n]];

		ZDLIdgamesItem *item=new ZDLIdgamesItem(results);
		rowOf.insert(entry.path, item);
		item->setText(COL_NAME, entry.name());
		if (const ZDLIdgamesText *kept=textFor(entry)) {
			item->setText(COL_TITLE, kept->title);
			item->setToolTip(COL_TITLE, kept->title);
		}
		item->setText(COL_TYPE, entry.category());
		item->setText(COL_DATE, entry.date.isValid()?entry.date.toString(Qt::ISODate):QString("?"));
		item->setText(COL_SIZE, HumanSize(entry.size));
		item->setTextAlignment(COL_SIZE, Qt::AlignRight|Qt::AlignVCenter);
		item->setData(COL_NAME, ENTRY_INDEX_ROLE, matched[n]);
		item->setData(COL_DATE, ENTRY_SORT_ROLE, entry.date);
		item->setData(COL_SIZE, ENTRY_SORT_ROLE, entry.size);
		item->setToolTip(COL_NAME, entry.path);
		item->setToolTip(COL_TYPE, entry.directory());
	}

	markInstalled();

	if (mode==1)
		results->sortByColumn(COL_DATE, Qt::DescendingOrder);
	else if (mode==2)
		results->sortByColumn(COL_SIZE, Qt::DescendingOrder);
	else
		results->sortByColumn(COL_NAME, Qt::AscendingOrder);

	results->setSortingEnabled(true);

	QString stamp=indexDate.isValid()?QString(", index to %1").arg(indexDate.toString(Qt::ISODate)):QString();

	if (entries.isEmpty())
		listStatus="No index yet - press Update index";
	else if (matched.size()>shown)
		listStatus=QString("%1 matches, showing %2 - narrow the search%3").arg(matched.size()).arg(shown).arg(stamp);
	else
		listStatus=QString("%1 of %2 entries%3").arg(matched.size()).arg(entries.size()).arg(stamp);

	scheduleReading();
}

void ZDLIdgamesTab::setBusy(bool busy)
{
	btnUpdate->setEnabled(!busy);
	btnDownload->setEnabled(!busy);
}

void ZDLIdgamesTab::updateIndex()
{
	if (indexReply)
		return;

	setBusy(true);
	status->setText("Fetching archive index...");
	indexAge->hide();

	indexReply=nam->get(IdgamesRequest(QUrl(mirror()+"/fullsort.gz")));
	QObject::connect(indexReply, SIGNAL(finished()), this, SLOT(indexDone()));
	QObject::connect(indexReply, SIGNAL(downloadProgress(qint64,qint64)), this, SLOT(transferProgress(qint64,qint64)));
}

void ZDLIdgamesTab::indexDone()
{
	QNetworkReply *reply=indexReply;
	indexReply=NULL;
	setBusy(false);
	//Back if the update fails; a listing fetched puts it right below.
	showIndexAge();

	if (!reply)
		return;
	reply->deleteLater();

	if (reply->error()!=QNetworkReply::NoError) {
		status->setText("Index download failed: "+ReplyError(reply));
		return;
	}

	QByteArray payload=reply->readAll();
	QByteArray listing;

	//Mirrors disagree about what a .gz file is. Some send it as an opaque
	//body, which arrives still compressed; others label it
	//Content-Encoding: gzip, and Qt transparently decodes it before we ever
	//see it. Decide from the payload rather than trusting the headers.
	if (payload.size()>2&&(unsigned char)payload[0]==0x1f&&(unsigned char)payload[1]==0x8b)
		listing=Gunzip(payload);
	else
		listing=payload;

	if (listing.isEmpty()) {
		status->setText("Index was empty or could not be decompressed");
		return;
	}

	if (!parseListing(listing)) {
		status->setText("Index held no archive entries - wrong file, or an unexpected format");
		return;
	}

	saveCachedIndex();
	//A mirror that answers an index will likely answer the texts again.
	readError.clear();
	populate();
}

void ZDLIdgamesTab::entrySelected()
{
	QList<QTreeWidgetItem*> selected=results->selectedItems();

	btnDoomworld->setEnabled(selected.size()==1);

	//With a multiple selection there is no single description to show, and
	//fetching one per click would hammer the mirror while dragging.
	if (selected.size()!=1)
		return;

	int idx=selected.first()->data(COL_NAME, ENTRY_INDEX_ROLE).toInt();
	if (idx<0||idx>=entries.size())
		return;

	if (idx==detailsIndex)
		return;

	if (textReply) {
		textReply->abort();
		textReply=NULL;
	}

	//A text read before is shown as it was kept. One that turned out missing
	//is asked for again: the user asking is reason enough to try.
	const ZDLIdgamesText *kept=textFor(entries[idx]);
	if (kept&&!kept->text.isEmpty()) {
		detailsIndex=idx;
		detailsText=kept->text;
		showDescription(detailsText);
		return;
	}

	//Every release has a .txt beside it holding the author's description. It
	//is the only per-entry metadata the mirrors carry, and roughly half of
	//them follow the upload template closely enough to name what is inside.
	QString txt=entries[idx].path;
	txt.chop(4);
	txt.append(".txt");

	detailsIndex=idx;
	detailsText.clear();
	details->setPlainText("Loading "+txt+" ...");

	textReply=nam->get(IdgamesRequest(QUrl(mirror()+"/"+txt)));
	QObject::connect(textReply, SIGNAL(finished()), this, SLOT(textDone()));
}

void ZDLIdgamesTab::showDescription(const QString &text)
{
	//Shown with its folder when it is already installed; the text itself is
	//kept clean, since that is what an install writes to disk.
	QString folder=(detailsIndex>=0&&detailsIndex<entries.size())?installed.value(entries[detailsIndex].path):QString();
	if (folder.isEmpty())
		details->setPlainText(text);
	else
		details->setPlainText(QString("Installed in %1\n\n%2").arg(QDir::toNativeSeparators(folder)).arg(text));
}

void ZDLIdgamesTab::textDone()
{
	QNetworkReply *reply=textReply;
	textReply=NULL;

	if (!reply)
		return;
	reply->deleteLater();

	if (reply->error()==QNetworkReply::OperationCanceledError)
		return;

	if (reply->error()!=QNetworkReply::NoError) {
		details->setPlainText("No description available ("+ReplyError(reply)+")");
		//Clearing the index too, so re-selecting the row retries rather than
		//being short circuited as "already showing that one".
		detailsIndex=-1;
		detailsText.clear();
		return;
	}

	QString text=QString::fromLatin1(reply->readAll());

	if (IsWebPage(text)) {
		details->setPlainText("No description available (the mirror returned a web page, not a text file)");
		detailsIndex=-1;
		detailsText.clear();
		return;
	}

	showDescription(text);

	//A re-index between the request and the reply invalidates the index this
	//text belonged to; show it, but never let it reach disk.
	if (detailsIndex>=0&&detailsIndex<entries.size()) {
		detailsText=text;
		const ZDLIdgamesEntry &entry=entries[detailsIndex];
		rememberText(entry.path, entry.size, entry.date, text);
	}
}

void ZDLIdgamesTab::transferProgress(qint64 received, qint64 total)
{
	QString prefix;
	if (queueTotal>1)
		prefix=QString("[%1/%2] ").arg(queueDone+1).arg(queueTotal);

	if (total>0)
		status->setText(prefix+QString("%1 of %2").arg(HumanSize(received)).arg(HumanSize(total)));
	else
		status->setText(prefix+HumanSize(received));
}

bool ZDLIdgamesTab::havePwadFolder()
{
	ZDLConf *zconf=ZDLConfigurationManager::getActiveConfiguration();
	return zconf&&zconf->hasValue("zdl.general", "pwaddir")&&!zconf->getValue("zdl.general", "pwaddir").isEmpty();
}

void ZDLIdgamesTab::download()
{
	QList<QTreeWidgetItem*> selected=results->selectedItems();

	if (selected.isEmpty()) {
		QMessageBox::information(this, ZDL_APP_NAME, "Select one or more entries to download.");
		return;
	}

	if (!havePwadFolder()) {
		QMessageBox::information(this, ZDL_APP_NAME, "Choose a PWAD folder first, on the Doom Engine tab. Downloads are unpacked into it.");
		return;
	}

	if (fileReply)
		return;

	queue.clear();
	queueFailed.clear();
	queueDone=0;

	foreach (QTreeWidgetItem *item, selected) {
		int idx=item->data(COL_NAME, ENTRY_INDEX_ROLE).toInt();
		if (idx>=0&&idx<entries.size()&&!queue.contains(idx))
			queue<<idx;
	}

	if (queue.isEmpty()) {
		QMessageBox::information(this, ZDL_APP_NAME, "The selected rows are stale - refresh the list and try again.");
		return;
	}

	queueTotal=queue.size();
	queueMirror=mirror();

	ZDLConf *zconf=ZDLConfigurationManager::getActiveConfiguration();
	queuePwadDir=zconf?ZDLPaths::resolve(zconf->getValue("zdl.general", "pwaddir")):QString();

	//A batch of ten is a lot to ask of a volunteer-run mirror by accident.
	if (queueTotal>1) {
		qint64 bytes=0;
		foreach (int idx, queue)
			bytes+=entries[idx].size;

		if (QMessageBox::question(this, ZDL_APP_NAME,
				QString("Download %1 entries, %2 in total?").arg(queueTotal).arg(HumanSize(bytes)),
				QMessageBox::Yes|QMessageBox::No, QMessageBox::Yes)!=QMessageBox::Yes) {
			queue.clear();
			queueTotal=0;
			return;
		}
	}

	setBusy(true);
	startNextDownload();
}

//One at a time, in order. Downloads are chained through downloadDone rather
//than started together: a dozen parallel sockets is not a reasonable thing
//to point at these mirrors, and serial progress is legible.
void ZDLIdgamesTab::startNextDownload()
{
	if (queue.isEmpty()) {
		finishQueue();
		return;
	}

	queueCurrent=queue.takeFirst();

	const ZDLIdgamesEntry &entry=entries[queueCurrent];
	status->setText(QString("[%1/%2] Downloading %3 ...").arg(queueDone+1).arg(queueTotal).arg(entry.name()));

	fileReply=nam->get(IdgamesRequest(QUrl(queueMirror+"/"+entry.path)));
	QObject::connect(fileReply, SIGNAL(finished()), this, SLOT(downloadDone()));
	QObject::connect(fileReply, SIGNAL(downloadProgress(qint64,qint64)), this, SLOT(transferProgress(qint64,qint64)));
}

void ZDLIdgamesTab::finishQueue()
{
	setBusy(false);
	queueCurrent=-1;

	int ok=queueDone-queueFailed.size();

	if (queueFailed.isEmpty()) {
		status->setText(QString("Installed %1 into the PWAD folder").arg(ok==1?QString("1 entry"):QString("%1 entries").arg(ok)));
		if (queueTotal==1)
			QMessageBox::information(this, ZDL_APP_NAME, "Installed. It appears in the PWAD list on the Doom Engine tab.");
	} else {
		status->setText(QString("%1 installed, %2 failed").arg(ok).arg(queueFailed.size()));
		QMessageBox::warning(this, ZDL_APP_NAME, QString("%1 of %2 could not be installed:\n\n").arg(queueFailed.size()).arg(queueTotal)+queueFailed.join("\n"));
	}

	//The markers just written are what the Installed column reads.
	scanInstalled();
	markInstalled();

	queueTotal=0;
	queueDone=0;
	queueFailed.clear();

	//The descriptions go on being read, once the line above has been there
	//long enough to read.
	if (!readQueue.isEmpty()&&!readReply&&!readingPaused())
		readTimer->start(5000);
}

//Which entries are already in the PWAD folder, by the marker each install
//leaves behind. Installs only ever go into the folder's immediate
//subfolders, so this is one listing and a handful of small reads.
void ZDLIdgamesTab::scanInstalled()
{
	installed.clear();

	ZDLConf *zconf=ZDLConfigurationManager::getActiveConfiguration();
	QString pwaddir=zconf?ZDLPaths::resolve(zconf->getValue("zdl.general", "pwaddir")):QString();
	if (pwaddir.isEmpty())
		return;

	QDir root(pwaddir);
	foreach (const QString &name, root.entryList(QDir::Dirs|QDir::NoDotAndDotDot)) {
		QFile marker(root.filePath(name+"/"+IDGAMES_INSTALL_MARKER));
		if (!marker.open(QIODevice::ReadOnly|QIODevice::Text))
			continue;

		QString path=QString::fromUtf8(marker.readAll()).trimmed();
		marker.close();

		if (!path.isEmpty()&&!installed.contains(path))
			installed.insert(path, root.filePath(name));
	}
}

//Refreshes the Installed column in place, so a batch that just finished
//shows up without the list being rebuilt and the selection lost.
void ZDLIdgamesTab::markInstalled()
{
	for (int i=0; i<results->topLevelItemCount(); i++) {
		QTreeWidgetItem *item=results->topLevelItem(i);
		int idx=item->data(COL_NAME, ENTRY_INDEX_ROLE).toInt();
		QString folder=(idx>=0&&idx<entries.size())?installed.value(entries[idx].path):QString();

		item->setText(COL_INSTALLED, folder.isEmpty()?QString():QString("\342\234\223"));
		item->setToolTip(COL_INSTALLED, folder.isEmpty()?QString():QDir::toNativeSeparators(folder));
		item->setTextAlignment(COL_INSTALLED, Qt::AlignCenter);
	}
}

//Doomworld's own page for the entry carries what the mirrors do not:
//reviews, screenshots and votes. Its API refuses anything but a browser,
//so a browser is what gets sent.
void ZDLIdgamesTab::openDoomworld()
{
	QList<QTreeWidgetItem*> selected=results->selectedItems();
	if (selected.size()!=1)
		return;

	int idx=selected.first()->data(COL_NAME, ENTRY_INDEX_ROLE).toInt();
	if (idx<0||idx>=entries.size())
		return;

	//The page is the archive path without its extension.
	QString page=entries[idx].path;
	if (page.endsWith(".zip", Qt::CaseInsensitive))
		page.chop(4);

	QDesktopServices::openUrl(QUrl("https://www.doomworld.com/idgames/"+page));
}

//Doomworld's own search, which finds entries across the whole archive by
//title, author, description or anything in their text files: the API
//behind it refuses programs, but a browser is welcome. Titles, unless the
//button's menu picks another field. The words go percent-encoded, a plus
//sign included, which PHP would otherwise read as a space.
void ZDLIdgamesTab::searchDoomworld(QAction *field)
{
	QString words=searchBox->text().trimmed();
	if (words.isEmpty()) {
		QMessageBox::information(this, ZDL_APP_NAME, "Type what to search Doomworld for in the search box first.");
		return;
	}

	QUrl url("https://www.doomworld.com/idgames/index.php");
	url.setQuery(QString("search=1&field=%1&word=%2&sort=time&order=desc&page=1")
		.arg(field?field->data().toString():QString("title"), QString::fromLatin1(QUrl::toPercentEncoding(words))));
	QDesktopServices::openUrl(url);
}

//Unpacks into its own folder under the PWAD directory. idgames releases are
//zips wrapping a wad plus its text file, and a source port will not load a
//map wad that is still inside a zip, so leaving the archive intact would make
//the download useless.
bool ZDLIdgamesTab::installArchive(const QByteArray &zip, const ZDLIdgamesEntry &entry, const QString &description, QString &error)
{
	//Captured when the batch started. Reading it again here would follow the
	//user changing the PWAD folder, or loading another configuration, part
	//way through - nothing outside this tab is disabled while a batch runs.
	QString pwaddir=queuePwadDir;
	if (pwaddir.isEmpty()) {
		error="No PWAD folder";
		return false;
	}

	QString base=entry.name();
	base.chop(4);

	//Around a thousand names occur in more than one category, so deriving the
	//folder from the leaf name alone would unpack two unrelated releases on
	//top of each other - and on top of a folder the user made themselves.
	//An occupied folder gets a suffix, unless its marker says this same entry
	//put it there, in which case reinstalling repairs it in place rather than
	//leaving a numbered copy behind every time.
	QDir target(QDir(pwaddir).filePath(base));
	if (DirHasContent(target)&&!MarkerMatches(target, entry.path)) {
		bool placed=false;
		for (int n=2; n<100; n++) {
			QDir alt(QDir(pwaddir).filePath(QString("%1 (%2)").arg(base).arg(n)));
			if (!DirHasContent(alt)||MarkerMatches(alt, entry.path)) {
				target=alt;
				placed=true;
				break;
			}
		}
		if (!placed) {
			error="Too many folders already named like "+base;
			return false;
		}
	}

	if (!target.exists()&&!QDir().mkpath(target.absolutePath())) {
		error="Could not create "+target.absolutePath();
		return false;
	}

	mz_zip_archive archive;
	memset(&archive, 0, sizeof(archive));

	if (!mz_zip_reader_init_mem(&archive, zip.constData(), (size_t)zip.size(), 0)) {
		error="Not a readable zip archive";
		return false;
	}

	//Claim the folder before unpacking, not after. If extraction fails part
	//way, a retry then finds its own marker and repairs the folder in place,
	//instead of seeing an occupied stranger and diverting to a numbered copy
	//with the broken one left behind.
	{
		QFile marker(target.filePath(IDGAMES_INSTALL_MARKER));
		if (marker.open(QIODevice::WriteOnly|QIODevice::Truncate|QIODevice::Text)) {
			marker.write(entry.path.toUtf8());
			marker.close();
		}
	}

	bool ok=true;
	mz_uint count=mz_zip_reader_get_num_files(&archive);

	for (mz_uint i=0; i<count; i++) {
		mz_zip_archive_file_stat stat;
		if (!mz_zip_reader_file_stat(&archive, i, &stat))
			continue;
		if (mz_zip_reader_is_file_a_directory(&archive, i))
			continue;

		//Zip entries can name paths outside the target; refuse those rather
		//than writing wherever the archive asks.
		QString member=QString::fromUtf8(stat.m_filename);
		member.replace("\\", "/");
		if (member.contains("..")||member.startsWith("/")||member.contains(":")) {
			LOGDATAO() << "Skipping suspicious zip member " << member << Qt::endl;
			continue;
		}

		size_t out_len=0;
		void *data=mz_zip_reader_extract_to_heap(&archive, i, &out_len, 0);
		if (!data) {
			ok=false;
			error="Could not unpack "+member;
			break;
		}

		QString dest=target.filePath(member);
		QDir().mkpath(QFileInfo(dest).absolutePath());

		QFile out(dest);
		if (out.open(QIODevice::WriteOnly|QIODevice::Truncate)) {
			out.write((const char*)data, (qint64)out_len);
			out.close();
		} else {
			ok=false;
			error="Could not write "+dest;
		}

		mz_free(data);

		if (!ok)
			break;
	}

	mz_zip_reader_end(&archive);

	//Keep the description beside the files it describes, but never over one
	//the archive brought itself. Testing the destination rather than tracking
	//what was unpacked covers a release whose text file is in a subfolder or
	//under another name, and the platform quietly renaming a member onto it.
	QString txt_path=target.filePath(base+".txt");
	if (ok&&!description.isEmpty()&&!QFile::exists(txt_path)) {
		QFile txt(txt_path);
		//Written as bytes: the text already carries the mirror's CRLF endings,
		//and text mode would double the CR on Windows.
		if (txt.open(QIODevice::WriteOnly|QIODevice::Truncate)) {
			txt.write(description.toLatin1());
			txt.close();
		}
	}

	return ok;
}

void ZDLIdgamesTab::downloadDone()
{
	QNetworkReply *reply=fileReply;
	fileReply=NULL;

	if (!reply)
		return;
	reply->deleteLater();

	//Which entry this is was captured when the request went out; the
	//selection may well have moved on since.
	int idx=queueCurrent;
	if (idx<0||idx>=entries.size()) {
		finishQueue();
		return;
	}

	const ZDLIdgamesEntry &entry=entries[idx];
	queueDone++;

	if (reply->error()!=QNetworkReply::NoError) {
		queueFailed<<entry.name()+" - "+ReplyError(reply);
	} else {
		//The description on show, or else the one kept for the entry, so
		//that a batch gets its texts beside its files too.
		QString description=idx==detailsIndex?detailsText:QString();
		if (description.isEmpty()) {
			if (const ZDLIdgamesText *kept=textFor(entry))
				description=kept->text;
		}
		QString error;
		if (!installArchive(reply->readAll(), entry, description, error))
			queueFailed<<entry.name()+" - "+error;
	}

	startNextDownload();
}
