#include "UCalculationChannelsWidget.h"
#include "ui_UCalculationChannelsWidget.h"
#include "UGEngineControlWidget.h"
#include "UContextHelp.h"
#include "../../Core/Application/UEngineControlThread.h"
#include "../../Core/Engine/ProjectRevision.h"

#include <rdk_init.h>
#include <QLocale>
#include <QMessageBox>
#include <QKeySequence>
#include <QSignalBlocker>
#include <QToolBar>
#include <QVBoxLayout>

namespace {
bool russianChannelMessages()
{
  const auto language = qEnvironmentVariable("NMSDK_TRAINING_LANGUAGE");
  return language == "ru" || (language.isEmpty() && QLocale().language() == QLocale::Russian);
}

UGEngineControlWidget* editableHost(QWidget* panel, RDK::UApplication* app)
{
  if(!app || !app->GetProjectOpenFlag()) return nullptr;
  // Follow the dock's owner even when the channel panel is floating.
  UGEngineControlWidget* host = nullptr;
  for(auto* parent = panel->parentWidget(); parent && !host; parent = parent->parentWidget())
    host = qobject_cast<UGEngineControlWidget*>(parent);
  if(!host || host->engineApplication() != app) return nullptr;

  bool busy = host->calculationScheduled() || host->hasPendingEditor();
  for(int i = 0; !busy && i < app->GetNumChannels(); ++i)
  {
    const auto* thread = app->GetEngineControl()->GetEngineThread(i);
    busy = !thread || thread->IsCalcStarted() || !thread->WaitForCalculationComplete(0) ||
           app->CheckCalcState(i) != RDK::UEngineControl::csStopped;
  }
  if(!busy) return host;
  const bool ru = russianChannelMessages();
  QMessageBox::warning(panel, ru ? QStringLiteral("Каналы расчёта") : QObject::tr("Calculation channels"),
      ru ? QStringLiteral("Остановите расчёт во всех каналах и завершите редактирование перед изменением списка каналов.")
         : QObject::tr("Stop calculation in all channels and finish editing before changing the channel list."));
  return nullptr;
}

void insertChannel(QWidget* panel, RDK::UApplication* app, int index)
{
  if(app->InsertChannel(index)) return;
  const bool ru = russianChannelMessages();
  QMessageBox::warning(panel, ru ? QStringLiteral("Вставка канала") : QObject::tr("Insert channel"),
      ru ? QStringLiteral("Не удалось вставить канал. Проверьте доступ к каталогу проекта.")
         : QObject::tr("Could not insert a channel. Check access to the project directory."));
}
}

