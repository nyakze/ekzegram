/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "settings/sections/settings_fork.h"

#include "settings/settings_common_session.h"
#include "base/options.h"
#include "chat_helpers/emoji_keywords.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "forkgram/link_replacements.h"
#include "forkgram/link_replacements_box.h"
#include "forkgram/uri_menu.h"
#include "history/view/history_view_context_menu_fork.h"
#include "lang/lang_keys.h"
#include "menu/menu_item_save_to_markdown.h"
#include "settings/sections/settings_main.h"
#include "settings/settings_builder.h"
#include "spellcheck/spellcheck_types.h"
#include "ui/boxes/choose_language_box.h"
#include "ui/boxes/confirm_box.h"
#include "ui/chat/chat_style_radius.h"
#include "ui/ui_utility.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

#include <algorithm>
#include <array>

namespace Settings {
using namespace Builder;
namespace {

void OfferRestart(Window::SessionController *controller) {
	controller->show(Ui::MakeConfirmBox({
		.text = tr::lng_settings_need_restart(),
		.confirmed = [] { Core::Restart(); },
		.confirmText = tr::lng_settings_restart_now(),
		.cancelText = tr::lng_settings_restart_later(),
	}));
}

void AddForkToggle(
		SectionBuilder &builder,
		const QString &id,
		rpl::producer<QString> title,
		Fn<bool()> current,
		Fn<void(bool)> set,
		QStringList keywords) {
	const auto button = builder.addButton({
		.id = id,
		.title = std::move(title),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(current()),
		.keywords = std::move(keywords),
	});
	if (button) {
		button->toggledValue(
		) | rpl::filter([=](bool value) {
			return (value != current());
		}) | rpl::on_next([=](bool value) {
			set(value);
			Core::App().saveSettingsDelayed();
		}, button->lifetime());
	}
}

void BuildWidgetsSection(
		SectionBuilder &builder,
		Window::SessionController *controller) {
	builder.addSubsectionTitle({
		.id = u"ekzegram/widgets"_q,
		.title = tr::lng_settings_widgets_title(),
		.keywords = { u"widgets"_q, u"html"_q, u"bots"_q },
	});

	const auto widgets = builder.addButton({
		.id = u"ekzegram/disable_widgets"_q,
		.title = tr::lng_settings_disable_widgets(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(
			Core::App().settings().fork().widgetsDisabled()),
		.keywords = { u"widgets"_q, u"html"_q, u"bots"_q },
	});
	if (widgets) {
		widgets->toggledValue(
		) | rpl::filter([=](bool disabled) {
			return (disabled
				!= Core::App().settings().fork().widgetsDisabled());
		}) | rpl::on_next([=](bool disabled) {
			Core::App().settings().fork().setWidgetsDisabled(disabled);
			Core::App().saveSettingsDelayed();
			OfferRestart(controller);
		}, widgets->lifetime());
	}
	builder.addDividerText(tr::lng_settings_disable_widgets_about());
}

void BuildPasscodeSection(SectionBuilder &builder) {
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"ekzegram/passcode"_q,
		.title = tr::lng_settings_passcode_title(),
		.keywords = { u"passcode"_q, u"lock"_q },
	});

