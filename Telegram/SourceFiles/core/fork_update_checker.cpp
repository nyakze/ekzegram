/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "core/fork_update_checker.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "core/version.h"
#include "settings.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QSysInfo>
#include <QtCore/QTimer>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#include <memory>
#include <optional>

#ifndef Q_OS_WIN
#ifndef Q_OS_MACOS
#include <ksandbox.h>
#endif // !Q_OS_MACOS
#endif // !Q_OS_WIN

namespace Core {
namespace ForkUpdate {
namespace {

constexpr auto kFirstCheckDelay = 30 * 1000;
constexpr auto kRecheckInterval = 24 * 60 * 60 * 1000;
constexpr auto kMinIntervalSec = qint64(23 * 60 * 60);

[[nodiscard]] rpl::event_stream<Info> &Found() {
	static auto result = rpl::event_stream<Info>();
	return result;
}

[[nodiscard]] rpl::event_stream<bool> &CheckedNoUpdate() {
	static auto result = rpl::event_stream<bool>();
	return result;
}

[[nodiscard]] bool PortableInstall() {
#if defined Q_OS_WIN || defined Q_OS_MACOS
	return true;
#else // Q_OS_WIN || Q_OS_MACOS
	if (KSandbox::isInside() || KSandbox::isSnap()) {
		return false;
	}
	const auto path = QCoreApplication::applicationFilePath();
	return !path.startsWith(u"/usr/"_q) && !path.startsWith(u"/opt/"_q);
#endif // Q_OS_WIN || Q_OS_MACOS
}

[[nodiscard]] QString PreferredAssetName() {
#if defined Q_OS_WIN
	return QFile::exists(cExeDir() + u"unins000.exe"_q)
		? u"ekzegram-setup.exe"_q
		: u"ekzegram-windows.zip"_q;
#elif defined Q_OS_MACOS
	return QSysInfo::currentCpuArchitecture().startsWith(u"arm"_q)
		? u"ekzegram-macos-arm64.dmg"_q
		: u"ekzegram-macos-x86_64.dmg"_q;
#else // Q_OS_WIN || Q_OS_MACOS
	return u"ekzegram-linux.tar.xz"_q;
#endif // Q_OS_WIN || Q_OS_MACOS
}

struct Version {
	int major = 0;
	int minor = 0;
	int patch = 0;
	int fork = 0;
};

// Parses tags like "v7.4.6-ekzegram3", ignoring everything else
// (drafts, pre-releases and unrelated tags simply don't match).
[[nodiscard]] std::optional<Version> ParseTag(const QString &tag) {
	static const auto pattern = QRegularExpression(
		u"^v(\\d+)\\.(\\d+)\\.(\\d+)-ekzegram(\\d+)$"_q);
	const auto match = pattern.match(tag);
	if (!match.hasMatch()) {
		return std::nullopt;
	}
	return Version{
		.major = match.captured(1).toInt(),
		.minor = match.captured(2).toInt(),
		.patch = match.captured(3).toInt(),
		.fork = match.captured(4).toInt(),
	};
}

[[nodiscard]] bool Newer(const Version &a, const Version &b) {
	if (a.major != b.major) {
		return a.major > b.major;
	} else if (a.minor != b.minor) {
		return a.minor > b.minor;
	} else if (a.patch != b.patch) {
		return a.patch > b.patch;
	}
	return a.fork > b.fork;
}

[[nodiscard]] bool NewerThanCurrent(const Version &version) {
	const auto current = Version{
		.major = AppVersion / 1000000,
		.minor = (AppVersion / 1000) % 1000,
		.patch = AppVersion % 1000,
		.fork = ForkBuildNumber,
	};
	return Newer(version, current);
}

[[nodiscard]] QJsonObject LatestListedRelease(const QJsonDocument &document) {
	if (!document.isArray()) {
		return document.object();
	}
	auto best = QJsonObject();
	auto bestVersion = std::optional<Version>();
	for (const auto &value : document.array()) {
		const auto object = value.toObject();
		if (object.value(u"draft"_q).toBool()) {
			continue;
		}
		const auto parsed = ParseTag(object.value(u"tag_name"_q).toString());
		if (!parsed) {
			continue;
		}
		if (!bestVersion || Newer(*parsed, *bestVersion)) {
			bestVersion = parsed;
			best = object;
		}
	}
	return best;
}

[[nodiscard]] QString AssetDownloadUrl(
		const QJsonObject &release,
		const QString &name) {
	for (const auto &value : release.value(u"assets"_q).toArray()) {
		const auto asset = value.toObject();
		if (asset.value(u"name"_q).toString() == name) {
			return asset.value(u"browser_download_url"_q).toString();
		}
	}
	return QString();
}

class Checker final : public QObject {
public:
	Checker();
	void checkNow();
	void recheck();

private:
	void scheduleNext(int delayMs, bool force = false);
	void perform(bool manual);