UCalculationChannelsWidget::UCalculationChannelsWidget(QWidget *parent, RDK::UApplication *app) :
    UVisualControllerWidget(parent, app),
    ui(new Ui::UCalculationChannelsWidget)
{
  ui->setupUi(this);
  UContextHelp::assign("channels-widget.html#edit", {ui->actionAddChannel, ui->actionInsertChannel, ui->actionDeleteSelectedChannel, ui->actionCloneChannel});
  UContextHelp::assign("channels-widget.html#control", {ui->actionStartChannel, ui->actionPauseChannel, ui->actionResetChannel});
  UpdateInterval = 0;
  currentChannel = 0;
  CheckModelFlag =false;
  setAccessibleName("UCalculationChannelsWidget");

  // Persistent compact toolbar (actions also remain in context menu).
  if (auto* root = qobject_cast<QVBoxLayout*>(layout()))
  {
      auto* bar = new QToolBar(tr("Channels"), this);
      bar->setIconSize(QSize(16, 16));
      bar->addAction(ui->actionAddChannel);
      bar->addAction(ui->actionInsertChannel);
      bar->addAction(ui->actionDeleteSelectedChannel);
      bar->addAction(ui->actionCloneChannel);
      bar->addSeparator();
      bar->addAction(ui->actionStartChannel);
      bar->addAction(ui->actionPauseChannel);
      bar->addAction(ui->actionResetChannel);
      root->insertWidget(0, bar);
  }

  //contextMenu
  QAction *actionSeparator1 = new QAction(this);
  actionSeparator1->setSeparator(true);

  ui->listWidgetChannels->addAction(ui->actionAddChannel);
  ui->listWidgetChannels->addAction(ui->actionInsertChannel);
  ui->listWidgetChannels->addAction(ui->actionDeleteSelectedChannel);
  ui->listWidgetChannels->addAction(ui->actionCloneChannel);
  ui->listWidgetChannels->addAction(actionSeparator1);
  ui->listWidgetChannels->addAction(ui->actionStartChannel);
  ui->listWidgetChannels->addAction(ui->actionPauseChannel);
  ui->listWidgetChannels->addAction(ui->actionResetChannel);
  connect(ui->actionAddChannel, SIGNAL(triggered(bool)), this, SLOT(actionAddChannel()));
  connect(ui->actionInsertChannel, SIGNAL(triggered(bool)), this, SLOT(actionInsertChannel()));
  connect(ui->actionDeleteSelectedChannel, SIGNAL(triggered(bool)), this, SLOT(actionDeleteSelectedChannel()));
  connect(ui->actionCloneChannel, SIGNAL(triggered(bool)), this, SLOT(actionCloneChannel()));
  connect(ui->actionStartChannel, SIGNAL(triggered(bool)), this, SLOT(actionStartChannel()));
  connect(ui->actionPauseChannel, SIGNAL(triggered(bool)), this, SLOT(actionPauseChannel()));
  connect(ui->actionResetChannel, SIGNAL(triggered(bool)), this, SLOT(actionResetChannel()));
  ui->actionStartChannel->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+S")));
  ui->actionStartChannel->setShortcutContext(Qt::WidgetWithChildrenShortcut);
  ui->actionPauseChannel->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+P")));
  ui->actionPauseChannel->setShortcutContext(Qt::WidgetWithChildrenShortcut);
  ui->actionStartChannel->setObjectName(QStringLiteral("startSelectedChannelAction"));
  ui->actionPauseChannel->setObjectName(QStringLiteral("pauseSelectedChannelAction"));

  connect(ui->listWidgetChannels, SIGNAL(itemSelectionChanged()), this, SLOT(channelSelectionChanged()));

  UpdateInterface(true);
}

UCalculationChannelsWidget::~UCalculationChannelsWidget()
{
    delete ui;
}

void UCalculationChannelsWidget::AUpdateInterface()
{
  const int newCount = qMax(0, Core_GetNumChannels());
  const QSignalBlocker blocker(ui->listWidgetChannels);
  ui->listWidgetChannels->setUpdatesEnabled(false);

  while(ui->listWidgetChannels->count() > newCount)
      delete ui->listWidgetChannels->takeItem(ui->listWidgetChannels->count() - 1);
  while(ui->listWidgetChannels->count() < newCount)
      new QListWidgetItem(ui->listWidgetChannels);

  channelsCounter = newCount;
  if(channelsCounter > 0)
      currentChannel = qBound(0, Core_GetSelectedChannelIndex(), channelsCounter - 1);
  else
      currentChannel = 0;

  for(int i = 0; i < channelsCounter; i++)
  {
    QListWidgetItem *item = ui->listWidgetChannels->item(i);
    const bool active = (i == currentChannel);
    item->setText(active ? tr("Ch %1 ●").arg(i) : tr("Ch %1").arg(i));
    item->setData(Qt::UserRole, i);
    item->setToolTip(tr("Calculation channel %1").arg(i));
  }
  ui->listWidgetChannels->setCurrentRow(channelsCounter > 0 ? currentChannel : -1);
  ui->listWidgetChannels->setUpdatesEnabled(true);
  ui->listWidgetChannels->viewport()->update();
  emit updateVisibility();
}

void UCalculationChannelsWidget::setLlmActiveChannel(int channel_index)
{
    if(!application || channel_index < 0)
        return;
    Core_SelectChannel(channel_index);
    currentChannel = channel_index;
    for(int i = 0; i < ui->listWidgetChannels->count(); ++i)
    {
        QListWidgetItem* item = ui->listWidgetChannels->item(i);
        if(!item)
            continue;
        if(item->data(Qt::UserRole).toInt() == channel_index)
        {
            ui->listWidgetChannels->setCurrentItem(item);
            break;
        }
    }
    RDK::UIVisualControllerStorage::UpdateInterface(true);
}

void UCalculationChannelsWidget::channelSelectionChanged()
{
  if(!application) return;
  if(!application->GetProjectOpenFlag()) return;

  QListWidgetItem *item = ui->listWidgetChannels->currentItem();
  if(!item) return;

  int selectedChannel = item->data(Qt::UserRole).toInt();
  if(selectedChannel == currentChannel) return;
  currentChannel = item->data(Qt::UserRole).toInt();
  Core_SelectChannel(currentChannel);
  RDK::UIVisualControllerStorage::UpdateInterface(true);
}

