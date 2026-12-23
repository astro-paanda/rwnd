/* Rwnd: goes through what a session recorded. GPL-2.0-or-later. */
#pragma once

#include <QDialog>
#include <QStringList>
#include <QThreadPool>
#include <vector>

class OBSBasic;
class QCheckBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;

class RwndWrapUp : public QDialog {
	Q_OBJECT
	struct Row {
		QString path;
		QCheckBox *keep;
		QLineEdit *name;
		QLabel *picture;
	};
	OBSBasic *main;
	std::vector<Row> rows;
	QThreadPool pool;
	QCheckBox *move;
	QPushButton *folder, *done;
	QLabel *note;
	QString to;

	void count();
	void finish();

public:
	RwndWrapUp(OBSBasic *main, const QStringList &files);
	~RwndWrapUp() override;
};
