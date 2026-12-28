// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/monitoring/monitoring_section.h"

#include "ayu/data/ayu_database.h"
#include "ayu/features/monitoring/channel_monitoring.h"
#include "ayu/ui/settings/settings_main.h"
#include "base/unixtime.h"
#include "data/data_channel.h"
#include "data/data_session.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "settings/settings_builder.h"
#include "settings/settings_common.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/rect.h"
#include "ui/rp_widget.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/scroll_area.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include "styles/style_ayu_styles.h"
#include "styles/style_boxes.h"
#include "styles/style_giveaway.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_premium.h"
#include "styles/style_settings.h"

#include <QtCore/QDateTime>
#include <QtCore/QFileInfo>
#include <QtCore/QLocale>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtGui/QDesktopServices>

namespace Settings {
namespace {

using namespace Builder;

constexpr auto kArchiveMessagesLimit = size_t(300);

[[nodiscard]] ID OwnerId(not_null<Main::Session*> session) {
	return ID(session->userId().bare & PeerId::kChatTypeMask);
}

[[nodiscard]] PeerId ToPeerId(ID value) {
	return PeerId(PeerIdHelper(BareId(value)));
}

[[nodiscard]] QString RecordName(const MonitoredChannel &record) {
	if (!record.title.empty()) {
		return QString::fromStdString(record.title);
	}
	return u"@"_q + QString::fromStdString(record.username);
}

[[nodiscard]] QString FormatTimestamp(int seconds) {
	if (seconds <= 0) {
		return {};
	}
	return QLocale().toString(
		base::unixtime::parse(TimeId(seconds)),
		QLocale::ShortFormat);
}

void ShowArchiveBox(
		not_null<Window::SessionController*> controller,
		MonitoredChannel record) {
	const auto session = &controller->session();
	const auto owner = OwnerId(session);
	auto messages = AyuDatabase::getMonitoringMessages(owner, record.peerId);
	if (messages.size() > kArchiveMessagesLimit) {
		messages.resize(kArchiveMessagesLimit);
	}
	const auto title = u"Архив: "_q + RecordName(record);
	controller->show(Box([title, messages = std::move(messages)](
			not_null<Ui::GenericBox*> box) {
		box->setStyle(st::giveawayGiftCodeBox);
		box->setNoContentMargin(true);
		box->setTitle(rpl::single(title));
		box->setWidth(int(st::aboutWidth * 1.4));
		box->verticalLayout()->resizeToWidth(box->width());
		const auto layout = box->verticalLayout();
		if (messages.empty()) {
			layout->add(
				object_ptr<Ui::FlatLabel>(
					layout,
					rpl::single(QString(
						u"В архиве пока нет сообщений. Сохранение начнётся "
						u"после первой синхронизации канала."_q)),
					st::boxDividerLabel),
				st::boxRowPadding);
		} else {
			const auto availableWidth = box->width()
				- rect::m::sum::h(st::boxRowPadding);
			const auto container = layout->add(
				object_ptr<Ui::RpWidget>(layout),
				st::boxRowPadding);
			const auto scroll = Ui::CreateChild<Ui::ScrollArea>(
				container,
				st::boxScroll);
			const auto content = scroll->setOwnedWidget(
				object_ptr<Ui::VerticalLayout>(scroll));
			for (const auto &message : messages) {
				auto meta = QStringList();
				const auto date = FormatTimestamp(message.date);
				if (!date.isEmpty()) {
					meta.push_back(date);
				}
				if (!message.author.empty()) {
					meta.push_back(QString::fromStdString(message.author));
				}
				if (!message.mediaType.empty()) {
					meta.push_back(QString::fromStdString(message.mediaType));
				}
				if (message.deleted) {
					meta.push_back(u"удалено"_q);
				} else if (message.editDate) {
					meta.push_back(u"изменено"_q);
				}
				auto text = QString::fromStdString(message.text);
				if (text.isEmpty()) {
					text = u"[без текста]"_q;
				}
				const auto label = content->add(
					object_ptr<Ui::FlatLabel>(
						content,
						rpl::single(text + u"\n"_q + meta.join(u" · "_q)),
						st::boxLabel),
					st::boxRowPadding);
				label->setSelectable(true);

				const auto path = QString::fromStdString(message.mediaPath);
				if (!path.isEmpty()) {
					const auto exists = QFileInfo::exists(path);
					const auto mediaButton = content->add(
						object_ptr<Ui::SettingsButton>(
							content,
							rpl::single(exists
								? u"Открыть медиа: "_q
									+ QFileInfo(path).fileName()
								: u"Медиа ещё не скачано: "_q
									+ QFileInfo(path).fileName()),
							st::settingsButtonNoIcon),
						st::boxRowPadding);
					mediaButton->setClickedCallback([=] {
						if (QFileInfo::exists(path)) {
							QDesktopServices::openUrl(
								QUrl::fromLocalFile(path));
						}
					});
				}
			}
			content->resizeToWidth(availableWidth);
			const auto needsScroll = content->height()
				> st::maxPluginDescriptionHeight;
			const auto scrollPad = needsScroll
				? (st::boxScroll.width + st::lineWidth)
				: 0;
			if (needsScroll) {
				content->resizeToWidth(availableWidth - scrollPad);
			}
			container->resize(
				availableWidth,
				std::min(
					content->height(),
					st::maxPluginDescriptionHeight));
			container->sizeValue(
			) | rpl::on_next([=](QSize size) {
				scroll->setGeometry(0, 0, size.width(), size.height());
				content->resizeToWidth(size.width() - scrollPad);
			}, container->lifetime());
		}
		box->addButton(tr::lng_box_ok(), [=] {
			box->closeBox();
		});
	}));
}

class MonitoringContent final : public Ui::VerticalLayout {
public:
	MonitoringContent(
		QWidget *parent,
		not_null<Window::SessionController*> controller)
	: Ui::VerticalLayout(parent)
	, _controller(controller) {
		buildStatic();
		rebuildList();

		ChannelMonitoring::changes(
		) | rpl::on_next([=] {
			// Changes can be fired from a click handler of a row button;
			// rebuilding the list synchronously would destroy that button
			// while it is still dispatching the click.
			if (_rebuildScheduled) {
				return;
			}
			_rebuildScheduled = true;
			crl::on_main(this, [=] {
				_rebuildScheduled = false;
				rebuildList();
			});
		}, lifetime());
	}

private:
	void buildStatic();
	void rebuildList();
	void submit();
	void openRecord(const MonitoredChannel &record);
	void setStatus(const QString &text);

