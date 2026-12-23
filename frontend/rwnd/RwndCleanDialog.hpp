/* Rwnd: sets up the clean recording. GPL-2.0-or-later. */
#pragma once

#include "RwndClean.hpp"

#include <QDialog>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QTableWidget;

/* false when the profile already uses the advanced output */
bool rwndAdvanced(OBSBasic *main);

class RwndCleanDialog : public QDialog {
	Q_OBJECT
	struct Row {
		OBSSource source;
		bool picture = false, sound = false;
		RwndShow show = RwndShow::Both;
		uint32_t tracks = 0; /* as they'd be without "stream only" or "recording only" */
		bool gameSound = false; /* turn on the capture's own sound */
		QComboBox *where = nullptr, *track = nullptr;
		QCheckBox *heard = nullptr;
	};
	OBSBasic *main;
	uint32_t stream;
	std::vector<Row> rows;
	QCheckBox *on;
	QComboBox *streamSize, *size, *quality, *color, *scene;
	QLabel *disk, *note, *busy;
	QPushButton *fix, *save;
	QTableWidget *table;
	QWidget *rest;

	void collect();
	void add(obs_source_t *source, bool sound);
	void fill();
	void check();
	void separate();
	void useGameSound();
	void apply();

public:
	explicit RwndCleanDialog(OBSBasic *main);
};
