/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "api/api_transcribes.h"

#include "api/api_text_entities.h"
#include "apiwrap.h"
#include "core/file_location.h"
#include "data/data_channel.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_helpers.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_app_config.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "settings/sections/settings_dictation.h"
#include "speech/speech_settings.h"
#include "speech/speech_transcriber.h"
#include "spellcheck/spellcheck_types.h"
#include "ui/layers/generic_box.h"
#include "window/window_session_controller.h"

#include <gsl/util>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonParseError>
#include <QtCore/QUrl>
#include <QtNetwork/QHttpMultiPart>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Api {
namespace {

constexpr auto kShownTextLimit = 0x8000; // Ui::Text::String parses no more

[[nodiscard]] DocumentData *ItemDocument(not_null<HistoryItem*> item) {
	const auto media = item->media();
	return media ? media->document() : nullptr;
}

[[nodiscard]] int Milliseconds(float64 seconds) {
	return int(base::SafeRound(seconds * 1000.));
}

void AppendUnits(
		Transcribes::Entry &entry,
		const std::vector<Speech::Transcriber::Unit> &units) {
	for (const auto &unit : units) {
		if (!entry.result.isEmpty() && !unit.join) {
			entry.result.append(QChar(' '));
		}
		const auto from = int(entry.result.size());
		entry.result.append(unit.text);
		entry.units.push_back({
			.from = from,
			.till = int(entry.result.size()),
			.startMs = Milliseconds(unit.start),
			.endMs = Milliseconds(unit.end),
		});
	}
}

void ShowDictationSettings(not_null<HistoryItem*> item) {
	const auto peer = item->history()->peer;
	if (const auto window = peer->session().tryResolveWindow(peer)) {
		window->show(Box(Settings::DictationBox, window->uiShow()));
	}
}

} // namespace

Transcribes::Transcribes(not_null<ApiWrap*> api)
: _session(&api->session())
, _api(&api->instance()) {
	crl::on_main(_session, [=] {
		Speech::VoiceOnDeviceValue(
			_session
		) | rpl::on_next([=](bool onDevice) {
			setOnDevice(onDevice);
		}, _session->lifetime());

		_session->account().sessionChanges(
		) | rpl::on_next([=] {
			_localId = FullMsgId();
			_local = nullptr;
		}, _session->lifetime());
	});
}

Transcribes::~Transcribes() = default;

bool Transcribes::isRated(not_null<HistoryItem*> item) const {
	const auto transcriptionId = entry(item).transcriptionId;
	return transcriptionId
		&& _session->settings().isTranscriptionRated(transcriptionId);
}

void Transcribes::rate(not_null<HistoryItem*> item, bool isGood) {
	const auto transcriptionId = entry(item).transcriptionId;
	if (!transcriptionId) {
		return;
	}
	_api.request(MTPmessages_RateTranscribedAudio(
		item->history()->peer->input(),
		MTP_int(item->id),
		MTP_long(transcriptionId),
		MTP_bool(isGood))).send();
	_session->settings().markTranscriptionAsRated(transcriptionId);
	_session->saveSettings();
}

bool Transcribes::freeFor(not_null<HistoryItem*> item) const {
	if (const auto channel = item->history()->peer->asMegagroup()) {
		const auto owner = &channel->owner();
		return channel->levelHint() >= owner->groupFreeTranscribeLevel();
	}
	return false;
}

bool Transcribes::trialsSupport() {
	if (!_trialsSupport) {
		const auto count = _session->appConfig().get<int>(
			u"transcribe_audio_trial_weekly_number"_q,
			0);
		const auto until = _session->appConfig().get<int>(
			u"transcribe_audio_trial_cooldown_until"_q,
			0);
		_trialsSupport = (count > 0) || (until > 0);
	}
	return *_trialsSupport;
}

TimeId Transcribes::trialsRefreshAt() {
	if (_trialsRefreshAt < 0) {
		_trialsRefreshAt = _session->appConfig().get<int>(
			u"transcribe_audio_trial_cooldown_until"_q,
			0);
	}
	return _trialsRefreshAt;
}