	not_null<Window::SessionController*> _controller;
	Ui::InputField *_field = nullptr;
	Ui::FlatLabel *_status = nullptr;
	Ui::VerticalLayout *_list = nullptr;
	bool _rebuildScheduled = false;

};

void MonitoringContent::buildStatic() {
	Ui::AddSkip(this);
	Ui::AddSubsectionTitle(this, rpl::single(u"Мониторинг каналов"_q));
	Ui::AddDividerText(this, rpl::single(QString(
		u"Добавляйте публичные каналы и супергруппы по @username или ссылке "
		u"t.me/... Наблюдение идёт без вступления: вы не появляетесь в "
		u"участниках, клиент не отправляет отчёты о прочтении и просмотрах. "
		u"Синхронизация работает, пока приложение запущено.\n\n"
		u"Сообщения, фото, видео и файлы сохраняются локально в "
		u"tdata/ayu/monitoring. Если сообщение удалили в Telegram, его текст "
		u"и уже скачанное медиа остаются в архиве.\n\n"
		u"ЛКМ по записи — открыть канал, кнопка «Архив» — посмотреть "
		u"сохранённые сообщения, ПКМ — удалить из мониторинга."_q)));

	_field = add(
		object_ptr<Ui::InputField>(
			this,
			st::defaultInputField,
			rpl::single(u"@username или t.me/username"_q),
			QString()),
		st::settingsCheckboxPadding);
	_field->submits(
	) | rpl::on_next([=] {
		submit();
	}, _field->lifetime());

	const auto addButton = add(
		object_ptr<Ui::SettingsButton>(
			this,
			rpl::single(u"Добавить в мониторинг"_q),
			st::settingsButtonNoIcon));
	addButton->setClickedCallback([=] {
		submit();
	});

	_status = add(
		object_ptr<Ui::FlatLabel>(this, rpl::single(QString()), st::boxLabel),
		st::settingsCheckboxPadding);

	_list = add(object_ptr<Ui::VerticalLayout>(this));
}

void MonitoringContent::setStatus(const QString &text) {
	if (_status) {
		_status->setText(rpl::single(text));
	}
}

void MonitoringContent::rebuildList() {
	if (!_list) {
		return;
	}
	_list->clear();

	const auto session = &_controller->session();
	const auto owner = OwnerId(session);
	const auto records = ChannelMonitoring::list(session);
	if (records.empty()) {
		Ui::AddDividerText(
			_list,
			rpl::single(QString(
				u"Пока ничего не отслеживается. Добавьте публичный канал "
				u"или чат выше — он появится в этом списке."_q)));
		return;
	}

	Ui::AddSubsectionTitle(_list, rpl::single(u"Отслеживаемые"_q));

	const auto now = base::unixtime::now();
	for (const auto &record : records) {
		const auto messages = AyuDatabase::getMonitoringMessages(
			owner,
			record.peerId);
		auto deleted = 0;
		auto media = 0;
		for (const auto &message : messages) {
			if (message.deleted) {
				++deleted;
			}
			if (!message.mediaPath.empty()) {
				++media;
			}
		}

		auto title = QString::fromStdString(record.title);
		if (title.isEmpty()) {
			title = u"@"_q + QString::fromStdString(record.username);
		}
		auto label = title;
		if (!record.username.empty()) {
			label += u" (@"_q + QString::fromStdString(record.username) + u")"_q;
		}
		label += u" · сообщений: "_q + QString::number(messages.size());
		if (media > 0) {
			label += u", медиа: "_q + QString::number(media);
		}
		if (deleted > 0) {
			label += u", удалено: "_q + QString::number(deleted);
		}
		if (!record.lastError.empty()) {
			label += u" · "_q + QString::fromStdString(record.lastError);
		} else if (!record.lastSyncAt) {
			label += u" · ожидает синхронизации"_q;
		}

		const auto button = _list->add(
			object_ptr<Ui::SettingsButton>(
				_list,
				rpl::single(label),
				st::settingsButtonNoIcon));
		button->setAcceptBoth();
		const auto peerId = ToPeerId(record.peerId);
		button->addClickHandler([=](Qt::MouseButton which) {
			if (which == Qt::RightButton) {
				const auto name = RecordName(record);
				_controller->show(Ui::MakeConfirmBox({
					.text = rpl::single(
						u"Удалить «"_q + name
						+ u"» из мониторинга? Локальный архив "
						u"сообщений и медиа будет очищен."_q),
					.confirmed = crl::guard(this, [=](Fn<void()> close) {
						ChannelMonitoring::remove(
							&_controller->session(),
							peerId);
						setStatus(
							name + u" удалён из мониторинга, "
							u"архив очищен."_q);
						close();
					}),
					.confirmText = rpl::single(u"Удалить"_q),
					.confirmStyle = &st::attentionBoxButton,
				}));
				return;
			} else if (which == Qt::LeftButton) {
				openRecord(record);
			}
		});

		const auto archiveButton = _list->add(
			object_ptr<Ui::SettingsButton>(
				_list,
				rpl::single(
					u"Архив сообщений: "_q
					+ QString::number(messages.size())
					+ (deleted > 0
						? u" (удалено: "_q + QString::number(deleted) + u")"_q
						: QString())),
				st::settingsButtonNoIcon));
		archiveButton->setClickedCallback([=] {
			ShowArchiveBox(_controller, record);
		});

		if (record.lastSyncAt) {
			const auto minutes = std::max<int>(
				0,
				(now - record.lastSyncAt) / 60);
			const auto syncText = (minutes < 1)
				? u"проверено только что"_q
				: u"проверено "_q
					+ QString::number(minutes)
					+ u" мин. назад"_q;
			Ui::AddDividerText(_list, rpl::single(syncText));
		}
	}
}

void MonitoringContent::submit() {
	const auto session = &_controller->session();
	const auto input = _field ? _field->getLastText().trimmed() : QString();
	const auto username = ChannelMonitoring::normalizeUsername(input);
	if (username.isEmpty()) {
		setStatus(QString(
			u"Введите публичный @username или ссылку вида "
			u"https://t.me/username."_q));
		return;
	}

	setStatus(u"Проверяем @"_q + username + u"..."_q);
	ChannelMonitoring::resolveUsername(
		session,
		username,
		crl::guard(this, [=](ChannelData *channel) {
			if (!channel) {
				setStatus(QString(
					u"Публичный канал или чат не найден. Проверьте "
					u"@username — пользователи и боты не поддерживаются."_q));
				return;
			}
			if (!channel->isPublic() || channel->username().isEmpty()) {
				setStatus(QString(
					u"Это не публичный канал или чат. Приватные "
					u"приглашения добавить нельзя."_q));
				return;
			}
			if (!channel->isBroadcast() && !channel->isMegagroup()) {
				setStatus(QString(
					u"Поддерживаются только публичные каналы и "
					u"супергруппы."_q));
				return;
			}
			if (channel->amIn()) {
				setStatus(QString(
					u"Вы уже подписаны на этот канал или чат. Мониторинг "
					u"создан для публичных каналов, на которые вы не "
					u"подписаны."_q));
				return;
			}

			ChannelMonitoring::add(session, channel);
			if (_field) {
				_field->setText(QString());
			}
			setStatus(
				u"@"_q + channel->username()
				+ u" добавлен в мониторинг. Наблюдение идёт без "
				u"вступления, история и медиа сохраняются."_q);
		}));
}

void MonitoringContent::openRecord(const MonitoredChannel &record) {
	const auto session = &_controller->session();
	const auto peerId = ToPeerId(record.peerId);
	if (const auto peer = session->data().peerLoaded(peerId)) {
		_controller->showPeerHistory(peer);
		return;
	}
	setStatus(u"Загружаем @"_q + QString::fromStdString(record.username) + u"..."_q);
	ChannelMonitoring::resolveUsername(
		session,
		QString::fromStdString(record.username),
		crl::guard(this, [=](ChannelData *channel) {
			if (channel) {
				_controller->showPeerHistory(channel);
			} else if (_status) {
				_status->setText(rpl::single(QString(
					u"Не удалось открыть канал. Проверьте, что он всё ещё "
					u"публичный."_q)));
			}
		}));
}

const auto kMeta = BuildHelper({
	.id = AyuMonitoring::Id(),
	.parentId = AyuMain::Id(),
	.title = u"Мониторинг каналов"_q,
	.icon = &st::menuIconChannel,
}, [](SectionBuilder &builder) {
	builder.add([](const WidgetContext &ctx) -> SectionBuilder::WidgetToAdd {
		return {
			.widget = object_ptr<MonitoringContent>(
				ctx.container,
				ctx.controller),
		};
	});
});

} // namespace

rpl::producer<QString> AyuMonitoring::title() {
	return rpl::single(u"Мониторинг каналов"_q);
}

AyuMonitoring::AyuMonitoring(
		QWidget *parent,
		not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	setupContent();
}

void AyuMonitoring::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, kMeta.build);
	Ui::ResizeFitChild(this, content);
}

Type AyuMonitoringId() {
	return AyuMonitoring::Id();
}

} // namespace Settings