void UCalculationChannelsWidget::actionAddChannel()
{
  if(!editableHost(this, application)) return;
  insertChannel(this, application, application->GetNumChannels());
  UpdateInterface(true);
}

void UCalculationChannelsWidget::actionInsertChannel()
{
  if(!editableHost(this, application)) return;
  QListWidgetItem *item = ui->listWidgetChannels->currentItem();
  if(!item) return;

  insertChannel(this, application, item->data(Qt::UserRole).toInt());
  UpdateInterface(true);
}

void UCalculationChannelsWidget::actionDeleteSelectedChannel()
{
  if(!editableHost(this, application)) return;

  QListWidgetItem *item = ui->listWidgetChannels->currentItem();
  if(!item)
      return;

  const int ch = item->data(Qt::UserRole).toInt();
  const auto opening = RDK::ProjectRevision::opening();
  const auto edits = RDK::ProjectRevision::edits();
  if (QMessageBox::question(this, tr("Delete channel"),
                            tr("Delete channel %1?").arg(ch), QMessageBox::Yes | QMessageBox::Cancel,
                            QMessageBox::Cancel)
      != QMessageBox::Yes)
      return;

  // A modal question runs a nested event loop. Recheck the target and work
  // scheduled while the dialog was open before acting on the earlier index.
  if(opening != RDK::ProjectRevision::opening() || edits != RDK::ProjectRevision::edits() ||
     currentChannel != ch || !editableHost(this, application)) return;
  if(!application->DeleteChannel(ch))
  {
    const bool ru = russianChannelMessages();
    QMessageBox::warning(this, ru ? QStringLiteral("Удаление канала") : tr("Delete channel"),
        ru ? QStringLiteral("Не удалось удалить канал. Нулевой канал должен оставаться в проекте.")
           : tr("Could not delete the channel. Channel zero must remain in the project."));
  }
  UpdateInterface(true);
}

void UCalculationChannelsWidget::actionStartChannel()
{
  if(!application) return;
  if(!application->GetProjectOpenFlag()) return;

  application->StartChannel(currentChannel);
}

void UCalculationChannelsWidget::actionPauseChannel()
{
  if(!application) return;
  if(!application->GetProjectOpenFlag()) return;

  application->PauseChannel(currentChannel);
}

void UCalculationChannelsWidget::actionResetChannel()
{
  if(!application) return;
  if(!application->GetProjectOpenFlag()) return;

  application->ResetChannel(currentChannel);
}

void UCalculationChannelsWidget::actionCloneChannel()
{
  auto* host = editableHost(this, application);
  if(!host) return;
  const int source = currentChannel;
  const bool ru = russianChannelMessages();
  const auto title = ru ? QStringLiteral("Копирование канала") : tr("Clone channel");
  if(host->hasUnsavedModelChanges())
  {
    const auto opening = RDK::ProjectRevision::opening();
    const auto edits = RDK::ProjectRevision::edits();
    const auto message = ru
        ? QStringLiteral("В проекте есть несохранённые изменения. Копия канала %1 будет создана из файлов на диске. Чтобы включить последние изменения, отмените действие и сохраните проект. Скопировать сохранённую версию?")
        : tr("The project has unsaved changes. Channel %1 will be copied from disk. To include recent edits, cancel and save the project first. Copy the saved version?");
    if(QMessageBox::question(this, title, message.arg(source), QMessageBox::Yes | QMessageBox::Cancel,
                            QMessageBox::Cancel) != QMessageBox::Yes) return;
    if(opening != RDK::ProjectRevision::opening() || edits != RDK::ProjectRevision::edits() ||
       currentChannel != source || !editableHost(this, application)) return;
  }

  if(!application->CloneChannel(source, application->GetNumChannels()))
  {
    const auto message = ru
        ? QStringLiteral("Не удалось скопировать канал %1. Проверьте сохранённую модель, файлы параметров и состояния, если они есть, и доступ на запись в каталог проекта. Подробности см. в журнале.")
        : tr("Could not clone channel %1. Check the saved model, any parameter or state files, and write access to the project directory. See the log for details.");
    QMessageBox::warning(this, title, message.arg(source));
  }
  UpdateInterface(true);
}