int Transcribes::trialsCount() {
	if (_trialsCount < 0) {
		_trialsCount = _session->appConfig().get<int>(
			u"transcribe_audio_trial_weekly_number"_q,
			-1);
		return std::max(_trialsCount, 0);
	}
	return _trialsCount;
}

crl::time Transcribes::trialsMaxLengthMs() const {
	return 1000 * _session->appConfig().get<int>(
		u"transcribe_audio_trial_duration_max"_q,
		300);
}

void Transcribes::toggle(not_null<HistoryItem*> item) {
	const auto id = item->fullId();
	auto i = _map.find(id);
	if (i == _map.end()) {
		if (groq(item)) {
			transcribeWithGroq(item);
		} else if (onDevice(item)) {
			transcribeLocally(item);
		} else {
			load(item);
		}
		_session->data().requestItemResize(item);
	} else if (i->second.local
		&& (i->second.pending || i->second.result.isEmpty())) {
		forget(id);
		_session->data().requestItemResize(item);
	} else if (!i->second.requestId) {
		i->second.shown = !i->second.shown;
		if (i->second.roundview) {
			_session->data().requestItemViewRefresh(item);
		}
		_session->data().requestItemResize(item);
	}
}

void Transcribes::toggleSummary(not_null<HistoryItem*> item) {
	const auto id = item->fullId();
	auto i = _summaries.find(id);
	if (i == _summaries.end()) {
		summarize(item);
	} else if (!i->second.loading) {
		auto &entry = i->second;
		if (entry.result.empty()) {
			summarize(item);
		} else {
			entry.shown = entry.premiumRequired ? false : !entry.shown;
			_session->data().requestItemResize(item);
			if (entry.shown) {
				_session->data().requestItemShowHighlight(item);
			}
		}
	}
}

const Transcribes::Entry &Transcribes::entry(
		not_null<HistoryItem*> item) const {
	static auto empty = Entry();
	const auto i = _map.find(item->fullId());
	return (i != _map.end()) ? i->second : empty;
}

bool Transcribes::onDevice(not_null<HistoryItem*> item) const {
	if (!_onDevice) {
		return false;
	}
	const auto document = ItemDocument(item);
	return document && document->isVoiceMessage();
}

bool Transcribes::groq(not_null<HistoryItem*> item) const {
	if (Speech::GroqApiKey().isEmpty()) {
		return false;
	}
	const auto document = ItemDocument(item);
	return document && document->isVoiceMessage();
}

const SummaryEntry &Transcribes::summary(
		not_null<const HistoryItem*> item) const {
	static const auto empty = SummaryEntry();
	const auto i = _summaries.find(item->fullId());
	return (i != _summaries.end()) ? i->second : empty;
}

void Transcribes::apply(const MTPDupdateTranscribedAudio &update) {
	const auto id = update.vtranscription_id().v;
	const auto i = _ids.find(id);
	if (i == _ids.end()) {
		return;
	}
	const auto j = _map.find(i->second);
	if (j == _map.end()) {
		return;
	}
	const auto text = qs(update.vtext());
	j->second.result = text;
	j->second.pending = update.is_pending();
	if (const auto item = _session->data().message(i->second)) {
		if (j->second.roundview) {
			_session->data().requestItemViewRefresh(item);
		}
		_session->data().requestItemResize(item);
	}
}

