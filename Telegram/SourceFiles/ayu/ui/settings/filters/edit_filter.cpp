// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/settings/filters/edit_filter.h"

#include "lang_auto.h"
#include "ayu/data/ayu_database.h"
#include "ayu/features/filters/filters_cache_controller.h"
#include "ayu/ui/toasts.h"
#include "ayu/ayu_settings.h"
#include "base/platform/base_platform_info.h"
#include "base/event_filter.h"
#include "boxes/delete_messages_box.h"
#include "core/mime_type.h"
#include "lang/lang_text_entity.h"
#include "media/audio/media_audio.h"
#include "media/view/media_view_pip.h"
#include "ui/boxes/confirm_box.h"
#include "ui/text/text.h"
#include "ui/toast/toast.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/ui_utility.h"

#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_window.h"

namespace Settings {
namespace {

[[nodiscard]] std::vector<char> GenerateUuidBytes() {
	// stolen somewhere from Internet
	auto rd = std::random_device();
	auto gen = std::mt19937(rd());
	auto dist = std::uniform_int_distribution<uint32_t>();

	auto bytes = std::vector<uint8_t>(16);
	for (auto i = 0; i < 16; i += 4) {
		const auto randomChunk = dist(gen);
		bytes[i] = randomChunk & 0xFF;
		bytes[i + 1] = (randomChunk >> 8) & 0xFF;
		bytes[i + 2] = (randomChunk >> 16) & 0xFF;
		bytes[i + 3] = (randomChunk >> 24) & 0xFF;
	}
	bytes[6] = (bytes[6] & 0x0F) | 0x40;
	bytes[8] = (bytes[8] & 0x3F) | 0x80;

	return std::vector<char>(bytes.begin(), bytes.end());
}

bool ValidateRegex(const icu::UnicodeString &pattern, std::string &errorMsg) {
	auto status = U_ZERO_ERROR;
	auto parseError = UParseError();

	const auto regexPattern = std::unique_ptr<icu::RegexPattern>(
		icu::RegexPattern::compile(
			pattern,
			0, // flags
			parseError,
			status));

	if (U_FAILURE(status)) {
		auto errorCodeNormalized = std::string(u_errorName(status));
		errorCodeNormalized = errorCodeNormalized.substr(8); // skip U_REGEX_
		std::ranges::transform(
			errorCodeNormalized,
			errorCodeNormalized.begin(),
			[](unsigned char c) {
				if (c == '_') {
					return std::tolower(' ');
				}
				return std::tolower(c);
			});
		errorCodeNormalized[0] = std::toupper(errorCodeNormalized[0]);
		errorMsg = errorCodeNormalized + " at " + std::to_string(parseError.offset);

		if (parseError.preContext[0] != 0 || parseError.postContext[0] != 0) {
			icu::UnicodeString pre(parseError.preContext);
			icu::UnicodeString post(parseError.postContext);
			std::string preStr, postStr;
			pre.toUTF8String(preStr);
			post.toUTF8String(postStr);
			errorMsg += " (near: '" + preStr + "' -> '" + postStr + "')";
		}
		return false;
	}
	return true;
}

not_null<Ui::SlideWrap<Ui::FlatLabel>*> AddError(
		not_null<Ui::VerticalLayout*> content,
		Ui::InputField *input) {
	auto errorText = std::string();
	ValidateRegex(icu::UnicodeString::fromUTF8("("), errorText);
	const auto doubled = QString::fromStdString(errorText).repeated(2);

	const auto error = content->add(
		object_ptr<Ui::SlideWrap<Ui::FlatLabel>>(
			content,
			object_ptr<Ui::FlatLabel>(
				content,
				doubled,
				st::settingLocalPasscodeError),
			st::settingsCheckboxPadding));
	error->hide(anim::type::instant);
	if (input) {
		input->changes() | rpl::on_next([=] {
			error->hide(anim::type::normal);
		}, input->lifetime());
	}
	return error;
}

void RegexEditBuilder(
		not_null<Ui::GenericBox*> box,
		std::optional<RegexFilter> filter,
		std::optional<long long> dialogId,
		bool showToast) {
	auto data = RegexFilter();

	if (filter) {
		box->setTitle(showToast
			? tr::ayu_RegexFiltersAdd()
			: tr::ayu_RegexFiltersEdit());
		data = *filter;
	} else {
		box->setTitle(tr::ayu_RegexFiltersAdd());
		data.enabled = true;
		data.caseInsensitive = true;
		data.reversed = false;
	}

	const auto regexValue = box->addRow(
		object_ptr<Ui::InputField>(
			box->verticalLayout(),
			st::windowFilterNameInput,
			Ui::InputField::Mode::MultiLine,
			tr::ayu_RegexFiltersPlaceholder()),
		st::markdownLinkFieldPadding);
	const auto errorText = AddError(box->verticalLayout(), regexValue);
	const auto enabled = box->addRow(
		object_ptr<Ui::Checkbox>(
			box,
			tr::ayu_EnableExpression(tr::now),
			data.enabled,
			st::defaultBoxCheckbox),
		st::settingsCheckboxPadding);
	const auto caseInsensitive = box->addRow(
		object_ptr<Ui::Checkbox>(
			box,
			tr::ayu_CaseInsensitiveExpression(tr::now),
			data.caseInsensitive,
			st::defaultBoxCheckbox),
		st::settingsCheckboxPadding);
	const auto reversed = box->addRow(
		object_ptr<Ui::Checkbox>(
			box,
			tr::ayu_ReversedExpression(tr::now),
			data.reversed,
			st::defaultBoxCheckbox),
		st::settingsCheckboxPadding);

	regexValue->setText(QString::fromStdString(data.text));

	const auto saving = box->lifetime().make_state<bool>(false);
	const auto saveAndClose = [=, id = data.id] {
		const auto text = regexValue->getTextWithTags().text;
		if (*saving || text.isEmpty()) {
			return;
		}

		auto error = std::string();
		const auto pattern = icu::UnicodeString::fromUTF8(text.toStdString());
		if (!ValidateRegex(pattern, error)) {
			errorText->entity()->setText(QString::fromStdString(error));
			errorText->show(anim::type::normal);
			return;
		}

		auto newFilter = RegexFilter();
		newFilter.text = text.toStdString();
		newFilter.enabled = enabled->checked();
		newFilter.caseInsensitive = caseInsensitive->checked();
		newFilter.reversed = reversed->checked();

		if (!showToast && dialogId.has_value()) {
			newFilter.dialogId = dialogId;
		}

		if (!id.empty()) {
			newFilter.id = id;
		} else {
			newFilter.id = GenerateUuidBytes();
		}

		*saving = true;
		box->closeBox();

		crl::async([=] {
			AyuDatabase::addRegexFilter(newFilter);
			FiltersCacheController::rebuildCache();

			crl::on_main([=] {
				FiltersCacheController::fireUpdate();

				if (showToast) {
					auto config = Ui::Toast::Config{
						.text = tr::ayu_RegexFilterBulletinText(
							tr::now,
							tr::rich),
						.adaptive = true,
					};
					if (dialogId.has_value()) {
						Ayu::Ui::ShowToastWithAction(
							std::move(config),
							tr::ayu_RegexFilterBulletinAction(tr::now),
							[=]() mutable {
								newFilter.dialogId = dialogId;

								AyuDatabase::updateRegexFilter(newFilter);
								FiltersCacheController::rebuildCache();
								FiltersCacheController::fireUpdate();
							});
					} else {
						Ui::Toast::Show(std::move(config));
					}
				}
			});
		});
	};

	regexValue->submits() | rpl::on_next(saveAndClose, regexValue->lifetime());
	box->addButton(tr::lng_settings_save(), saveAndClose);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
	box->setFocusCallback([=] {
		regexValue->setFocusFast();
	});

	errorText->entity()->resizeToWidth(box->width());
	errorText->resizeToWidth(box->width());
}

} // namespace

object_ptr<Ui::GenericBox> RegexEditBox(
		std::optional<RegexFilter> filter,
		std::optional<long long> dialogId,
		bool showToast) {
	return Box(RegexEditBuilder, std::move(filter), dialogId, showToast);
}

} // namespace Settings