	AddForkToggle(
		builder,
		u"ekzegram/auto_submit_passcode"_q,
		tr::lng_settings_auto_submit_passcode(),
		[] { return Core::App().settings().fork().autoSubmitPasscode(); },
		[](bool value) {
			Core::App().settings().fork().setAutoSubmitPasscode(value);
		},
		{ u"passcode"_q, u"lock"_q, u"auto"_q });
	builder.addDividerText(tr::lng_settings_auto_submit_passcode_about());
}

[[nodiscard]] QString RoundVideoSizeLabel(Core::RoundVideoSize size) {
	switch (size) {
	case Core::RoundVideoSize::Medium:
		return tr::lng_settings_round_video_size_medium(tr::now);
	case Core::RoundVideoSize::Large:
		return tr::lng_settings_round_video_size_large(tr::now);
	case Core::RoundVideoSize::Default:
		break;
	}
	return tr::lng_settings_round_video_size_small(tr::now);
}

[[nodiscard]] int RoundVideoSizeLabelWidth() {
	auto result = 0;
	const auto font = st::settingsScaleLabel.style.font;
	for (const auto size : {
			Core::RoundVideoSize::Default,
			Core::RoundVideoSize::Medium,
			Core::RoundVideoSize::Large }) {
		result = std::max(result, font->width(RoundVideoSizeLabel(size)));
	}
	return result;
}

void AddRoundVideoSizeControl(SectionBuilder &builder) {
	const auto values = std::array{ 0, 1, 2 };
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"ekzegram/round_video_size"_q,
		.title = tr::lng_settings_round_video_size(),
		.keywords = {
			u"round"_q,
			u"video"_q,
			u"message"_q,
			u"size"_q,
			u"circle"_q,
		},
	});
	builder.addControl({
		.factory = [=](not_null<Ui::VerticalLayout*> container) {
			auto sliderWithLabel = MakeSliderWithLabel(
				container,
				st::settingsScale,
				st::settingsScaleLabel,
				st::normalFont->spacew * 2,
				RoundVideoSizeLabelWidth(),
				true);
			const auto slider = sliderWithLabel.slider;
			const auto label = sliderWithLabel.label;
			const auto current = Core::App().settings().fork().roundVideoSize();
			label->setText(RoundVideoSizeLabel(current));
			slider->setPseudoDiscrete(
				int(values.size()),
				[=](int index) { return values[index]; },
				int(current),
				[=](int value) {
					label->setText(RoundVideoSizeLabel(
						Core::RoundVideoSize(value)));
				},
				[=](int value) {
					Core::App().settings().fork().setRoundVideoSize(
						Core::RoundVideoSize(value));
					Core::App().saveSettingsDelayed();
				});
			return std::move(sliderWithLabel.widget);
		},
		.title = tr::lng_settings_round_video_size(),
		.margin = st::settingsBigScalePadding,
	});
	builder.addDividerText(tr::lng_settings_round_video_size_about());
}

void BuildAppearanceSection(
		SectionBuilder &builder,
		Window::SessionController *controller) {
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"ekzegram/appearance"_q,
		.title = tr::lng_settings_appearance_title(),
		.keywords = { u"appearance"_q, u"square"_q, u"avatars"_q },
	});

	const auto square = builder.addButton({
		.id = u"ekzegram/square_avatars"_q,
		.title = tr::lng_settings_square_avatars(),
		.st = &st::settingsButtonNoIcon,
		.keywords = {
			u"square"_q,
			u"avatars"_q,
			u"userpic"_q,
			u"circle"_q,
			u"messages"_q,
			u"bubbles"_q,
			u"corners"_q,
			u"radius"_q,
		},
	});
	if (square) {
		const auto state = square->lifetime().make_state<rpl::variable<bool>>(
			Core::App().settings().fork().squareUserpics());
		square->toggleOn(state->value());
		square->toggledChanges() | rpl::on_next([=](bool enabled) {
			if (enabled == state->current()) {
				return;
			}
			*state = enabled;
			Core::App().settings().fork().setSquareUserpics(enabled);
			base::options::lookup<bool>(
				Ui::kOptionUseSmallMsgBubbleRadius).set(enabled);
			Core::App().saveSettingsDelayed();
			if (controller) {
				OfferRestart(controller);
			}
		}, square->lifetime());
	}

	const auto fwdDate = builder.addButton({
		.id = u"ekzegram/forwarded_date_title"_q,
		.title = tr::lng_settings_forwarded_date(),
		.st = &st::settingsButtonNoIcon,
		.keywords = {
			u"forward"_q,
			u"forwarded"_q,
			u"date"_q,
			u"title"_q,
		},
	});
	if (fwdDate) {
		const auto state = fwdDate->lifetime().make_state<rpl::variable<bool>>(
			Core::App().settings().fork().forwardedDateTitle());
		fwdDate->toggleOn(state->value());
		fwdDate->toggledChanges() | rpl::on_next([=](bool enabled) {
			if (enabled == state->current()) {
				return;
			}
			*state = enabled;
			if (!controller) {
				return;
			}
			controller->show(
				Ui::MakeConfirmBox({
					.text = tr::lng_settings_need_restart(),
					.confirmed = [=] {
						Core::App().settings().fork().setForwardedDateTitle(
							enabled);
						Core::App().saveSettingsDelayed();
						Core::Restart();
					},
					.cancelled = [=] { *state = !enabled; },
					.confirmText = tr::lng_settings_restart_now(),
					.cancelText = tr::lng_settings_restart_later(),
				}),
				Ui::LayerOption::KeepOther);
		}, fwdDate->lifetime());
	}

	AddRoundVideoSizeControl(builder);
}

