// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/boxes/assistant_box.h"

#include "ayu/features/assistant/assistant_companion.h"
#include "ayu/features/assistant/assistant_controller.h"
#include "ayu/features/assistant/assistant_policy.h"
#include "ayu/features/assistant/assistant_session.h"
#include "ayu/features/assistant/assistant_voice.h"
#include "base/weak_ptr.h"
#include "boxes/peer_list_box.h"
#include "boxes/peer_list_controllers.h"
#include "boxes/speech_models_box.h"
#include "data/data_peer.h"
#include "data/data_peer_id.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "lang_auto.h"
#include "main/main_session.h"
#include "settings/cloud_password/settings_cloud_password_common.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/fields/password_input.h"
#include "ui/widgets/labels.h"
#include "window/window_session_controller.h"

#include <QtCore/QPointer>

namespace Ui {
namespace {

using namespace Ayu::Assistant;

[[nodiscard]] QString EntryPrefix(EntryKind kind) {
	switch (kind) {
	case EntryKind::User:
		return u"You"_q;
	case EntryKind::Assistant:
		return u"Assistant"_q;
	case EntryKind::Action:
		return u"Review"_q;
	case EntryKind::Error:
		return u"Error"_q;
	}
	return u"Assistant"_q;
}

[[nodiscard]] QString TranscriptText(
		const std::vector<ConversationEntry> &entries) {
	if (entries.empty()) {
		return tr::ayu_AssistantEmpty(tr::now);
	}
	auto lines = QStringList();
	const auto first = entries.size() > 20
		? entries.end() - 20
		: entries.begin();
	for (auto i = first; i != entries.end(); ++i) {
		lines.push_back(EntryPrefix(i->kind) + u": "_q + i->text);
	}
	return lines.join(u"\n\n"_q);
}


[[nodiscard]] QString CompanionStatusText(const CompanionStatus &status) {
	if (!status.available) {
		return tr::ayu_AssistantCompanionUnavailable(tr::now);
	}
	auto result = status.ready
		? tr::ayu_AssistantCompanionReady(tr::now)
		: tr::ayu_AssistantCompanionNotReady(tr::now);
	auto detail = QStringList();
	if (!status.providerTitle.isEmpty()) {
		detail.push_back(status.providerTitle);
	}
	if (!status.model.isEmpty()) {
		detail.push_back(status.model);
	}
	if (detail.isEmpty() && !status.phase.isEmpty()) {
		detail.push_back(status.phase);
	}
	if (!detail.isEmpty()) {
		result += u" — "_q + detail.join(u" • "_q);
	}
	return result;
}


class DictatorBotPickerController final : public ChatsListBoxController {
public:
	DictatorBotPickerController(
		not_null<Main::Session*> session,
		Fn<void(not_null<UserData*>)> callback)
	: ChatsListBoxController(session)
	, _session(session)
	, _callback(std::move(callback)) {
	}

	Main::Session &session() const override {
		return *_session;
	}

	void rowClicked(not_null<PeerListRow*> row) override {
		const auto user = row->peer()->asUser();
		if (!AssistantBotPeerEligible(
			user != nullptr,
			user && user->isBot(),
			user && user->isInaccessible(),
			user && user->isNotificationsUser(),
			user && user->isServiceUser(),
			user && user->isVerifyCodes(),
			user && user->isRepliesChat())) {
			return;
		}
		_callback(user);
	}

protected:
	std::unique_ptr<Row> createRow(not_null<History*> history) override {
		const auto peer = history->peer;
		const auto user = peer->asUser();
		if (!AssistantBotPeerEligible(
			user != nullptr,
			user && user->isBot(),
			user && user->isInaccessible(),
			user && user->isNotificationsUser(),
			user && user->isServiceUser(),
			user && user->isVerifyCodes(),
			user && user->isRepliesChat())) {
			return nullptr;
		}
		return std::make_unique<Row>(history);
	}

	void prepareViewHook() override {
		delegate()->peerListSetTitle(tr::ayu_AssistantChooseDictatorBot());
	}

