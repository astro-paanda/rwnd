#include "RwndSound.hpp"

#include <QFileInfo>
#include <QStringList>
#include <algorithm>

#ifdef _WIN32
#include <Windows.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <util/windows/ComPtr.hpp>
#endif

/* OBS's own device channels are 1 to 6; scenes use 0 */
static constexpr uint32_t firstChannel = 12, lastChannel = 40;

#ifdef RWND_TEST
static const char *kind = "ffmpeg_source";
#else
static const char *kind = "wasapi_process_output_capture";
#endif

bool RwndSound::possible()
{
	return obs_source_get_display_name(kind) != nullptr;
}

bool RwndSound::isApp(obs_source_t *source)
{
	OBSDataAutoRelease p = obs_source_get_private_settings(source);
	return obs_data_get_bool(p, "rwnd_app");
}

QString RwndSound::exeOf(obs_source_t *source)
{
	OBSDataAutoRelease p = obs_source_get_private_settings(source);
	return QString::fromUtf8(obs_data_get_string(p, "rwnd_exe"));
}

void RwndSound::keep(obs_source_t *source)
{
	if (!isApp(source)) {
		return;
	}
	for (uint32_t i = firstChannel; i <= lastChannel; i++) {
		OBSSourceAutoRelease there = obs_get_output_source(i);
		if (there.Get() == source) {
			return;
		}
		if (!there) {
			obs_set_output_source(i, source);
			return;
		}
	}
}

static std::vector<OBSSource> added()
{
	std::vector<OBSSource> list;
	for (uint32_t i = firstChannel; i <= lastChannel; i++) {
		OBSSourceAutoRelease s = obs_get_output_source(i);
		if (s && RwndSound::isApp(s)) {
			list.emplace_back(s.Get());
		}
	}
	return list;
}

#if defined(_WIN32) && !defined(RWND_TEST)
/* the name an app gives itself: "Discord", not "Discord.exe" */
static QString describe(const wchar_t *path)
{
	DWORD zero, n = GetFileVersionInfoSizeW(path, &zero);
	std::vector<char> data(n);
	struct Lang {
		WORD language, page;
	} *lang = nullptr;
	UINT size = 0;
	if (n && GetFileVersionInfoW(path, 0, n, data.data()) &&
	    VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void **>(&lang), &size) && size >= sizeof(Lang)) {
		wchar_t key[80], *text = nullptr;
		swprintf(key, 80, L"\\StringFileInfo\\%04x%04x\\FileDescription", lang->language, lang->page);
		if (VerQueryValueW(data.data(), key, reinterpret_cast<void **>(&text), &size) && size > 1) {
			return QString::fromWCharArray(text).trimmed();
		}
	}
	return {};
}