void Transcribes::load(not_null<HistoryItem*> item) {
	if (!item->isHistoryEntry() || item->isLocal()) {
		return;
	}
	const auto toggleRound = [](not_null<HistoryItem*> item, Entry &entry) {
		if (const auto media = item->media()) {
			if (const auto document = media->document()) {
				if (document->isVideoMessage()) {
					entry.roundview = true;
					document->owner().requestItemViewRefresh(item);
				}
			}
		}
	};
	const auto id = item->fullId();
	const auto requestId = _api.request(MTPmessages_TranscribeAudio(
		item->history()->peer->input(),
		MTP_int(item->id)
	)).done([=](const MTPmessages_TranscribedAudio &result) {
		const auto &data = result.data();

		{
			const auto trialsCountChanged = data.vtrial_remains_num()
				&& (_trialsCount != data.vtrial_remains_num()->v);
			if (trialsCountChanged) {
				_trialsCount = data.vtrial_remains_num()->v;
			}
			const auto refreshAtChanged = data.vtrial_remains_until_date()
				&& (_trialsRefreshAt != data.vtrial_remains_until_date()->v);
			if (refreshAtChanged) {
				_trialsRefreshAt = data.vtrial_remains_until_date()->v;
			}
			if (trialsCountChanged) {
				ShowTrialTranscribesToast(_trialsCount, _trialsRefreshAt);
			}
		}

		auto &entry = _map[id];
		entry.requestId = 0;
		entry.pending = data.is_pending();
		entry.result = qs(data.vtext());
		entry.transcriptionId = data.vtranscription_id().v;
		_ids.emplace(entry.transcriptionId, id);
		if (const auto item = _session->data().message(id)) {
			toggleRound(item, entry);
			_session->data().requestItemResize(item);
		}
	}).fail([=](const MTP::Error &error) {
		auto &entry = _map[id];
		entry.requestId = 0;
		entry.pending = false;
		entry.failed = true;
		if (error.type() == u"MSG_VOICE_TOO_LONG"_q) {
			entry.toolong = true;
		}
		if (const auto item = _session->data().message(id)) {
			toggleRound(item, entry);
			_session->data().requestItemResize(item);
		}
	}).send();
	const auto document = ItemDocument(item);
	auto &entry = _map.emplace(id).first->second;
	entry.requestId = requestId;
	entry.shown = true;
	entry.failed = false;
	entry.pending = false;
	entry.round = document && document->isVideoMessage();
}

void Transcribes::transcribeLocally(not_null<HistoryItem*> item) {
	if (!item->isHistoryEntry() || item->isLocal()) {
		return;
	} else if (const auto previous = _localId) {
		forget(previous);
		requestResize(previous);
	}
	const auto id = item->fullId();
	auto &entry = _map.emplace(id).first->second;
	entry.shown = true;
	entry.pending = true;
	entry.local = true;
	_localId = id;
	_local = std::make_unique<Speech::Transcriber>(
		ItemDocument(item),
		id,
		[=](std::vector<Speech::Transcriber::Unit> units) {
			auto &entry = _map[id];
			const auto shown = (entry.result.size() < kShownTextLimit);
			AppendUnits(entry, units);
			if (shown) {
				requestResize(id);
			}
		},
		[=](Speech::TranscriptionResult result) {
			localFinished(id, result);
		});
	_local->start();
}

void Transcribes::localFinished(
		FullMsgId id,
		Speech::TranscriptionResult result) {
	using Result = Speech::TranscriptionResult;
	_localId = FullMsgId();
	_local = nullptr;
	auto &entry = _map[id];
	entry.pending = false;
	if (result == Result::Done) {
		entry.unrecognized = entry.result.isEmpty();
	} else if (result == Result::TooLong) {
		entry.failed = true;
		entry.toolong = true;
	} else {
		_map.remove(id);
	}
	if (const auto item = _session->data().message(id)) {
		_session->data().requestItemResize(item);
		if (result == Result::Unavailable) {
			ShowDictationSettings(item);
		}
	}
}

void Transcribes::transcribeWithGroq(not_null<HistoryItem*> item) {
	if (!item->isHistoryEntry() || item->isLocal()) {
		return;
	}
	const auto document = ItemDocument(item);
	if (!document
		|| !document->isVoiceMessage()
		|| Speech::GroqApiKey().isEmpty()) {
		return;
	} else if (const auto previous = _groqId) {
		forget(previous);
		requestResize(previous);
	}
	const auto id = item->fullId();
	auto &entry = _map.emplace(id).first->second;
	entry.shown = true;
	entry.pending = true;
	entry.failed = false;
	entry.toolong = false;
	entry.unrecognized = false;
	entry.result.clear();
	entry.units.clear();
	_groqId = id;
	_groqDocument = document;
	_groqMedia = document->createMediaView();
	if (!_groqMedia->loaded(true) && !document->loading()) {
		document->save(Data::FileOrigin(id), QString());
	}
	checkGroqLoaded();
}