void BuildBehaviorSection(SectionBuilder &builder) {
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"ekzegram/behavior"_q,
		.title = tr::lng_settings_behavior_title(),
		.keywords = { u"behavior"_q },
	});

	AddForkToggle(
		builder,
		u"ekzegram/audio_fade"_q,
		tr::lng_settings_audio_fade(),
		[] { return Core::App().settings().fork().audioFade(); },
		[](bool value) {
			Core::App().settings().fork().setAudioFade(value);
		},
		{ u"audio"_q, u"fade"_q, u"sound"_q });

	AddForkToggle(
		builder,
		u"ekzegram/last_seen_in_dialogs"_q,
		tr::lng_settings_last_seen_in_dialogs(),
		[] { return Core::App().settings().fork().lastSeenInDialogs(); },
		[](bool value) {
			Core::App().settings().fork().setLastSeenInDialogs(value);
		},
		{ u"last"_q, u"seen"_q, u"dialogs"_q });

	AddForkToggle(
		builder,
		u"ekzegram/scroll_by_messages"_q,
		tr::lng_settings_scroll_by_messages(),
		[] { return Core::App().settings().fork().scrollByMessages(); },
		[](bool value) {
			Core::App().settings().fork().setScrollByMessages(value);
		},
		{ u"scroll"_q, u"message"_q, u"arrow"_q, u"keyboard"_q });

	AddForkToggle(
		builder,
		u"ekzegram/copy_login_code"_q,
		tr::lng_settings_auto_copy_login_codes(),
		[] { return Core::App().settings().fork().copyLoginCode(); },
		[](bool value) {
			Core::App().settings().fork().setCopyLoginCode(value);
		},
		{ u"login"_q, u"code"_q, u"copy"_q, u"clipboard"_q });
	builder.addDividerText(tr::lng_settings_auto_copy_login_codes_about());
}

[[nodiscard]] QStringList CurrentEmojiSearchCodes() {
	const auto chosen = Core::App().settings().fork().emojiSearchLanguages();
	return chosen.split(',', Qt::SkipEmptyParts);
}

[[nodiscard]] QString EmojiSearchLanguagesLabel() {
	const auto codes = CurrentEmojiSearchCodes();
	if (codes.isEmpty()) {
		const auto loaded = ChatHelpers::EmojiKeywords::LoadedLanguages();
		return loaded.isEmpty()
			? tr::lng_settings_emoji_search_languages_automatic(tr::now)
			: (tr::lng_settings_emoji_search_languages_automatic(tr::now)
				+ u" ("_q + loaded.join(u", "_q) + u")"_q);
	}
	auto names = QStringList();
	for (const auto &code : codes) {
		names.push_back(Ui::LanguageName(LanguageId::FromName(code)));
	}
	return (names.size() > 2)
		? tr::lng_languages_count(tr::now, lt_count, names.size())
		: names.join(u", "_q);
}