	QString emptyBoxText() const override {
		return tr::ayu_AssistantDictatorNoBots(tr::now);
	}

private:
	const not_null<Main::Session*> _session;
	Fn<void(not_null<UserData*>)> _callback;

};

[[nodiscard]] bool ActualDictatorBot(not_null<PeerData*> peer) {
	const auto user = peer->asUser();
	return AssistantBotPeerEligible(
		user != nullptr,
		user && user->isBot(),
		user && user->isInaccessible(),
		user && user->isNotificationsUser(),
		user && user->isServiceUser(),
		user && user->isVerifyCodes(),
		user && user->isRepliesChat());
}

void ChooseDictatorBot(
		not_null<Window::SessionController*> controller,
		not_null<Ayu::Assistant::Session*> session) {
	const auto weak = std::make_shared<base::weak_qptr<Ui::BoxContent>>();
	const auto choose = [=](not_null<UserData*> user) {
		const auto strong = *weak;
		auto confirm = Ui::MakeConfirmBox({
			.text = tr::ayu_AssistantDictatorConfirm(tr::now).arg(user->name()),
			.confirmed = crl::guard(controller, [=] {
				session->setDictatorBotPeerId(uint64(user->id.value));
				controller->showPeerHistory(user);
				if (strong) {
					strong->closeBox();
				}
			}),
			.confirmText = tr::lng_box_ok(),
			.cancelText = tr::lng_cancel(),
		});
		controller->show(std::move(confirm));
	};
	auto owned = Box<PeerListBox>(
		std::make_unique<DictatorBotPickerController>(
			&controller->session(),
			choose),
		[](not_null<PeerListBox*> box) {
		});
	*weak = owned.data();
	controller->show(std::move(owned));
}

void OpenDictatorBot(
		not_null<Window::SessionController*> controller,
		not_null<Ayu::Assistant::Session*> session) {
	const auto id = session->dictatorBotPeerId();
	if (!id) {
		controller->showToast(tr::ayu_AssistantDictatorNoBot(tr::now));
		return;
	}
	const auto peerId = PeerId(PeerIdHelper(id));
	const auto peer = controller->session().data().peerLoaded(peerId);
	if (!peer) {
		controller->showToast(tr::ayu_AssistantDictatorUnloaded(tr::now));
		return;
	}
	if (!ActualDictatorBot(peer)) {
		session->forgetDictatorBot();
		controller->showToast(tr::ayu_AssistantDictatorInvalid(tr::now));
		return;
	}
	controller->showPeerHistory(peer);
}

} // namespace

void FillAssistantBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller) {
	box->setWidth(st::boxWideWidth);
	box->setTitle(tr::ayu_AssistantTitle());
	const auto content = box->verticalLayout();
	const auto session = &controller->session().assistant();

	content->add(
		object_ptr<Ui::FlatLabel>(
			content,
			tr::ayu_AssistantAbout(),
			st::boxDividerLabel),
		st::boxRowPadding);
	Ui::AddSkip(content);
	const auto companionLabel = content->add(
		object_ptr<Ui::FlatLabel>(
			content,
			st::boxDividerLabel),
		st::boxRowPadding);
	companionLabel->setText(tr::ayu_AssistantCompanionChecking(tr::now));
	FetchCompanionStatus(
		DefaultCompanionSocketPath(),
		[weak = QPointer<Ui::FlatLabel>(companionLabel)](CompanionStatus status) {
			if (weak) {
				weak->setText(CompanionStatusText(status));
			}
		});
	Ui::AddSkip(content);
	const auto providerLabel = content->add(
		object_ptr<Ui::FlatLabel>(
			content,
			st::boxLabel),
		st::boxRowPadding);
	const auto providerText = [=] {
		switch (session->providerKind()) {
		case ProviderKind::Ollama:
			return tr::ayu_AssistantProviderOllama(tr::now);
		case ProviderKind::OpenAiCompatible:
			return tr::ayu_AssistantProviderOpenAi(tr::now);
		case ProviderKind::CustomEndpoint:
			return tr::ayu_AssistantProviderCustom(tr::now);
		case ProviderKind::Local:
			return tr::ayu_AssistantProviderRules(tr::now);
		}
		return tr::ayu_AssistantProviderRules(tr::now);
	};
	providerLabel->setText(providerText());
	const auto providerButton = [=](const QString &text, ProviderKind kind) {
		const auto button = content->add(object_ptr<Ui::SettingsButton>(
			content,
			rpl::single(text),
			st::settingsButtonLightNoIcon));
		button->setClickedCallback([=] {
			session->setProviderKind(kind);
			providerLabel->setText(providerText());
		});
	};
	providerButton(tr::ayu_AssistantUseRules(tr::now), ProviderKind::Local);
	providerButton(tr::ayu_AssistantUseOllama(tr::now), ProviderKind::Ollama);
	providerButton(tr::ayu_AssistantUseOpenAi(tr::now), ProviderKind::OpenAiCompatible);
	const auto initialConfig = session->openAiProviderConfig();
	const auto baseUrl = content->add(
		object_ptr<Ui::InputField>(
			content,
			st::defaultInputField,
			Ui::InputField::Mode::NoNewlines,
			tr::ayu_AssistantBaseUrlPlaceholder(),
			initialConfig.baseUrl),
		st::boxRowPadding);
	const auto model = content->add(
		object_ptr<Ui::InputField>(
			content,
			st::defaultInputField,
			Ui::InputField::Mode::NoNewlines,
			tr::ayu_AssistantModelPlaceholder(),
			initialConfig.model),
		st::boxRowPadding);
	const auto apiKey = ::Settings::CloudPassword::AddPasswordField(
		content,
		tr::ayu_AssistantApiKeyPlaceholder(),
		QString(),
		st::defaultInputField);
	const auto saveProvider = content->add(object_ptr<Ui::SettingsButton>(
		content,
		tr::ayu_AssistantSaveProvider(),
		st::settingsButtonLightNoIcon));
	saveProvider->setClickedCallback([=] {
		const auto kind = session->providerKind();
		const auto local = kind == ProviderKind::Ollama;
		auto config = OpenAiProviderConfig{
			.baseUrl = baseUrl->getLastText().trimmed(),
			.model = model->getLastText().trimmed(),
			.apiKey = apiKey->text().trimmed(),
			.local = local,
		};
		if (session->setOpenAiProviderConfig(kind, config)) {
			apiKey->clear();
			providerLabel->setText(providerText());
			controller->showToast(tr::ayu_AssistantProviderSaved(tr::now));
		} else {
			baseUrl->showError();
			model->showError();
			controller->showToast(tr::ayu_AssistantProviderInvalid(tr::now));
		}
	});
	Ui::AddSkip(content);
	content->add(
		object_ptr<Ui::FlatLabel>(
			content,
			tr::ayu_AssistantDictatorAbout(),
			st::boxDividerLabel),
		st::boxRowPadding);
	const auto chooseBot = content->add(object_ptr<Ui::SettingsButton>(
		content,
		tr::ayu_AssistantChooseDictatorBot(),
		st::settingsButtonLightNoIcon));
	chooseBot->setClickedCallback([=] {
		ChooseDictatorBot(controller, session);
	});
	const auto openBot = content->add(object_ptr<Ui::SettingsButton>(
		content,
		tr::ayu_AssistantOpenDictatorBot(),
		st::settingsButtonLightNoIcon));
	openBot->setClickedCallback([=] {
		OpenDictatorBot(controller, session);
	});
	const auto forgetBot = content->add(object_ptr<Ui::SettingsButton>(
		content,
		tr::ayu_AssistantForgetDictatorBot(),
		st::settingsButtonLightNoIcon));
	forgetBot->setClickedCallback([=] {
		session->forgetDictatorBot();
		controller->showToast(tr::ayu_AssistantDictatorForgotten(tr::now));
	});
	Ui::AddSkip(content);

	const auto updateGrant = [=](auto assign, bool enabled) {
		auto grants = session->grants();
		assign(grants, enabled);
		session->setGrants(grants);
	};
	const auto addScope = [=](
			const QString &text,
			bool initial,
			auto assign) {
		const auto checkbox = content->add(
			object_ptr<Ui::Checkbox>(
				content,
				text,
				initial,
				st::settingsCheckbox),
			st::settingsCheckboxPadding);
		checkbox->checkedChanges(
		) | rpl::on_next([=](bool enabled) {
			updateGrant(assign, enabled);
		}, checkbox->lifetime());
	};
	const auto initial = session->grants();
	addScope(
		tr::ayu_AssistantScopeChats(tr::now),
		initial.searchChats,
		[](Grants &grants, bool enabled) {
			grants.searchChats = enabled;
		});
	addScope(
		tr::ayu_AssistantScopeMessages(tr::now),
		initial.readMessages,
		[](Grants &grants, bool enabled) {
			grants.readMessages = enabled;
		});
	addScope(
		tr::ayu_AssistantScopeDrafts(tr::now),
		initial.drafts,
		[](Grants &grants, bool enabled) {
			grants.drafts = enabled;
		});
	addScope(
		tr::ayu_AssistantScopeSend(tr::now),
		initial.sendMessages,
		[](Grants &grants, bool enabled) {
			grants.sendMessages = enabled;
		});

	Ui::AddSkip(content);
	const auto transcript = content->add(
		object_ptr<Ui::FlatLabel>(
			content,
			st::boxLabel),
		st::boxRowPadding);
	Ui::AddSkip(content);
	const auto action = content->add(
		object_ptr<Ui::FlatLabel>(
			content,
			st::boxDividerLabel),
		st::boxRowPadding);
	Ui::AddSkip(content);
	const auto input = content->add(
		object_ptr<Ui::InputField>(
			content,
			st::defaultInputField,
			Ui::InputField::Mode::MultiLine,
			tr::ayu_AssistantInputPlaceholder(),
			QString()),
		st::boxRowPadding);
	input->setSubmitSettings(Ui::InputField::SubmitSettings::CtrlEnter);
	const auto voiceCapture = box->lifetime().make_state<VoicePromptCapture>();
	const auto voiceText = box->lifetime().make_state<rpl::variable<QString>>(
		tr::ayu_AssistantVoiceStart(tr::now));
	const auto voiceButton = content->add(object_ptr<Ui::SettingsButton>(
		content,
		voiceText->value(),
		st::settingsButtonLightNoIcon));
	const auto voicePrompt = box->lifetime().make_state<bool>(false);
	const auto setVoiceState = box->lifetime().make_state<Fn<void(bool, bool)>>();
	*setVoiceState = [=](bool recording, bool transcribing) {
		*voiceText = recording
			? tr::ayu_AssistantVoiceStop(tr::now)
			: transcribing
			? tr::ayu_AssistantVoiceWorking(tr::now)
			: tr::ayu_AssistantVoiceStart(tr::now);
	};
	voiceButton->setClickedCallback([=] {
		if (voiceCapture->transcribing()) {
			return;
		}
		if (voiceCapture->active()) {
			voiceCapture->finish();
			return;
		}
		std::shared_ptr<Main::SessionShow> show = controller->uiShow();
		Ui::ChooseSpeechModel(show, crl::guard(box, [=](Media::Speech::ModelFiles files) {
			voiceCapture->start(
				std::move(files),
				*setVoiceState,
				[=](const QString &error) {
					controller->showToast(error);
				},
				[=](Media::Speech::Result result) {
					if (const auto transcript = std::get_if<Media::Speech::Transcript>(&result)) {
						const auto text = transcript->text.trimmed();
						if (text.isEmpty()) {
							controller->showToast(tr::ayu_AssistantVoiceEmpty(tr::now));
							return;
						}
						*voicePrompt = true;
						input->setText(MergeVoiceTranscript(
							input->getLastText(),
							text));
						input->setFocus();
						return;
					}
					const auto error = std::get<Media::Speech::Error>(result);
					controller->showToast(error == Media::Speech::Error::NoSpeech
						? tr::ayu_AssistantVoiceEmpty(tr::now)
						: tr::ayu_AssistantVoiceError(tr::now));
				});
		}), true);
	});

	const auto assistant = &session->controller();
	const auto rebuild = box->lifetime().make_state<Fn<void()>>();
	const auto ask = box->lifetime().make_state<Fn<void()>>([=] {
		const auto prompt = input->getLastText().trimmed();
		if (prompt.isEmpty()) {
			return;
		}
		input->clear();
		const auto source = *voicePrompt
			? InputSource::VoiceTranscription
			: InputSource::Text;
		*voicePrompt = false;
		assistant->submitPrompt(prompt, source);
	});
	input->submits(
	) | rpl::on_next([=](Qt::KeyboardModifiers) {
		(*ask)();
	}, input->lifetime());
	*rebuild = [=] {
		transcript->setText(TranscriptText(assistant->entries()));
		const auto pending = assistant->pendingProposals();
		action->setText(pending.empty()
			? QString()
			: pending.front().displayText);
		action->setVisible(!pending.empty());
		box->clearButtons();
		if (pending.empty()) {
			box->addButton(tr::ayu_AssistantAsk(), *ask);
			const auto entries = assistant->entries();
			const auto source = std::find_if(
				entries.rbegin(),
				entries.rend(),
				[](const ConversationEntry &entry) {
					return entry.sourcePeerId != 0;
				});
			if (source != entries.rend()) {
				const auto sourcePeerId = source->sourcePeerId;
				const auto sourceMessageId = source->sourceMessageId;
				box->addLeftButton(tr::ayu_AssistantOpenSource(), [=] {
					const auto peerId = PeerId(PeerIdHelper(sourcePeerId));
					if (sourceMessageId) {
						controller->showPeerHistory(
							peerId,
							Window::SectionShow::Way::ClearStack,
							MsgId(sourceMessageId));
					} else {
						controller->showPeerHistory(peerId);
					}
				});
			}
			box->addButton(tr::lng_close(), [=] {
				box->closeBox();
			});
		} else {
			const auto id = pending.front().id;
			box->addButton(tr::ayu_AssistantApprove(), [=] {
				auto error = QString();
				if (!assistant->approve(id, &error) && !error.isEmpty()) {
					controller->showToast(error);
				}
			});
			box->addLeftButton(tr::ayu_AssistantReject(), [=] {
				if (!assistant->reject(id)) {
					controller->showToast(tr::ayu_AssistantActionUnavailable(tr::now));
				}
			});
		}
	};
	box->lifetime().make_state<std::shared_ptr<bool>>(
		assistant->addOnChanged([=] {
			crl::on_main(box, [=] {
				(*rebuild)();
			});
		}));
	(*rebuild)();
	box->addTopButton(st::boxTitleClose, [=] {
		box->closeBox();
	});
}

void ShowAssistantBox(not_null<Window::SessionController*> controller) {
	controller->show(Box(FillAssistantBox, controller));
}

} // namespace Ui