void Transcribes::checkGroqLoaded() {
	if (!_groqMedia || !_groqDocument) {
		return;
	} else if (_groqMedia->loaded(true)) {
		_groqLoad.destroy();
		sendGroqRequest();
	} else if (!_groqDocument->loading()) {
		groqFinished(_groqId, QString(), QString());
	} else if (!_groqLoad) {
		_groqDocument->owner().documentLoadProgress(
		) | rpl::filter([=](not_null<DocumentData*> document) {
			return (document == _groqDocument);
		}) | rpl::on_next([=] {
			checkGroqLoaded();
		}, _groqLoad);
	}
}

void Transcribes::sendGroqRequest() {
	const auto id = _groqId;
	const auto document = _groqDocument;
	auto bytes = _groqMedia ? _groqMedia->bytes() : QByteArray();
	if (bytes.isEmpty()) {
		const auto location = document->location(true);
		if (location.accessEnable()) {
			const auto guard = gsl::finally([&] {
				location.accessDisable();
			});
			auto file = QFile(location.name());
			if (file.open(QIODevice::ReadOnly)) {
				bytes = file.readAll();
			}
		}
	}
	_groqMedia = nullptr;
	_groqLoad.destroy();
	const auto key = Speech::GroqApiKey();
	if (bytes.isEmpty() || key.isEmpty()) {
		groqFinished(id, QString(), QString());
		return;
	}

	auto multipart = std::make_unique<QHttpMultiPart>(
		QHttpMultiPart::FormDataType);

	auto filePart = QHttpPart();
	filePart.setHeader(QNetworkRequest::ContentTypeHeader, u"audio/ogg"_q);
	filePart.setHeader(
		QNetworkRequest::ContentDispositionHeader,
		u"form-data; name=\"file\"; filename=\"voice.ogg\""_q);
	filePart.setBody(bytes);
	multipart->append(filePart);

	auto modelPart = QHttpPart();
	modelPart.setHeader(
		QNetworkRequest::ContentDispositionHeader,
		u"form-data; name=\"model\""_q);
	modelPart.setBody("whisper-large-v3-turbo");
	multipart->append(modelPart);

	auto request = QNetworkRequest(
		QUrl(u"https://api.groq.com/openai/v1/audio/transcriptions"_q));
	request.setRawHeader("Authorization", "Bearer " + key.toUtf8());
	request.setTransferTimeout(60000);

	const auto raw = multipart.get();
	const auto reply = _network.post(request, multipart.release());
	raw->setParent(reply);
	QObject::connect(reply, &QNetworkReply::finished, reply, [=] {
		const auto body = reply->readAll();
		const auto error = reply->error();
		const auto errorText = reply->errorString();
		reply->deleteLater();
		if (error != QNetworkReply::NoError) {
			const auto parsed = QJsonDocument::fromJson(body);
			const auto server = parsed.isObject()
				? parsed.object().value(u"error"_q
					).toObject().value(u"message"_q).toString()
				: QString();
			groqFinished(
				id,
				QString(),
				server.isEmpty() ? errorText : server);
			return;
		}
		auto parseError = QJsonParseError();
		const auto parsed = QJsonDocument::fromJson(body, &parseError);
		const auto text = (parseError.error == QJsonParseError::NoError)
			&& parsed.isObject()
			? parsed.object().value(u"text"_q).toString().trimmed()
			: QString();
		if (text.isEmpty()) {
			groqFinished(id, QString(), QString::fromUtf8(body).mid(0, 200));
		} else {
			groqFinished(id, text, QString());
		}
	});
}

void Transcribes::groqFinished(
		FullMsgId id,
		const QString &text,
		const QString &error) {
	if (_groqId == id) {
		_groqId = FullMsgId();
		_groqDocument = nullptr;
		_groqMedia = nullptr;
		_groqLoad.destroy();
	}
	const auto i = _map.find(id);
	if (i == _map.end()) {
		return;
	}
	auto &entry = i->second;
	entry.pending = false;
	if (text.isEmpty()) {
		entry.failed = true;
		if (!error.isEmpty()) {
			if (const auto item = _session->data().message(id)) {
				const auto peer = item->history()->peer;
				if (const auto window
					= peer->session().tryResolveWindow(peer)) {
					window->showToast(tr::lng_groq_transcribe_failed(
						tr::now,
						lt_error,
						error.mid(0, 200)));
				}
			}
		}
	} else {
		entry.result = text;
		entry.unrecognized = false;
	}
	requestResize(id);
}

