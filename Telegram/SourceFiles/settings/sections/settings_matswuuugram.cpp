/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "settings/sections/settings_matswuuugram.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "lang/lang_keys.h"
#include "settings/sections/settings_main.h"
#include "settings/settings_builder.h"
#include "settings/settings_common_session.h"
#include "ui/widgets/checkbox.h"
#include "ui/wrap/vertical_layout.h"

#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Settings {
namespace {

using namespace Builder;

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
