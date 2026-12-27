#ifndef UCREATEPROJECTWIZARDWIDGET_H
#define UCREATEPROJECTWIZARDWIDGET_H
#include <QDir>
#include <functional>
#include <QWizard>
#include <QListWidgetItem>
#include <QStringListModel>
#include <QPlainTextEdit>
#include <QPushButton>

#include <rdk_application.h>
#include "UClassesListWidget.h"

class UMarkdownViewerWidget;



namespace Ui {
class UCreateConfigurationWizardWidget;
}

class UCreateConfigurationWizardWidget : public QWizard
{
  Q_OBJECT

public:
  explicit UCreateConfigurationWizardWidget(QWidget *parent = 0, RDK::UApplication *app = NULL);
  ~UCreateConfigurationWizardWidget();
  void beginCreation(std::function<bool()> confirm);
  void beginEditing();

public slots:
  // radio buttons Channel Properties - Model selection
  void onMSPredefinedModel   (bool checked);
  void onMSLoadModelFromFile (bool checked);
  void onMSModelFromComponent(bool checked);
  void modelFromFileNameChanged(QString value);
  void modelFromComponentChanged();
  void onMSLoadModelFromModelsCollection (bool checked);

  // channels number stuff
  void setApplySettingToAllChannels(bool checked);
  void setCalculationChannelsNumber(int value);
  void channelSelectionChanged(QListWidgetItem *current, QListWidgetItem *previous);
  void channelSelectionChanged(int channel_index);

  // Browse buttons
  void browseNewProjectDirectory();
  void browseModelXML();

  // radio buttons Project Type
  void onPTUniversal(bool checked);
  void onPTVideoAnalysis(bool checked);
  void onPTModeling(bool checked);

  // time step duration
  void defaultTimeChanged(QString value);
  void globalTimeChanged (QString value);

  // radio buttons Calculation Mode
  void onCMSimple   (bool checked);
  void onCMRealTime (bool checked);
  void onCMBySignal (bool checked);
  void onCMFastest  (bool checked);

  void maxCalculationModelTimeChanged(QString text);
  void minInterstepIntervalChanged(QString text);

  // checkboxes at the bottom
  void setInitAfterLoad (bool checked);
  void setResetAfterLoad(bool checked);
  void setDebugMode     (bool checked);

  void selectPredefinedStructure(QListWidgetItem* item);

  void selectDebugEvents(int state);
  void selectDebugEventsChannel(int state);

protected:
  virtual void accept() override;

  void showEvent(QShowEvent *ev);

  void UpdateInterface(void);

private slots:
  void on_listViewPredefinedStructures_activated(const QModelIndex &index);

  void on_listViewPredefinedStructures_clicked(const QModelIndex &index);

  void on_listViewModelsFromFile_clicked(const QModelIndex &index);

  void on_listViewModelsFromFile_activated(const QModelIndex &index);

  void on_checkBoxChannelDebugMode_stateChanged(int arg1);

  void on_checkBoxDebuggerMessageFlag_2_stateChanged(int arg1);

  void on_checkBoxLogEvents_2_stateChanged(int arg1);

  void on_lineEditChannelName_editingFinished();

  void on_checkBoxDebugSysEventsNone_2_clicked();

  void on_checkBoxDebugSysEventsNone_clicked();

private:
  std::function<bool()> confirmReplacement;
  Ui::UCreateConfigurationWizardWidget *ui;

  /// Конфигурация сервера
  RDK::TProjectConfig ProjectConfig;

  /// id текущего канала
  int channelNumber;

  /// Мапа моделей, которые необходимо загрузить из файла
  QMap<int, QString> modelsFromFile;

  // Данные для списка predefined structures
  QStringList PredefinedStructuresData;
  QStringListModel stringListModelPredefinedStructures;
  //Данные для списка Models from file
  QStringList ModelsFromFileData;
  QStringListModel stringListModelsFromFile;

  UClassesListWidget *classesList;

  RDK::UApplication *application;

  bool ChangeCheckDebugStateChannel;
  bool ChangeCheckDebugState;

  /// Виджет для отображения Markdown описания проекта
  UMarkdownViewerWidget* markdownViewer;

  /// Виджет для редактирования Markdown (показывается в режиме редактирования)
  QPlainTextEdit* markdownEditor;

  /// Кнопка переключения режимов просмотр/редактирование
  QPushButton* toggleEditButton;

  /// Текущий режим: true = редактирование, false = просмотр
  bool isEditMode;

  /// Путь к файлу README.md проекта
  QString readmeFilePath;

private slots:
  /// Переключение между режимами просмотра и редактирования
  void toggleEditMode();
};

#endif // UCREATEPROJECTWIZARDWIDGET_H
