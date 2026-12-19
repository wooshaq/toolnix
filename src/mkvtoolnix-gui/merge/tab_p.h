#pragma once

#include "common/common_pch.h"

#include "mkvtoolnix-gui/merge/attached_file_model.h"
#include "mkvtoolnix-gui/merge/attachment_model.h"
#include "mkvtoolnix-gui/merge/mux_config.h"
#include "mkvtoolnix-gui/merge/source_file_model.h"
#include "mkvtoolnix-gui/merge/track_model.h"

#include <QHash>
#include <QSet>
#include <QPixmap>

class QComboBox;
class QFileSystemWatcher;
class QFrame;
class QHBoxLayout;
class QLabel;
class QMenu;
class QPushButton;
class QSplitter;
class QTimer;
class QToolButton;

namespace mtx::gui::Merge {

class Tab;

namespace Ui {
class Tab;
}

class TabPrivate {
  friend class Tab;

  // non-UI stuff:
  MuxConfig config;

  // UI stuff:
  std::unique_ptr<Ui::Tab> ui;

  // "Input" tab:
  SourceFileModel *filesModel{};
  TrackModel *tracksModel{};

  QList<QWidget *> audioControls, videoControls, subtitleControls, chapterControls, typeIndependentControls, allInputControls, splitControls, notIfAppendingControls;
  QList<QComboBox *> comboBoxControls;
  bool currentlySettingInputControlValues{};

  QAction *addFilesAction{}, *appendFilesAction{}, *addAdditionalPartsAction{}, *addFilesAction2{}, *appendFilesAction2{}, *addAdditionalPartsAction2{};
  QAction *removeFilesAction{}, *removeAllFilesAction{}, *setDestinationFileNameAction{}, *selectAllTracksAction{}, *enableAllTracksAction{}, *disableAllTracksAction{}, *enableAllTracksSameSourceAction{}, *disableAllTracksSameSourceAction{};
  QAction *selectAllVideoTracksAction{}, *selectAllAudioTracksAction{}, *selectAllSubtitlesTracksAction{}, *openFilesInMediaInfoAction{}, *openTracksInMediaInfoAction{}, *selectTracksFromFilesAction{};
  QAction *enableAllAttachedFilesAction{}, *disableAllAttachedFilesAction{}, *enableSelectedAttachedFilesAction{}, *disableSelectedAttachedFilesAction{};
  QAction *startMuxingLeaveAsIs{}, *startMuxingCreateNewSettings{}, *startMuxingCloseSettings{}, *startMuxingRemoveInputFiles{};
  QAction *addToJobQueueLeaveAsIs{}, *addToJobQueueCreateNewSettings{}, *addToJobQueueCloseSettings{}, *addToJobQueueRemoveInputFiles{};
  QMenu *filesMenu{}, *tracksMenu{}, *attachedFilesMenu{}, *attachmentsMenu{}, *selectTracksOfTypeMenu{}, *addFilesMenu{}, *startMuxingMenu{}, *addToJobQueueMenu{};

  // "Attachments" tab:
  AttachedFileModel *attachedFilesModel{};
  AttachmentModel *attachmentsModel{};
  QAction *addAttachmentsAction{}, *removeAttachmentsAction{}, *removeAllAttachmentsAction{}, *selectAllAttachmentsAction{};

  QString savedState, emptyState;

  bool wsqAddedToJobQueue{};
  bool wsqJobActive{};           // WsQ: a job started from this tab is still pending/running – "Start multiplexing" is locked
  uint64_t wsqActiveJobId{};
  bool wsqQueueWatched{};   // WsQ: this tab's settings have been sent to the job queue

  // WsQ: modern layout (output card, attachments shelf, mux card) – see wsq_layout.cpp
  bool wsqLayout{};
  QLabel *wsqOutputTitle{}, *wsqTitleLabel{}, *wsqDestinationLabel{}, *wsqShelfTitle{}, *wsqFolderLabel{}, *wsqMuxInfo{};
  QPushButton *wsqTitleFromSource{}, *wsqClearTitle{}, *wsqFolderChip{}, *wsqChangeFolder{}, *wsqShowAttachments{};
  QWidget *wsqTilesContainer{};
  QHBoxLayout *wsqTilesLayout{};
  QToolButton *wsqAddTile{}, *wsqNewestTile{};
  QList<QFrame *> wsqTiles;
  QString wsqNewestFile;
  QTimer *wsqShelfTimer{};
  QFileSystemWatcher *wsqWatcher{};
  QHash<QString, QPixmap> wsqThumbCache;
  QSplitter *wsqRightSplitter{};
  QLabel *wsqTrackTitle{}, *wsqTrackSelected{}, *wsqLblName{}, *wsqLblLanguage{}, *wsqLblDelay{}, *wsqLblCompression{}, *wsqLblFlags{};
  QPushButton *wsqMoreButton{};
  QList<QPushButton *> wsqFlagButtons;
  bool wsqFullPropertiesUseTabs{};
  QSet<QString> wsqExtracting;
  QPushButton *wsqFolderToggle{}, *wsqSaveTitle{};
  bool wsqMuxInfoLocked{};
  QString wsqLastFolderPrefix, wsqLastDestinationDir;
  QLineEdit *wsqShortName{};          // WsQ: optional shorter title used only for the destination file name
  QLabel *wsqShortNameLabel{};
  QPushButton *wsqSplitTitle{};
  bool wsqTitleWasLong{}, wsqAutoSplit{};   // WsQ: "+" switched on by a title longer than 200 characters
  QHBoxLayout *wsqLanguageRow{};
  QList<QToolButton *> wsqLanguageButtons;
  QPushButton *wsqDeleteChapters{};
  QTimer *wsqDeleteChaptersTimer{};         // WsQ: second click within a few seconds confirms
  bool wsqPropEditRunning{};
  QPushButton *wsqQuickSave{};              // WsQ: covers, track languages/names/flags and title in place + rename, no multiplexing

  debugging_option_c debugTrackModel{"track_model"};

public:
  TabPrivate(QWidget *parent);
  virtual ~TabPrivate() = default;
};

}
