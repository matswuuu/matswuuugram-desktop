/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "settings/sections/settings_matswuuugram.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_session.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "settings/sections/settings_main.h"
#include "settings/settings_builder.h"
#include "settings/settings_common_session.h"
#include "speech/speech_settings.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Settings {
namespace {

using namespace Builder;

[[nodiscard]] QString GroqKeyLabel() {
	const auto key = Speech::GroqApiKey();
	return key.isEmpty()
		? tr::lng_settings_groq_api_key_unset(tr::now)
		: (u"\u2022\u2022\u2022\u2022 "_q + key.right(4));
}

void EditGroqKeyBox(
		not_null<Ui::GenericBox*> box,
		std::shared_ptr<rpl::event_stream<QString>> changes,
		not_null<Window::SessionController*> controller) {
	box->setTitle(tr::lng_settings_groq_api_key());
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		Ui::InputField::Mode::NoNewlines,
		tr::lng_settings_groq_api_key_placeholder(),
		Speech::GroqApiKey()));
	field->setInputMethodHints(Qt::ImhLatinOnly
		| Qt::ImhNoAutoUppercase
		| Qt::ImhNoPredictiveText);
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
	box->addButton(tr::lng_settings_save(), [=] {
		Speech::SetGroqApiKey(field->getLastText().trimmed());
		Core::App().saveSettingsDelayed();
		controller->session().data().requestVoiceMessagesResize();
		changes->fire_copy(GroqKeyLabel());
		box->closeBox();
	});
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

class Matswuuugram : public Section<Matswuuugram> {
public:
	Matswuuugram(
		QWidget *parent,
		not_null<Window::SessionController*> controller);

	[[nodiscard]] rpl::producer<QString> title() override;

private:
	void setupContent();

};

const auto kMeta = BuildHelper({
	.id = Matswuuugram::Id(),
	.parentId = MainId(),
	.title = &tr::lng_settings_matswuuugram,
	.icon = &st::menuIconExperimental,
}, [](SectionBuilder &builder) {
	builder.addSkip(st::settingsCheckboxesSkip);

	const auto hideSponsored = builder.addCheckbox({
		.id = u"matswuuugram/hide-sponsored"_q,
		.title = tr::lng_settings_hide_sponsored(),
		.checked = Core::App().settings().hideSponsoredMessages(),
		.keywords = { u"ads"_q, u"sponsored"_q, u"advertising"_q },
	});
	if (hideSponsored) {
		hideSponsored->checkedChanges(
		) | rpl::on_next([=](bool checked) {
			Core::App().settings().setHideSponsoredMessages(checked);
			Core::App().saveSettingsDelayed();
		}, hideSponsored->lifetime());
	}

	const auto floatingPanels = builder.addCheckbox({
		.id = u"matswuuugram/floating-panels"_q,
		.title = tr::lng_settings_floating_panels(),
		.checked = Core::App().settings().floatingPanels(),
		.keywords = { u"rounded"_q, u"panels"_q, u"cards"_q, u"gaps"_q },
	});
	if (floatingPanels) {
		floatingPanels->checkedChanges(
		) | rpl::on_next([=](bool checked) {
			Core::App().settings().setFloatingPanels(checked);
			Core::App().saveSettingsDelayed();
		}, floatingPanels->lifetime());
	}

	const auto hideTyping = builder.addCheckbox({
		.id = u"matswuuugram/hide-typing"_q,
		.title = tr::lng_settings_hide_typing(),
		.checked = Core::App().settings().hideTypingIndicator(),
		.keywords = { u"typing"_q, u"indicator"_q, u"privacy"_q },
	});
	if (hideTyping) {
		hideTyping->checkedChanges(
		) | rpl::on_next([=](bool checked) {
			Core::App().settings().setHideTypingIndicator(checked);
			Core::App().saveSettingsDelayed();
		}, hideTyping->lifetime());
	}

	builder.addDivider();

	const auto controller = builder.controller();
	const auto keyChanges = std::make_shared<rpl::event_stream<QString>>();
	builder.addButton({
		.id = u"matswuuugram/groq-key"_q,
		.title = tr::lng_settings_groq_api_key(),
		.st = &st::settingsButtonNoIcon,
		.label = keyChanges->events_starting_with(GroqKeyLabel()),
		.onClick = [=] {
			controller->show(Box(EditGroqKeyBox, keyChanges, controller));
		},
		.keywords = {
			u"groq"_q,
			u"api"_q,
			u"key"_q,
			u"voice"_q,
			u"transcription"_q,
			u"speech"_q,
		},
	});
});

const SectionBuildMethod kMatswuuugramSection = kMeta.build;

Matswuuugram::Matswuuugram(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	setupContent();
}

rpl::producer<QString> Matswuuugram::title() {
	return tr::lng_settings_matswuuugram();
}

void Matswuuugram::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);

	build(content, kMatswuuugramSection);

	Ui::ResizeFitChild(this, content);
}

} // namespace

Type MatswuuugramId() {
	return Matswuuugram::Id();
}

} // namespace Settings