void Transcribes::setOnDevice(bool onDevice) {
	if (_onDevice == onDevice) {
		return;
	}
	_onDevice = onDevice;
	auto forgotten = std::vector<FullMsgId>();
	for (const auto &[id, entry] : _map) {
		if (!entry.round && entry.local != onDevice) {
			forgotten.push_back(id);
		}
	}
	for (const auto &id : forgotten) {
		forget(id);
	}
	if (_session->premium()) {
		for (const auto &id : forgotten) {
			requestResize(id);
		}
	} else {
		_session->data().requestVoiceMessagesResize();
	}
}

void Transcribes::forget(FullMsgId id) {
	const auto entry = _map.take(id);
	if (!entry) {
		return;
	} else if (entry->requestId) {
		_api.request(entry->requestId).cancel();
	}
	if (entry->transcriptionId) {
		_ids.remove(entry->transcriptionId);
	}
	if (_localId == id) {
		_localId = FullMsgId();
		_local = nullptr;
	}
	if (_groqId == id) {
		_groqId = FullMsgId();
		_groqDocument = nullptr;
		_groqMedia = nullptr;
		_groqLoad.destroy();
	}
}

void Transcribes::requestResize(FullMsgId id) {
	if (const auto item = _session->data().message(id)) {
		_session->data().requestItemResize(item);
	}
}

void Transcribes::summarize(not_null<HistoryItem*> item) {
	if (!item->isHistoryEntry() || item->isLocal()) {
		return;
	}

	const auto id = item->fullId();
	const auto translatedTo = item->history()->translatedTo();
	const auto langCode = translatedTo
		? translatedTo.twoLetterCode()
		: QString();
	const auto requestId = _api.request(MTPmessages_SummarizeText(
		langCode.isEmpty()
			? MTP_flags(0)
			: MTP_flags(MTPmessages_summarizeText::Flag::f_to_lang),
		item->history()->peer->input(),
		MTP_int(item->id),
		langCode.isEmpty() ? MTPstring() : MTP_string(langCode),
		MTPstring() // tone
	)).done([=](const MTPTextWithEntities &result) {
		const auto &data = result.data();
		auto &entry = _summaries[id];
		entry.requestId = 0;
		entry.loading = false;
		entry.premiumRequired = false;
		entry.languageId = translatedTo;
		entry.result = TextWithEntities(
			qs(data.vtext()),
			Api::EntitiesFromMTP(_session, data.ventities().v));
		if (const auto item = _session->data().message(id)) {
			_session->data().requestItemTextRefresh(item);
			_session->data().requestItemShowHighlight(item);
		}
	}).fail([=](const MTP::Error &error) {
		auto &entry = _summaries[id];
		if (error.type() == u"SUMMARY_FLOOD_PREMIUM"_q) {
			entry.premiumRequired = true;
		}
		entry.requestId = 0;
		entry.shown = false;
		entry.loading = false;
		if (const auto item = _session->data().message(id)) {
			_session->data().requestItemTextRefresh(item);
		}
	}).send();

	auto &entry = _summaries.emplace(id).first->second;
	entry.requestId = requestId;
	entry.shown = true;
	entry.loading = true;

	item->setHasSummaryEntry();
	_session->data().requestItemResize(item);
}

void Transcribes::checkSummaryToTranslate(FullMsgId id) {
	const auto i = _summaries.find(id);
	if (i == _summaries.end() || i->second.result.empty()) {
		return;
	}
	const auto item = _session->data().message(id);
	if (!item) {
		return;
	}
	const auto translatedTo = item->history()->translatedTo();
	if (i->second.languageId != translatedTo) {
		i->second.result = tr::lng_contacts_loading(tr::now, tr::italic);
		summarize(item);
	}
}

} // namespace Api
