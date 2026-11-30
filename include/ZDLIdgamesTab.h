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

#ifndef _ZDLIDGAMESTAB_H_
#define _ZDLIDGAMESTAB_H_

#include <QtWidgets>
#include <QObject>
#include <QDate>
#include <QHash>
#include <QTimer>
#include <QVector>
#include "ZDLWidget.h"

class QNetworkAccessManager;
class QNetworkReply;

//Left in a folder uZDL unpacked, naming the entry it came from, so
//reinstalling that same entry repairs the folder in place while a folder
//belonging to anything else is left alone.
#define IDGAMES_INSTALL_MARKER ".uzdl-idgames"

//One archive entry, as read out of the mirror's fullsort listing.
struct ZDLIdgamesEntry {
	QString path;	//levels/doom2/Ports/megawads/1024cla2.zip
	qint64 size;
	QDate date;

	ZDLIdgamesEntry(): size(0) {}

	//First path segment: levels, graphics, music, sounds, skins and so on.
	//The archive's own tree is the only classification present for every
	//entry, so it is what the category filter and the Type column work from.
	QString category() const;
	QString name() const;
	//Directory the entry sits in, which is the finer grained classification -
	//levels/doom2/Ports/megawads rather than just levels.
	QString directory() const;
	//newstuff and incoming hold hardlinked copies of recent uploads that
	//also live under their real category.
	bool staging() const;
};

//An entry's .txt as read from a mirror, kept with the size and date the
//entry had then: a new upload under the same name is read again. A text
//that turned out missing is kept empty, so it is not asked for again.
struct ZDLIdgamesText {
	qint64 size;
	QDate date;
	QString text;
	//The upload template's Title, shown beside the file name.
	QString title;
	//What the search matches: the title, author and description, or the
	//whole text when it does not follow the template.
	QString searched;

	ZDLIdgamesText(): size(0) {}
};

//Browses the /idgames archive through one of its public mirrors.
//
//Doomworld's idgames API sits behind a bot check that answers 403 to every
//non-browser client, so this talks to the file mirrors instead. They carry a
//gzipped listing of the whole archive, which is enough to browse and search
//offline once fetched, plus the .txt description beside every entry. The
//API's search by title or description is only to be had from Doomworld's
//own search page, in the browser; here, the texts read so far are kept and
//searched, and with Search descriptions on, those of the listed entries are
//read in the background, one at a time.
class ZDLIdgamesTab: public ZDLWidget {
	Q_OBJECT
	public:
		ZDLIdgamesTab(QWidget *parent=0);
		virtual void rebuild();
		virtual void newConfig();
		//The mirrors of the idgames archive there is to choose from.
		static QStringList mirrors();
		//The upload template's title in an entry's text file, and what a
		//search by title, author or description goes by in it. Also what
		//the PWAD library reads its titles with.
		static void readTemplate(const QString &text, QString &title, QString &searched);
	protected slots:
		void updateIndex();
		void indexDone();
		void filterChanged();
		void sortChanged(int index);
		void mirrorChanged(int index);
		void entrySelected();
		void textDone();
		void download();
		void downloadDone();
		void transferProgress(qint64 received, qint64 total);
		void openDoomworld();
		void searchDoomworld(QAction *field=NULL);
		void readTextsToggled(bool on);
		void readNext();
		void readDone();
	protected:
		void showEvent(QShowEvent *event);
		void hideEvent(QHideEvent *event);
		//A change of theme recolours the link in the index's note.
		void changeEvent(QEvent *event);
	private:
		QString mirror();
		QString indexCachePath();
		QString textCachePath();
		//Read when the tab first shows rather than as uZDL starts, which it
		//would otherwise slow down for a tab that may never be opened.
		void loadTexts();
		void saveTexts();
		//Keeps an entry's text, parses what the search and the Title column
		//go by, and shows the title in the entry's row if it is listed.
		void rememberText(const QString &path, qint64 size, const QDate &date, const QString &text);
		//The text kept for an entry, when it is of the entry as it is now.
		const ZDLIdgamesText *textFor(const ZDLIdgamesEntry &entry) const;
		//What the background reading has to do for the entries listed now,
		//and whether it may go on doing it.
		void scheduleReading();
		bool readingPaused();
		void showStatus();
		//A note above the list once the index is old enough to miss much.
		void showIndexAge();
		//The description pane for the entry at detailsIndex, with the folder
		//it is installed in when it is.
		void showDescription(const QString &text);
		bool loadCachedIndex();
		void saveCachedIndex();
		//Returns false and leaves the existing index untouched when the body
		//held nothing usable, so a mirror serving an error page cannot wipe a
		//working listing.
		bool parseListing(const QByteArray &listing);
		void dropStagingDuplicates();
		void populate();
		void setBusy(bool busy);
		bool havePwadFolder();
		//Reads the install markers in the PWAD folder; marks the rows shown.
		void scanInstalled();
		void markInstalled();
		void startNextDownload();
		void finishQueue();
		bool installArchive(const QByteArray &zip, const ZDLIdgamesEntry &entry, const QString &description, QString &error);

