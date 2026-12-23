/* Rwnd: one window for everything that runs by itself. GPL-2.0-or-later. */
#pragma once

#include "RwndOutputs.hpp"

#include <QDialog>
#include <functional>
#include <vector>

class OBSBasic;
class QComboBox;
class QLabel;
class QListWidget;
class QStackedWidget;
class QVBoxLayout;

class RwndSetup : public QDialog {
	Q_OBJECT
	OBSBasic *main;
	QListWidget *pages;
	QStackedWidget *stack;
	QVBoxLayout *places = nullptr, *sounds = nullptr;
	QLabel *upload = nullptr;
	std::vector<RwndPlace> list;

	QVBoxLayout *page(const QString &name, const QString &words);
	void tick(QVBoxLayout *to, const char *section, const char *name, const QString &text, const QString &more = {});
	void automatic();
	void live();
	void sound();
	void files();
	void fillPlaces();
	void savePlaces();
	void fillSounds();
	void squad();
	void restart(const QString &what);

public:
	enum Page { Automatic, Live, Sound, Files };
	RwndSetup(OBSBasic *main, Page first = Automatic);
};