void ShowEmojiSearchLanguagesBox(
		Window::SessionController *controller) {
	auto selected = std::vector<LanguageId>();
	for (const auto &code : CurrentEmojiSearchCodes()) {
		const auto id = LanguageId::FromName(code);
		if (id.known()) {
			selected.push_back(id);
		}
	}
	controller->show(Box(
		Ui::ChooseLanguageBox,
		tr::lng_settings_emoji_search_languages(),
		[=](std::vector<LanguageId> &&list) {
			auto codes = QStringList();
			for (const auto &id : list) {
				codes.push_back(id.twoLetterCode());
			}
			codes.sort();
			Core::App().settings().fork().setEmojiSearchLanguages(
				codes.join(','));
			Core::App().saveSettingsDelayed();
			Core::App().emojiKeywords().refresh();
		},
		std::move(selected),
		true,
		[](LanguageId) { return true; }));
}

void BuildEmojiSection(
		SectionBuilder &builder,
		Window::SessionController *controller) {
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"ekzegram/emoji"_q,
		.title = tr::lng_settings_emoji_search_title(),
		.keywords = { u"emoji"_q, u"search"_q, u"languages"_q },
	});

	const auto cleared = std::make_shared<rpl::event_stream<>>();
	builder.addButton({
		.id = u"ekzegram/emoji_search_languages"_q,
		.title = tr::lng_settings_emoji_search_languages(),
		.st = &st::settingsButtonNoIcon,
		.label = rpl::merge(
			rpl::single(QString()),
			Core::App().settings().fork().changes()
				| rpl::map([] { return QString(); }),
			cleared->events() | rpl::map([] { return QString(); })
		) | rpl::map([] { return EmojiSearchLanguagesLabel(); }),
		.onClick = [=] { ShowEmojiSearchLanguagesBox(controller); },
		.keywords = { u"emoji"_q, u"search"_q, u"languages"_q },
	});
	builder.addButton({
		.id = u"ekzegram/emoji_search_languages_clear"_q,
		.title = tr::lng_settings_emoji_search_languages_clear(),
		.st = &st::settingsButtonNoIcon,
		.onClick = [=] {
			ChatHelpers::EmojiKeywords::ClearLoadedLanguages();
			Core::App().emojiKeywords().refresh();
			cleared->fire({});
			controller->showToast(
				tr::lng_settings_emoji_search_languages_cleared(tr::now));
		},
		.keywords = { u"emoji"_q, u"cache"_q, u"clear"_q },
	});
	builder.addDividerText(tr::lng_settings_emoji_search_languages_about());
}

void BuildMenuSection(
		SectionBuilder &builder,
		Window::SessionController *controller) {
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"ekzegram/menu"_q,
		.title = tr::lng_settings_menu_title(),
		.keywords = { u"menu"_q, u"search"_q, u"markdown"_q },
	});

	const auto search = builder.addButton({
		.id = u"ekzegram/search_selected"_q,
		.title = tr::lng_settings_search_engine(),
		.st = &st::settingsButtonNoIcon,
		.keywords = { u"search"_q, u"engine"_q, u"selected"_q },
	});
	if (search) {
		const auto state = search->lifetime().make_state<rpl::variable<bool>>(
			Core::App().settings().fork().searchSelected());
		search->toggleOn(state->value());
		search->toggledChanges() | rpl::on_next([=](bool enabled) {
			if (enabled == state->current()) {
				return;
			} else if (!enabled) {
				*state = false;
				Core::App().settings().fork().setSearchSelected(false);
				Core::App().saveSettingsDelayed();
				return;
			}
			*state = true;
			controller->show(
				Fork::MakeSearchEngineBox([=](bool ok) {
					Core::App().settings().fork().setSearchSelected(ok);
					Core::App().saveSettingsDelayed();
					if (!ok) {
						*state = false;
					}
				}),
				Ui::LayerOption::KeepOther);
		}, search->lifetime());
	}

	AddForkToggle(
		builder,
		u"ekzegram/remember_media"_q,
		tr::lng_settings_remember_media_menu(),
		[] {
			return Core::App().settings().fork().addToMenuRememberMedia();
		},
		[](bool value) {
			Core::App().settings().fork().setAddToMenuRememberMedia(value);
		},
		{ u"media"_q, u"remember"_q, u"menu"_q });

	builder.addButton({
		.id = u"ekzegram/markdown_clipboard"_q,
		.title = tr::lng_settings_markdown_clipboard_text(),
		.st = &st::settingsButtonNoIcon,
		.onClick = [=] {
			controller->show(Menu::MakeMarkdownClipboardTextBox());
		},
		.keywords = { u"markdown"_q, u"clipboard"_q, u"save"_q },
	});
}