	QNetworkAccessManager _manager;
	rpl::lifetime _lifetime;

};

Checker::Checker() {
	scheduleNext(kFirstCheckDelay, true);

	Core::App().settings().checkForUpdatesChanges(
	) | rpl::filter([=](bool enabled) {
		return enabled;
	}) | rpl::on_next([=] {
		scheduleNext(kFirstCheckDelay);
	}, _lifetime);
}

void Checker::scheduleNext(int delayMs, bool force) {
	QTimer::singleShot(delayMs, this, [=] {
		const auto &settings = Core::App().settings();
		if (!settings.checkForUpdates()) {
			scheduleNext(kRecheckInterval);
			return;
		}
		const auto now = QDateTime::currentSecsSinceEpoch();
		if (!force && now - settings.updateCheckLastTime() < kMinIntervalSec) {
			scheduleNext(kRecheckInterval);
			return;
		}
		perform(false);
	});
}

void Checker::checkNow() {
	perform(true);
}

void Checker::recheck() {
	perform(false);
}

void Checker::perform(bool manual) {
	auto request = QNetworkRequest(QUrl(cInstallBetaVersion()
		? u"https://api.github.com/repos/nyakze/ekzegram/releases?per_page=10"_q
		: u"https://api.github.com/repos/nyakze/ekzegram/releases/latest"_q));
	request.setRawHeader("User-Agent", "ekzegram-update-check");
	request.setRawHeader("Accept", "application/vnd.github+json");
	const auto reply = _manager.get(request);
	QObject::connect(reply, &QNetworkReply::finished, this, [=] {
		reply->deleteLater();
		const auto data = reply->readAll();
		const auto error = reply->error();
		auto &settings = Core::App().settings();
		settings.setUpdateCheckLastTime(QDateTime::currentSecsSinceEpoch());
		scheduleNext(kRecheckInterval);
		if (error != QNetworkReply::NoError) {
			if (manual) {
				CheckedNoUpdate().fire(false);
			}
			Core::App().saveSettingsDelayed();
			return;
		}
		const auto document = QJsonDocument::fromJson(data);
		const auto object = LatestListedRelease(document);
		const auto tag = object.value(u"tag_name"_q).toString();
		const auto parsed = ParseTag(tag);
		if (parsed && NewerThanCurrent(*parsed)) {
			settings.setUpdateCheckSeenTag(tag);
			const auto assetName = PreferredAssetName();
			const auto downloadUrl = AssetDownloadUrl(object, assetName);
			Found().fire({
				.tag = tag,
				.url = object.value(u"html_url"_q).toString(),
				.assetName = downloadUrl.isEmpty()
					? QString()
					: assetName,
				.downloadUrl = downloadUrl,
				.manual = manual,
			});
		} else if (manual) {
			CheckedNoUpdate().fire(true);
		}
		Core::App().saveSettingsDelayed();
	});
}

} // namespace

[[nodiscard]] std::unique_ptr<Checker> &Instance() {
	static auto result = std::unique_ptr<Checker>();
	return result;
}

bool Available() {
	return PortableInstall();
}

void Start() {
	if (!Available() || Instance()) {
		return;
	}
	Instance() = std::make_unique<Checker>();
}

void CheckNow() {
	if (!Available()) {
		return;
	}
	if (!Instance()) {
		Instance() = std::make_unique<Checker>();
	}
	Instance()->checkNow();
}

void Recheck() {
	if (Instance()) {
		Instance()->recheck();
	}
}

std::optional<Info> AvailableUpdate() {
	const auto tag = Core::App().settings().updateCheckSeenTag();
	const auto parsed = ParseTag(tag);
	if (!parsed || !NewerThanCurrent(*parsed)) {
		return std::nullopt;
	}
	const auto assetName = PreferredAssetName();
	return Info{
		.tag = tag,
		.url = u"https://github.com/nyakze/ekzegram/releases/tag/"_q + tag,
		.assetName = assetName,
		.downloadUrl = u"https://github.com/nyakze/ekzegram/releases/download/"_q
			+ tag
			+ u"/"_q
			+ assetName,
	};
}

rpl::producer<Info> found() {
	return Found().events();
}

rpl::producer<bool> checkedNoUpdate() {
	return CheckedNoUpdate().events();
}

} // namespace ForkUpdate
} // namespace Core
