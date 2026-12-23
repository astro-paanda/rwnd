#include "RwndUpdate.hpp"
#include "RwndNet.hpp"
#include "RwndUi.hpp"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <QVersionNumber>

#include "moc_RwndUpdate.cpp"

bool RwndUpdate::newer(const QString &a, const QString &b)
{
	return QVersionNumber::fromString(a).normalized() > QVersionNumber::fromString(b).normalized();
}

void RwndUpdate::run()
{
	if (install) {
		QByteArray sha;
		const QString path = QDir::temp().filePath("Rwnd-Setup.exe");
		const QString error = rwnd::download(url, path, sha, [this](int p) { emit progress(p); }, &stop);
		if (stop) {
			return;
		}
		if (!error.isEmpty()) {
			emit none(tr("Couldn’t download the update. ") + error);
		} else if (digest != "sha256:" + QString::fromLatin1(sha.toHex())) {
			QFile::remove(path);
			emit none(tr("The download didn’t match what GitHub lists, so it wasn’t installed."));
		} else {
			emit ready(path);
		}
		return;
	}
	const auto r = rwnd::http(rwnd::endpoint("RWND_UPDATE_URL",
						       "https://api.github.com/repos/" RWND_REPO "/releases/latest"),
				  {"Accept: application/vnd.github+json"}, nullptr, &stop);
	if (stop) {
		return;
	}
	if (!r.ok()) {
		emit none(r.code == 404 ? QString() : tr("Couldn’t reach GitHub. ") + r.error);
		return;
	}
	const QJsonObject release = QJsonDocument::fromJson(r.body).object();
	QString version = release[QLatin1String("tag_name")].toString();
	version.remove('v');
	if (newer(version, rwnd::version)) {
		for (const QJsonValue &a : release[QLatin1String("assets")].toArray()) {
			const QString link = a[QLatin1String("browser_download_url")].toString();
			/* only from this app's own releases, and only with something to check it against */
			if (a[QLatin1String("name")].toString() == "Rwnd-Setup.exe" && a[QLatin1String("digest")].toString().startsWith("sha256:") &&
			    link.startsWith("https://github.com/" RWND_REPO "/releases/download/")) {
				emit found(version, link, a[QLatin1String("digest")].toString());
				return;
			}
		}
	}
	emit none({});
}