		QComboBox *mirrorBox;
		QComboBox *categoryBox;
		QComboBox *sortBox;
		QComboBox *ageBox;
		QLineEdit *searchBox;
		QCheckBox *readTexts;
		QToolButton *btnSearchDoomworld;
		QSplitter *idgamesSplit;
		QTreeWidget *results;
		QPlainTextEdit *details;
		QPushButton *btnUpdate;
		QPushButton *btnDownload;
		QPushButton *btnDoomworld;
		QLabel *status;
		QLabel *indexAge;

		QNetworkAccessManager *nam;
		QNetworkReply *indexReply;
		QNetworkReply *textReply;
		QNetworkReply *fileReply;

		//Texts read so far, by archive path.
		QHash<QString, ZDLIdgamesText> texts;
		bool textsLoaded;
		int textsUnsaved;
		//The row each listed entry is in, by archive path, for its title to
		//be filled in as its text arrives.
		QHash<QString, QTreeWidgetItem*> rowOf;
		//The listing's own line in the status bar, which the background
		//reading adds its progress to.
		QString listStatus;

		//Background reading: the listed entries still to read, in the order
		//listed, one request at a time with a pause between them. Which
		//entry a request is for is kept by path and as it was then, since
		//an index update renumbers the entries.
		QVector<int> readQueue;
		QNetworkReply *readReply;
		QTimer *readTimer;
		QString readPath;
		qint64 readSize;
		QDate readDate;
		int readListed;
		//Set when a mirror fails a request, which stops the reading until
		//the listing or the mirror changes, rather than keep asking.
		QString readError;

		QVector<ZDLIdgamesEntry> entries;
		//Entries already in the PWAD folder, by archive path, with the folder
		//each sits in. Rebuilt from the install markers whenever the tab shows.
		QHash<QString, QString> installed;
		//Newest upload the index knows about, which is what "last 7 days" and
		//the like are measured against - not today, so a stale index narrows
		//honestly instead of silently returning nothing.
		QDate indexDate;

		//Entry the description pane is about, and the description itself.
		//Kept apart from the pane because the pane also holds placeholders and
		//error strings; an install must never write those. A description is
		//only usable when detailsIndex matches AND detailsText is non-empty -
		//the index is set when the fetch starts, the text only when it lands.
		int detailsIndex;
		QString detailsText;

		//Downloads run one at a time, in order, so a batch cannot open a
		//dozen sockets at a volunteer-run mirror at once.
		QVector<int> queue;
		//Both captured when the batch starts. Re-reading either per item would
		//split a batch across two mirrors or two folders if the user changed
		//one underneath it - nothing outside this tab is disabled meanwhile.
		QString queueMirror;
		QString queuePwadDir;
		int queueCurrent;
		int queueTotal;
		int queueDone;
		QStringList queueFailed;
};

#endif