void BuildLinksSection(
		SectionBuilder &builder,
		Window::SessionController *controller) {
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"ekzegram/links"_q,
		.title = tr::lng_settings_links_title(),
		.keywords = { u"links"_q, u"paste"_q, u"uri"_q },
	});

	builder.addButton({
		.id = u"ekzegram/link_replacements"_q,
		.title = tr::lng_fork_link_replacements(),
		.st = &st::settingsButtonNoIcon,
		.label = rpl::single(rpl::empty_value()) | rpl::then(
			Forkgram::LinkReplacements::Changes()
		) | rpl::map([] {
			return Forkgram::LinkReplacements::Enabled()
				? QString::number(Forkgram::LinkReplacements::EnabledCount())
				: tr::lng_settings_cloud_password_off(tr::now);
		}),
		.onClick = [=] {
			controller->show(Box(Forkgram::LinkReplacementsBox));
		},
		.keywords = { u"link"_q, u"replace"_q, u"paste"_q, u"regex"_q },
	});

	const auto uri = builder.addButton({
		.id = u"ekzegram/uri_scheme"_q,
		.title = tr::lng_settings_uri_scheme(),
		.st = &st::settingsButtonNoIcon,
		.keywords = { u"uri"_q, u"scheme"_q, u"custom"_q },
	});
	if (uri) {
		const auto state = uri->lifetime().make_state<rpl::variable<bool>>(
			Core::App().settings().fork().askUriScheme());
		uri->toggleOn(state->value());
		uri->toggledChanges() | rpl::on_next([=](bool enabled) {
			if (enabled == state->current()) {
				return;
			} else if (!enabled) {
				*state = false;
				Core::App().settings().fork().setAskUriScheme(false);
				Core::App().saveSettingsDelayed();
				return;
			}
			*state = true;
			controller->show(
				Box(Forkgram::UriSchemeBox, [=](bool ok) {
					Core::App().settings().fork().setAskUriScheme(ok);
					Core::App().saveSettingsDelayed();
					if (!ok) {
						*state = false;
					}
				}),
				Ui::LayerOption::KeepOther);
		}, uri->lifetime());
	}
	builder.addDividerText(tr::lng_fork_link_replacements_about());
}

} // namespace

class Fork : public Section<Fork> {
public:
	Fork(
		QWidget *parent,
		Window::SessionController *controller);

	[[nodiscard]] rpl::producer<QString> title() override;

private:
	void setupContent();

};

const auto kMeta = BuildHelper({
	.id = Fork::Id(),
	.parentId = MainId(),
	.title = &tr::lng_settings_section_ekzegram,
	.icon = &st::menuIconCustomize,
}, [](SectionBuilder &builder) {
	const auto controller = builder.controller();
	BuildWidgetsSection(builder, controller);
	BuildPasscodeSection(builder);
	BuildAppearanceSection(builder, controller);
	BuildBehaviorSection(builder);
	BuildLinksSection(builder, controller);
	BuildMenuSection(builder, controller);
	BuildEmojiSection(builder, controller);
});

const SectionBuildMethod kForkSection = kMeta.build;

Fork::Fork(
	QWidget *parent,
	Window::SessionController *controller)
: Section(parent, controller) {
	setupContent();
}

rpl::producer<QString> Fork::title() {
	return tr::lng_settings_section_ekzegram();
}

void Fork::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);

	build(content, kForkSection);

	Ui::ResizeFitChild(this, content);
}

Type ForkId() {
	return Fork::Id();
}

} // namespace Settings
