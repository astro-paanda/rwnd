#include "RwndWrapUp.hpp"
#include "RwndMoments.hpp"
#include "RwndSession.hpp"
#include "RwndUi.hpp"

#include <widgets/OBSBasic.hpp>

#include <QCheckBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QThread>
#include <QUrl>
#include <QVBoxLayout>

#include "moc_RwndWrapUp.cpp"

RwndWrapUp::RwndWrapUp(OBSBasic *main_, const QStringList &files) : QDialog(main_), main(main_)
{
	setAttribute(Qt::WA_DeleteOnClose);
	setWindowTitle(tr("What you recorded"));
	resize(720, 620);
	pool.setMaxThreadCount(1);
	auto column = new QVBoxLayout(this);
	column->setContentsMargins(16, 16, 16, 16);
	column->setSpacing(10);
	auto words = new QLabel(tr("Untick what you don’t want. It goes to the Recycle Bin when you press the button below."), this);
	words->setObjectName("rwndSoft");
	words->setWordWrap(true);
	column->addWidget(words);

	auto scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	auto inside = new QWidget;
	auto list = new QVBoxLayout(inside);
	list->setContentsMargins(0, 0, 8, 0);
	list->setSpacing(10);
	for (const QString &path : files) {
		const QFileInfo f(path);
		if (!f.exists()) {
			continue;
		}
		Row r;
		r.path = path;
		auto line = new QHBoxLayout();
		line->setSpacing(12);
		r.keep = new QCheckBox(inside);
		r.keep->setChecked(true);
		r.keep->setAccessibleName(tr("Keep %1").arg(f.completeBaseName()));
		line->addWidget(r.keep);
		r.picture = new QLabel(inside);
		r.picture->setObjectName("rwndPicture");
		r.picture->setFixedSize(128, 72);
		r.picture->setAlignment(Qt::AlignCenter);
		line->addWidget(r.picture);
		auto text = new QVBoxLayout();
		text->setSpacing(4);
		r.name = new QLineEdit(f.completeBaseName(), inside);
		r.name->setAccessibleName(tr("Name"));
		text->addStretch(1);
		text->addWidget(r.name);
		auto facts = new QLabel(QLocale().formattedDataSize(f.size(), 1, QLocale::DataSizeTraditionalFormat), inside);
		facts->setObjectName("rwndSoft");
		text->addWidget(facts);
		text->addStretch(1);
		line->addLayout(text, 1);
		auto play = new QPushButton(tr("Play"), inside);
		play->setAutoDefault(false);
		connect(play, &QPushButton::clicked, this, [path] { QDesktopServices::openUrl(QUrl::fromLocalFile(path)); });
		line->addWidget(play);
		list->addLayout(line);
		connect(r.keep, &QCheckBox::toggled, this, [this, name = r.name](bool on) {
			name->setEnabled(on);
			count();
		});
		rows.push_back(r);
		QPointer<QLabel> picture = r.picture, about = facts;
		pool.start([this, path, picture, about] {
			qint64 ms = 0;
			const QImage image = rwndFrameOf(path, ms);
			QMetaObject::invokeMethod(this, [picture, about, image, ms] {
				if (picture && !image.isNull()) {
					picture->setPixmap(QPixmap::fromImage(
						image.scaled(picture->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
				}
				if (about && ms > 0) {
					const qint64 s = (ms + 500) / 1000;
					about->setText(QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0')) + "  ·  " + about->text());
				}
			});
		});
	}
	list->addStretch(1);
	scroll->setWidget(inside);
	column->addWidget(scroll, 1);

	to = QT_UTF8(config_get_string(main->Config(), "RwndSession", "SendTo"));
	auto where = new QHBoxLayout();
	move = new QCheckBox(this);
	folder = new QPushButton(this);
	folder->setAutoDefault(false);
	where->addWidget(move);
	where->addWidget(folder);
	where->addStretch(1);
	column->addLayout(where);
	auto name = [this] {
		const bool any = !to.isEmpty();
		move->setText(any ? tr("Move what I keep to “%1”").arg(QDir(to).dirName()) : tr("Move what I keep to an editing folder"));
		move->setToolTip(QDir::toNativeSeparators(to));
		folder->setText(any ? tr("Change") : tr("Choose"));
		move->setEnabled(any);
		move->setChecked(any);
	};
	name();
	connect(folder, &QPushButton::clicked, this, [this, name] {
		const QString f = QFileDialog::getExistingDirectory(this, tr("Where should the files you keep go?"), to);
		if (!f.isEmpty()) {
			to = f;
			config_set_string(main->Config(), "RwndSession", "SendTo", QT_TO_UTF8(to));
			config_save_safe(main->Config(), "tmp", nullptr);
			name();
		}
	});
	note = new QLabel(this);
	note->setWordWrap(true);
	note->hide();
	column->addWidget(note);
	auto ends = new QDialogButtonBox(this);
	auto later = ends->addButton(tr("Not now"), QDialogButtonBox::RejectRole);
	later->setAutoDefault(false);
	done = ends->addButton(QString(), QDialogButtonBox::AcceptRole);
	done->setObjectName("rwndPrimary");
	RwndBar::look(done, "");
	connect(ends, &QDialogButtonBox::accepted, this, &RwndWrapUp::finish);
	connect(ends, &QDialogButtonBox::rejected, this, &QDialog::reject);
	column->addWidget(ends);
	count();
}

RwndWrapUp::~RwndWrapUp()
{
	pool.clear();
	pool.waitForDone();
}

void RwndWrapUp::count()
{
	const auto kept = std::count_if(rows.begin(), rows.end(), [](const Row &r) { return r.keep->isChecked(); });
	const auto gone = qsizetype(rows.size()) - kept;
	done->setText(!gone ? tr("Keep all %1").arg(kept) : !kept ? tr("Delete all") : tr("Keep %1, delete %2").arg(kept).arg(gone));
}

/* moving to another drive copies gigabytes, so it happens after the window has closed */
void RwndWrapUp::finish()
{
	static const QRegularExpression bad("[\\\\/:*?\"<>|]");
	struct Job {
		QString from, to;
	};
	std::vector<Job> jobs;
	QStringList stuck, gone;
	for (const Row &r : rows) {
		const QFileInfo f(r.path);
		if (!f.exists()) {
			continue;
		}
		if (!r.keep->isChecked()) {
			if (!QFile::moveToTrash(r.path)) {
				stuck << f.fileName();
			} else {
				gone << r.path;
				/* the Premiere file of a recording that is gone has nothing left to open */
				const QString sheet = f.path() + "/" + f.completeBaseName() + " (Premiere).xml";
				if (QFileInfo::exists(sheet)) {
					QFile::moveToTrash(sheet);
				}
			}
			continue;
		}
		QString name = r.name->text().trimmed().remove(bad);
		if (name.isEmpty()) {
			name = f.completeBaseName();
		}
		const bool away = move->isChecked() && !to.isEmpty();
		const QDir dir(away ? to : f.path());
		QString target = dir.filePath(name + "." + f.suffix());
		if (QFileInfo(target) == f) {
			continue;
		}
		for (int i = 2; QFileInfo::exists(target); i++) {
			target = dir.filePath(QString("%1 (%2).%3").arg(name).arg(i).arg(f.suffix()));
		}
		jobs.push_back({r.path, target});
	}
	if (!stuck.isEmpty()) {
		rwndSaid(tr("Couldn’t delete %1. It may be open in another app.").arg(stuck.join(", ")), true);
	}
	if (!jobs.empty()) {
		if (move->isChecked()) {
			main->RwndMessage(tr("Moving your files."));
		}
		auto t = QThread::create([jobs, gone, m = main] {
			QStringList failed;
			/* the Premiere files point at the videos, so they move along and learn the new places */
			auto url = [](const QString &path) { return ("<pathurl>" + rwndFileUrl(path) + "</pathurl>").toUtf8(); };
			struct Sheet {
				QString path, to;
				QByteArray text;
			};
			std::vector<Sheet> sheets;
			for (const Job &j : jobs) {
				const QFileInfo a(j.from), b(j.to);
				const QString path = a.path() + "/" + a.completeBaseName() + " (Premiere).xml";
				QFile f(path);
				if (f.open(QIODevice::ReadOnly)) {
					sheets.push_back({path, b.path() + "/" + b.completeBaseName() + " (Premiere).xml", f.readAll()});
				}
			}
			for (const Job &j : jobs) {
				/* the original is only removed once the whole copy is there */
				if (QFile::rename(j.from, j.to)) {
					for (Sheet &x : sheets) {
						x.text.replace(url(j.from), url(j.to));
					}
					continue;
				}
				failed << QFileInfo(j.from).fileName();
			}
			for (Sheet &x : sheets) {
				/* every video has a line of its own */
				QByteArrayList lines = x.text.split('\n');
				for (const QString &g : gone) {
					lines.removeIf([&](const QByteArray &l) { return l.contains(url(g)); });
				}
				x.text = lines.join('\n');
				QFile f(x.to);
				if (f.open(QIODevice::WriteOnly) && f.write(x.text) == x.text.size() && x.to != x.path) {
					f.close();
					QFile::remove(x.path);
				}
			}
			QMetaObject::invokeMethod(m, [failed] {
				if (failed.isEmpty()) {
					rwndSaid(OBSBasic::tr("Your files are in place."));
				} else {
					rwndSaid(OBSBasic::tr("Couldn’t move or rename %1. It is still where it was.").arg(failed.join(", ")), true);
				}
			});
		});
		connect(t, &QThread::finished, t, &QObject::deleteLater);
		t->start();
	}
	accept();
}
