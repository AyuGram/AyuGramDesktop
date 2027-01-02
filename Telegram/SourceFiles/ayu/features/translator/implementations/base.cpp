// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/translator/implementations/base.h"

#include "base/random.h"

#include <array>
#include <cmath>
#include <memory>
#include <vector>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>
#include <QtCore/QString>
#include <QtCore/QTimer>

namespace Ayu::Translator {
namespace {

constexpr auto kDesktopUserAgents = std::array{
	// zen
	"Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:142.0) Gecko/20100101 Firefox/142.0",
	// cent
	"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/118.0.0.0 Safari/537.36",
	// orion mac
	"Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/26.0 Safari/605.1.15",
	// chrome mac
	"Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/139.0.0.0 Safari/537.36",
};

[[nodiscard]] QJsonValue IndexInto(const QJsonValue &value, int index) {
	if (!value.isArray()) {
		return QJsonValue(QJsonValue::Undefined);
	}
	const auto array = value.toArray();
	return (index >= 0 && index < array.size())
		? array.at(index)
		: QJsonValue(QJsonValue::Undefined);
}

[[nodiscard]] QString TranslatedText(const QJsonObject &object) {
	return object.contains(u"trans"_q)
		? object.value(u"trans"_q).toString()
		: object.contains(u"text"_q)
		? object.value(u"text"_q).toString()
		: QString();
}

} // namespace

QString RandomDesktopUserAgent() {
	return QString::fromLatin1(kDesktopUserAgents[
		base::RandomIndex(int(kDesktopUserAgents.size()))]);
}

bool ShouldWrapInHtml() {
	// todo: make an option
	return true;
}

QString ParseJsonPath(
		const QByteArray &body,
		const QString &jsonPath,
		bool *ok) {
	if (ok) {
		*ok = false;
	}
	if (body.isEmpty()) {
		return {};
	}

	auto error = QJsonParseError();
	const auto document = QJsonDocument::fromJson(body, &error);
	if (error.error != QJsonParseError::NoError || document.isNull()) {
		return {};
	}

	auto current = document.isObject()
		? QJsonValue(document.object())
		: document.isArray()
		? QJsonValue(document.array())
		: QJsonValue(QJsonValue::Undefined);
	if (current.isUndefined()) {
		return {};
	}

	const auto parts = jsonPath.split('.', Qt::SkipEmptyParts);
	for (const auto &part : parts) {
		auto pos = qsizetype(0);
		if (!part.isEmpty() && part[0] != '[') {
			const auto bracket = part.indexOf('[');
			const auto key = (bracket >= 0) ? part.left(bracket) : part;
			pos = key.size();

			if (!key.isEmpty()) {
				if (!current.isObject()) {
					return {};
				}
				current = current.toObject().value(key);
				if (current.isUndefined() || current.isNull()) {
					return {};
				}
			}
		}

		while (pos < part.size() && part[pos] == '[') {
			const auto end = part.indexOf(']', pos + 1);
			if (end < 0) {
				return {};
			}
			auto okIndex = false;
			const auto index = part.mid(pos + 1, end - pos - 1).toInt(
				&okIndex);
			if (!okIndex) {
				return {};
			}
			current = IndexInto(current, index);
			if (current.isUndefined()) {
				return {};
			}
			pos = end + 1;
		}
	}

	auto result = QString();
	if (current.isString()) {
		result = current.toString();
	} else if (current.isArray()) {
		result.reserve(256);
		for (const auto &value : current.toArray()) {
			if (value.isObject()) {
				result += TranslatedText(value.toObject());
			} else if (value.isString()) {
				result += value.toString();
			}
		}
	} else if (current.isObject()) {
		result = TranslatedText(current.toObject());
	}

	if (ok) {
		*ok = !result.isEmpty();
	}
	return result;
}

void MultiThreadTranslator::startTranslation(
		const StartTranslationArgs &args) {
	const auto &texts = args.parsedData.texts;
	const auto &fromLang = args.parsedData.fromLang;
	const auto &toLang = args.parsedData.toLang;
	if (texts.empty() || toLang.trimmed().isEmpty()) {
		if (args.onFail) {
			args.onFail();
		}
		return;
	}

	struct BatchState {
		MultiThreadTranslator *self = nullptr;
		std::vector<TextWithEntities> inputs;
		QString from;
		QString to;
		CallbackSuccess onSuccess;
		CallbackFail onFail;

		std::vector<TextWithEntities> results;
		std::vector<QPointer<QNetworkReply>> replies;
		std::vector<int> retryCount;
		std::vector<QPointer<QTimer>> retryTimers;
		int total = 0;
		int nextIndex = 0;
		int inProgress = 0;
		bool finished = false;

		std::function<void()> pump;
		std::function<void(int)> tryTranslateIndex;

		void cancelAll() const {
			for (const auto &reply : replies) {
				if (reply && reply->isRunning()) {
					reply->abort();
				}
			}
			for (const auto &timer : retryTimers) {
				if (timer) {
					timer->stop();
					timer->deleteLater();
				}
			}
		}
	};

	const auto state = std::make_shared<BatchState>();
	state->self = this;
	state->inputs = texts;
	state->from = fromLang;
	state->to = toLang;
	state->onSuccess = args.onSuccess;
	state->onFail = args.onFail;
	state->total = int(texts.size());
	state->results.resize(state->total);
	state->replies.resize(state->total);
	state->retryCount.resize(state->total, 0);
	state->retryTimers.resize(state->total);

	const auto maxConcurrent = getConcurrencyLimit();
	const auto maxRetries = getMaxRetries();
	const auto baseWaitTime = getBaseWaitTimeMs();
	const auto weakState = std::weak_ptr<BatchState>(state);

	const auto finishFail = [weakState] {
		const auto state = weakState.lock();
		if (!state || state->finished) {
			return;
		}
		state->finished = true;
		state->cancelAll();
		if (state->onFail) {
			state->onFail();
		}
	};

	const auto finishSuccess = [weakState] {
		const auto state = weakState.lock();
		if (!state || state->finished) {
			return;
		}
		state->finished = true;
		if (state->onSuccess) {
			state->onSuccess(state->results);
		}
	};

	state->tryTranslateIndex = [
			weakState,
			finishFail,
			finishSuccess,
			maxRetries,
			baseWaitTime](int i) {
		const auto state = weakState.lock();
		if (!state || state->finished) {
			return;
		}

		const auto attemptCompleted = std::make_shared<bool>(false);

		auto singleArgs = MultiThreadArgs();
		singleArgs.parsedData.text = state->inputs[i];
		singleArgs.parsedData.fromLang = state->from;
		singleArgs.parsedData.toLang = state->to;
		singleArgs.onSuccess = [=](const TextWithEntities &translated) {
			if (state->finished || *attemptCompleted) {
				return;
			}
			*attemptCompleted = true;
			state->results[i] = translated;
			state->replies[i] = nullptr;
			state->inProgress--;
			if (state->nextIndex >= state->total && state->inProgress == 0) {
				finishSuccess();
				return;
			}
			if (!state->finished && state->pump) {
				state->pump();
			}
		};
		singleArgs.onFail = [=] {
			if (state->finished || *attemptCompleted) {
				return;
			}
			*attemptCompleted = true;

			state->replies[i] = nullptr;
			state->retryCount[i]++;

			if (state->retryCount[i] >= maxRetries) {
				finishFail();
				return;
			}

			const auto delayMs = int(
				baseWaitTime * std::pow(2.0, state->retryCount[i] - 1));

			const auto timer = new QTimer(state->self);
			state->retryTimers[i] = timer;
			timer->setSingleShot(true);

			timer->callOnTimeout([timer, state, i] {
				timer->deleteLater();
				state->retryTimers[i] = nullptr;
				if (!state->finished) {
					state->tryTranslateIndex(i);
				}
			});

			timer->start(delayMs);
		};

		const auto reply = state->self->startSingleTranslation(singleArgs);
		if (!*attemptCompleted) {
			state->replies[i] = reply;
			if (!reply && !state->finished) {
				singleArgs.onFail();
			}
		}
	};

	state->pump = [weakState, maxConcurrent] {
		const auto state = weakState.lock();
		if (!state) {
			return;
		}
		while (!state->finished
			&& state->inProgress < maxConcurrent
			&& state->nextIndex < state->total) {
			const auto i = state->nextIndex++;
			state->inProgress++;
			state->tryTranslateIndex(i);
		}
	};

	state->pump();
}

} // namespace Ayu::Translator