static void sounding(std::vector<RwndSoundApp> &list)
{
	ComPtr<IMMDeviceEnumerator> devices;
	if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
				    reinterpret_cast<void **>(devices.Assign())))) {
		return;
	}
	ComPtr<IMMDeviceCollection> outputs;
	UINT count = 0;
	if (FAILED(devices->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, outputs.Assign())) || FAILED(outputs->GetCount(&count))) {
		return;
	}
	for (UINT d = 0; d < count; d++) {
		ComPtr<IMMDevice> device;
		ComPtr<IAudioSessionManager2> manager;
		ComPtr<IAudioSessionEnumerator> sessions;
		int n = 0;
		if (FAILED(outputs->Item(d, device.Assign())) ||
		    FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
					    reinterpret_cast<void **>(manager.Assign()))) ||
		    FAILED(manager->GetSessionEnumerator(sessions.Assign())) || FAILED(sessions->GetCount(&n))) {
			continue;
		}
		for (int i = 0; i < n; i++) {
			ComPtr<IAudioSessionControl> session;
			ComPtr<IAudioSessionControl2> more;
			DWORD pid = 0;
			if (FAILED(sessions->GetSession(i, session.Assign())) ||
			    FAILED(session->QueryInterface(__uuidof(IAudioSessionControl2), reinterpret_cast<void **>(more.Assign()))) ||
			    FAILED(more->GetProcessId(&pid)) || !pid || pid == GetCurrentProcessId()) {
				continue;
			}
			HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
			wchar_t path[1024];
			DWORD length = 1024;
			const bool ok = p && QueryFullProcessImageNameW(p, 0, path, &length);
			if (p) {
				CloseHandle(p);
			}
			if (!ok) {
				continue;
			}
			RwndSoundApp a;
			a.exe = QString::fromWCharArray(path, int(length)).section('\\', -1);
			const bool known = std::any_of(list.begin(), list.end(),
						       [&](const RwndSoundApp &x) { return !x.exe.compare(a.exe, Qt::CaseInsensitive); });
			if (known) {
				continue;
			}
			a.name = describe(path);
			if (a.name.isEmpty()) {
				a.name = a.exe.section('.', 0, -2);
			}
			list.push_back(a);
		}
	}
}
#else
static void sounding(std::vector<RwndSoundApp> &list)
{
#ifdef RWND_TEST
	for (const QString &x : qEnvironmentVariable("RWND_APPS").split(',', Qt::SkipEmptyParts)) {
		const QString exe = x.section('=', 0, 0);
		if (std::none_of(list.begin(), list.end(), [&](const RwndSoundApp &a) { return a.exe == exe; })) {
			list.push_back({exe, x.section('=', 1), {}});
		}
	}
#else
	(void)list;
#endif
}
#endif

std::vector<RwndSoundApp> RwndSound::apps()
{
	std::vector<RwndSoundApp> list;
	for (const OBSSource &s : added()) {
		list.push_back({exeOf(s), QString::fromUtf8(obs_source_get_name(s)), s});
	}
	sounding(list);
	return list;
}

/* OBS's "title:class:program" with the program deciding, so any window of the app will do */
static QByteArray windowOf(const QString &exe)
{
	return QString("::%1").arg(QString(exe).replace("#", "#22").replace(":", "#3A")).toUtf8();
}

void RwndSound::follow(const QString &exe)
{
	for (const OBSSource &s : added()) {
		if (exeOf(s) == gameExe) {
			OBSDataAutoRelease set = obs_data_create();
			obs_data_set_string(set, "window", windowOf(exe).constData());
			obs_data_set_int(set, "priority", 2);
			obs_source_update(s, set);
		}
	}
}

OBSSource RwndSound::add(const QString &exe, const QString &name)
{
	for (const OBSSource &s : added()) {
		if (!exeOf(s).compare(exe, Qt::CaseInsensitive)) {
			return s;
		}
	}
	OBSDataAutoRelease set = obs_data_create();
#ifdef RWND_TEST
	obs_data_set_string(set, "local_file", qPrintable(qEnvironmentVariable("RWND_APP_DIR") + "/" + exe + ".wav"));
	obs_data_set_bool(set, "looping", true);
#else
	if (exe != gameExe) {
		obs_data_set_string(set, "window", windowOf(exe).constData());
	}
	obs_data_set_int(set, "priority", 2);
#endif
	QString use = name;
	for (int i = 2;; i++) {
		OBSSourceAutoRelease taken = obs_get_source_by_name(use.toUtf8().constData());
		if (!taken) {
			break;
		}
		use = name + " " + QString::number(i);
	}
	OBSSourceAutoRelease s = obs_source_create(kind, use.toUtf8().constData(), set, nullptr);
	if (!s) {
		return nullptr;
	}
	OBSDataAutoRelease p = obs_source_get_private_settings(s);
	obs_data_set_bool(p, "rwnd_app", true);
	obs_data_set_string(p, "rwnd_exe", exe.toUtf8().constData());
	keep(s);
	return s.Get();
}

void RwndSound::remove(obs_source_t *source)
{
	for (uint32_t i = firstChannel; i <= lastChannel; i++) {
		OBSSourceAutoRelease s = obs_get_output_source(i);
		if (s.Get() == source) {
			obs_set_output_source(i, nullptr);
		}
	}
	obs_source_remove(source);
}
