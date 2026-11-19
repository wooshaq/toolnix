#include "common/common_pch.h"

// WsQ: modern, condensed layout of the multiplexer tab ("wariant C2"):
//
//   ┌ output card: file title + destination file (wide) ─────────────┐
//   ├ tabs: [ tracks │ source files + track properties ] / output / … ┤
//   └ attachments shelf (thumbnails, folder, "+", "+ newest") │ mux ─┘

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QSplitter>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include "common/qt.h"
#include "common/strings/formatting.h"
#include "mkvtoolnix-gui/main_window/main_window.h"
#include "mkvtoolnix-gui/merge/attachment_model.h"
#include "mkvtoolnix-gui/merge/source_file.h"
#include "mkvtoolnix-gui/merge/track.h"
#include "mkvtoolnix-gui/merge/tab.h"
#include "mkvtoolnix-gui/merge/tab_p.h"
#include "mkvtoolnix-gui/forms/merge/tab.h"
#include "mkvtoolnix-gui/util/file_dialog.h"
#include "mkvtoolnix-gui/util/files_drag_drop_widget.h"
#include "mkvtoolnix-gui/util/settings.h"

namespace mtx::gui::Merge {

using namespace mtx::gui;

namespace {

auto const s_thumbSize       = QSize{64, 92};
auto const s_newestThumbSize = QSize{52, 76};

QString
settingsKeyAttachmentsFolder() {
  return u"wsq/attachmentsFolder"_s;
}

bool
isDarkPalette(QWidget const &widget) {
  return widget.palette().color(QPalette::Window).lightness() < 128;
}

QString
humanAge(QDateTime const &modified) {
  auto secs = modified.secsTo(QDateTime::currentDateTime());

  if (secs < 60)
    return QY("just now");
  if (secs < 3600)
    return QY("%1 min ago").arg(secs / 60);
  if (secs < 86400)
    return QY("%1 h ago").arg(secs / 3600);
  if (secs < 2 * 86400)
    return QY("yesterday");
  return QY("%1 days ago").arg(secs / 86400);
}

QPixmap
placeholderThumbnail(QString const &text,
                     QSize const &size,
                     QColor const &background,
                     QColor const &foreground,
                     qreal dpr,
                     bool serif) {
  QPixmap pixmap{size * dpr};
  pixmap.setDevicePixelRatio(dpr);
  pixmap.fill(Qt::transparent);

  QPainter painter{&pixmap};
  painter.setRenderHint(QPainter::Antialiasing);
  painter.setPen(Qt::NoPen);
  painter.setBrush(background);
  painter.drawRoundedRect(QRectF{QPointF{0, 0}, QSizeF{size}}, 6, 6);

  auto font = painter.font();
  if (serif)
    font.setFamily(u"Georgia"_s);
  font.setBold(true);
  font.setPixelSize(serif ? size.width() * 0.4 : size.width() * 0.22);
  painter.setFont(font);
  painter.setPen(foreground);
  painter.drawText(QRectF{QPointF{0, 0}, QSizeF{size}}, Qt::AlignCenter, text);

  return pixmap;
}

} // anonymous namespace

QString
Tab::wsqAttachmentsFolder()
  const {
  return Util::Settings::registry()->value(settingsKeyAttachmentsFolder()).toString();
}

void
Tab::wsqSetAttachmentsFolder(QString const &folder) {
  auto &p = *p_func();

  Util::Settings::registry()->setValue(settingsKeyAttachmentsFolder(), folder);

  if (!p.wsqWatcher->directories().isEmpty())
    p.wsqWatcher->removePaths(p.wsqWatcher->directories());
  if (!folder.isEmpty() && QDir{folder}.exists())
    p.wsqWatcher->addPath(folder);

  wsqScheduleShelfRefresh();
}

QPixmap
Tab::wsqThumbnailFor(QString const &fileName,
                     QString const &mimeType,
                     QSize const &size) {
  auto &p   = *p_func();
  auto dpr  = devicePixelRatioF();
  auto dark = isDarkPalette(*this);
  auto info = QFileInfo{fileName};
  auto key  = u"%1|%2|%3x%4"_s.arg(info.absoluteFilePath()).arg(info.lastModified().toMSecsSinceEpoch()).arg(size.width()).arg(size.height());

  if (p.wsqThumbCache.contains(key))
    return p.wsqThumbCache.value(key);

  QPixmap result;

  if (mimeType.startsWith(u"image/"_s) || QImageReader::imageFormat(fileName).size()) {
    QImageReader reader{fileName};
    reader.setAutoTransform(true);

    auto sourceSize = reader.size();
    auto target     = size * dpr;

    if (sourceSize.isValid() && !sourceSize.isEmpty())
      reader.setScaledSize(sourceSize.scaled(target, Qt::KeepAspectRatioByExpanding));

    auto image = reader.read();
    if (!image.isNull()) {
      // crop to the poster frame, centered
      auto x = std::max(0, (image.width()  - target.width())  / 2);
      auto y = std::max(0, (image.height() - target.height()) / 2);
      image  = image.copy(x, y, std::min(image.width(), target.width()), std::min(image.height(), target.height()));

      QPixmap pixmap{target};
      pixmap.setDevicePixelRatio(dpr);
      pixmap.fill(Qt::transparent);

      QPainter painter{&pixmap};
      painter.setRenderHint(QPainter::Antialiasing);
      painter.setRenderHint(QPainter::SmoothPixmapTransform);
      QPainterPath clip;
      clip.addRoundedRect(QRectF{QPointF{0, 0}, QSizeF{size}}, 6, 6);
      painter.setClipPath(clip);
      painter.drawImage(QRectF{QPointF{0, 0}, QSizeF{size}}, image);

      result = pixmap;
    }
  }

  if (result.isNull()) {
    auto bg     = dark ? QColor{u"#232836"_s} : QColor{u"#e3e7ef"_s};
    auto fg     = dark ? QColor{u"#d3d8e0"_s} : QColor{u"#3a4050"_s};
    auto suffix = info.suffix().toLower();
    auto isFont = mimeType.startsWith(u"font/"_s) || mimeType.contains(u"font"_s) || QStringList{u"ttf"_s, u"otf"_s, u"ttc"_s, u"woff"_s, u"woff2"_s}.contains(suffix);

    result = isFont ? placeholderThumbnail(u"Aa"_s, size, bg, fg, dpr, true)
           :          placeholderThumbnail(suffix.isEmpty() ? u"?"_s : suffix.toUpper(), size, bg, fg, dpr, false);
  }

  p.wsqThumbCache.insert(key, result);
  return result;
}

void
Tab::wsqApplyStyleSheet() {
  auto dark = isDarkPalette(*this);

  auto card    = dark ? u"#181b22"_s : u"#f4f6f9"_s;
  auto cardBrd = dark ? u"#262b36"_s : u"#d9dee7"_s;
  auto shelf   = dark ? u"#15181e"_s : u"#eef1f5"_s;
  auto tile    = dark ? u"#1b1e26"_s : u"#ffffff"_s;
  auto field   = dark ? u"#111318"_s : u"#ffffff"_s;
  auto fieldB  = dark ? u"#2a3040"_s : u"#c9d0dc"_s;
  auto text    = dark ? u"#e3e7ee"_s : u"#1d2230"_s;
  auto muted   = dark ? u"#9aa3b2"_s : u"#5d6575"_s;
  auto button  = dark ? u"#1d212b"_s : u"#ffffff"_s;
  auto dashed  = dark ? u"#34405a"_s : u"#a9b4c8"_s;
  auto newest  = dark ? u"#16213a"_s : u"#e6efff"_s;
  auto accent  = u"#4c8dff"_s;
  auto accentH = u"#5e9aff"_s;
  auto accentP = u"#3a78e6"_s;

  auto css = QString{
    "QFrame#wsqOutputCard, QFrame#wsqShelf, QFrame#wsqMuxCard {"
    "  background: %1; border: 1px solid %2; border-radius: 12px; }"
    "QFrame#wsqShelf { background: %3; }"
    "QFrame#wsqMuxCard { background: %3; }"
    "QLabel#wsqSectionTitle { color: %8; font-weight: 600; letter-spacing: 1px; }"
    "QLabel#wsqFieldLabel, QLabel#wsqMuted { color: %8; }"
    "QFrame#wsqOutputCard QLineEdit { background: %5; border: 1px solid %6; border-radius: 8px;"
    "  padding: 0 10px; min-height: 36px; font-size: 14px; color: %7; }"
    "QFrame#wsqOutputCard QLineEdit:focus { border-color: %13; }"
    "QFrame#wsqOutputCard QPushButton, QFrame#wsqShelf QPushButton#wsqSmallButton {"
    "  background: %9; border: 1px solid %6; border-radius: 7px; padding: 4px 10px; color: %7; }"
    "QFrame#wsqOutputCard QPushButton:hover, QFrame#wsqShelf QPushButton#wsqSmallButton:hover { border-color: %13; }"
    "QFrame#wsqOutputCard QPushButton#browseOutput, QFrame#wsqOutputCard QPushButton#outputRecentlyUsed {"
    "  min-width: 36px; max-width: 36px; min-height: 36px; padding: 0; }"
    "QPushButton#wsqFolderChip { background: %5; border: 1px solid %6; border-radius: 7px; padding: 3px 10px;"
    "  color: %7; font-family: 'Cascadia Mono', Consolas, monospace; }"
    "QPushButton#wsqFolderChip:hover { border-color: %13; }"
    "QPushButton#wsqLinkButton { background: transparent; border: none; color: #7daeff; padding: 3px 6px; }"
    "QPushButton#wsqLinkButton:hover { text-decoration: underline; }"
    "QFrame#wsqTile { background: %4; border: 1px solid %2; border-radius: 10px; }"
    "QFrame#wsqTile:hover { border-color: %13; }"
    "QLabel#wsqTileName { font-weight: 600; color: %7; }"
    "QLabel#wsqTileOriginal { color: %7; }"
    "QToolButton#wsqTileRemove { background: transparent; border: none; color: %8; font-size: 14px; padding: 0 4px; }"
    "QToolButton#wsqTileRemove:hover { color: #ff6b6b; }"
    "QToolButton#wsqAddTile { background: transparent; border: 1.5px dashed %10; border-radius: 10px; color: %8; padding: 8px; }"
    "QToolButton#wsqAddTile:hover { border-color: %13; color: %7; }"
    "QToolButton#wsqNewestTile { background: %11; border: 1px solid %13; border-radius: 10px; color: %7; padding: 8px; text-align: left; }"
    "QToolButton#wsqNewestTile:hover { background: %12; }"
    "QToolButton#wsqNewestTile:disabled { background: transparent; border: 1px dashed %10; color: %8; }"
    "QToolButton#addFiles { background: transparent; border: 1.5px dashed %10; border-radius: 9px; color: %8; padding: 6px 10px; }"
    "QToolButton#addFiles:hover { border-color: %13; color: %7; }"
    "QToolButton#addFiles[popupMode=\"1\"] { padding-right: 26px; }"
    "QToolButton#addFiles::menu-button { background: transparent; border: none; border-left: 1px dashed %10; width: 20px; }"
    "QToolButton#startMuxing { background: %13; color: white; border: none; border-radius: 11px;"
    "  font-size: 15px; font-weight: 600; padding: 12px 18px; min-height: 28px; }"
    "QToolButton#startMuxing:hover { background: %14; }"
    "QToolButton#startMuxing:pressed { background: %15; }"
    "QToolButton#startMuxing:disabled { background: %2; color: %8; }"
    "QToolButton#startMuxing[popupMode=\"1\"] { padding-right: 40px; }"
    "QToolButton#startMuxing::menu-button { border-left: 1px solid rgba(0,0,0,60); width: 34px;"
    "  border-top-right-radius: 11px; border-bottom-right-radius: 11px; }"
    "QToolButton#startMuxing::menu-button:hover { background: %15; }"
    "QTreeView#tracks::item { padding: 4px 2px; }"
    "QTreeView#files::item { padding: 3px 2px; }"
  }.arg(card, cardBrd, shelf, tile, field, fieldB, text, muted, button, dashed, newest)
   .arg(dark ? u"#1b2a45"_s : u"#d6e5ff"_s, accent, accentH, accentP);

  setStyleSheet(css);
}

void
Tab::setupWsQLayout() {
  auto &p = *p_func();

  p.wsqLayout = true;

  auto outerLayout = qobject_cast<QVBoxLayout *>(layout());
  Q_ASSERT(!!outerLayout);

  // ── 1. Output card: title + destination, wide ───────────────────────────────

  auto outputCard   = new QFrame{this};
  outputCard->setObjectName(u"wsqOutputCard"_s);
  auto outputLayout = new QGridLayout{outputCard};
  outputLayout->setContentsMargins(16, 12, 16, 14);
  outputLayout->setHorizontalSpacing(6);
  outputLayout->setVerticalSpacing(5);

  p.wsqOutputTitle = new QLabel{outputCard};
  p.wsqOutputTitle->setObjectName(u"wsqSectionTitle"_s);

  p.wsqTitleFromSource = new QPushButton{outputCard};
  p.wsqClearTitle      = new QPushButton{outputCard};

  auto headerLayout = new QHBoxLayout;
  headerLayout->setSpacing(6);
  headerLayout->addWidget(p.wsqOutputTitle);
  headerLayout->addStretch(1);
  headerLayout->addWidget(p.wsqTitleFromSource);
  headerLayout->addWidget(p.wsqClearTitle);

  p.wsqTitleLabel = new QLabel{outputCard};
  p.wsqTitleLabel->setObjectName(u"wsqFieldLabel"_s);
  p.wsqTitleLabel->setBuddy(p.ui->title);

  p.wsqDestinationLabel = new QLabel{outputCard};
  p.wsqDestinationLabel->setObjectName(u"wsqFieldLabel"_s);
  p.wsqDestinationLabel->setBuddy(p.ui->output);

  // take the controls out of the "Output" tab / the old "Destination file" box
  p.ui->titleLael->hide();
  p.ui->outputLabel->hide();
  p.ui->gbOutputFile->hide();

  auto destinationLayout = new QHBoxLayout;
  destinationLayout->setSpacing(6);
  destinationLayout->addWidget(p.ui->output, 1);
  destinationLayout->addWidget(p.ui->browseOutput);
  destinationLayout->addWidget(p.ui->outputRecentlyUsed);

  p.ui->title->setParent(outputCard);
  p.ui->output->setParent(outputCard);
  p.ui->browseOutput->setParent(outputCard);
  p.ui->outputRecentlyUsed->setParent(outputCard);
  p.ui->title->show();
  p.ui->output->show();
  p.ui->browseOutput->show();
  p.ui->outputRecentlyUsed->show();

  outputLayout->addLayout(headerLayout,         0, 0);
  outputLayout->addWidget(p.wsqTitleLabel,       1, 0);
  outputLayout->addWidget(p.ui->title,           2, 0);
  outputLayout->addItem(new QSpacerItem{0, 4},   3, 0);
  outputLayout->addWidget(p.wsqDestinationLabel, 4, 0);
  outputLayout->addLayout(destinationLayout,     5, 0);

  outerLayout->insertWidget(0, outputCard);

  connect(p.wsqTitleFromSource, &QPushButton::clicked, this, [this]() {
    auto &p = *p_func();
    if (!p.config.m_files.isEmpty())
      p.ui->title->setText(QFileInfo{p.config.m_files.first()->m_fileName}.completeBaseName());
  });
  connect(p.wsqClearTitle, &QPushButton::clicked, p.ui->title, &QLineEdit::clear);

  // ── 2. Input tab: tracks in the middle, source files + properties on the right ──

  auto inputSplitter = p.ui->mergeInputSplitter;
  auto rightSplitter = new QSplitter{Qt::Vertical, inputSplitter};
  rightSplitter->setObjectName(u"wsqMergeRightSplitter"_s);
  rightSplitter->setChildrenCollapsible(false);

  p.ui->layoutWidget1->setParent(nullptr);  // tracks
  p.ui->layoutWidget ->setParent(nullptr);  // source files

  inputSplitter->insertWidget(0, p.ui->layoutWidget1);
  rightSplitter->addWidget(p.ui->layoutWidget);
  rightSplitter->addWidget(p.ui->wProperties);
  rightSplitter->addWidget(p.ui->twProperties);
  inputSplitter->insertWidget(1, rightSplitter);

  // the old files/tracks splitter is empty now
  p.ui->mergeFilesTracksSplitter->hide();
  p.ui->mergeFilesTracksSplitter->deleteLater();
  p.ui->mergeFilesTracksSplitter = nullptr;

  inputSplitter->setObjectName(u"wsqMergeInputSplitter"_s);
  inputSplitter->setStretchFactor(0, 3);
  inputSplitter->setStretchFactor(1, 2);
  rightSplitter->setStretchFactor(0, 0);
  rightSplitter->setStretchFactor(1, 1);
  rightSplitter->setStretchFactor(2, 1);

  auto &cfg = Util::Settings::get();
  if (!cfg.m_splitterSizes.contains(inputSplitter->objectName()))
    cfg.m_splitterSizes[inputSplitter->objectName()] = { 640, 420 };
  if (!cfg.m_splitterSizes.contains(rightSplitter->objectName()))
    cfg.m_splitterSizes[rightSplitter->objectName()] = { 150, 500, 500 };
  cfg.handleSplitterSizes(inputSplitter);
  cfg.handleSplitterSizes(rightSplitter);

  // "Add source files" moves next to the source file list
  auto filesLayout = qobject_cast<QVBoxLayout *>(p.ui->layoutWidget->layout());
  if (filesLayout) {
    auto filesHeader = new QHBoxLayout;
    filesHeader->setSpacing(6);
    filesLayout->removeWidget(p.ui->filesLabel);
    filesHeader->addWidget(p.ui->filesLabel);
    filesHeader->addStretch(1);
    p.ui->addFiles->setParent(p.ui->layoutWidget);
    p.ui->addFiles->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    filesHeader->addWidget(p.ui->addFiles);
    filesLayout->insertLayout(0, filesHeader);
  }

  // ── 3. Bottom row: attachments shelf │ mux button ───────────────────────────

  // dismantle the old button row (add files / start / add to job queue)
  if (auto oldRow = p.ui->horizontalLayout) {
    // only the layout items are deleted; the buttons themselves are re-used or hidden below
    while (auto item = oldRow->takeAt(0))
      delete item;
    outerLayout->removeItem(oldRow);
    delete oldRow;
    p.ui->horizontalLayout = nullptr;
  }
  p.ui->addToJobQueue->hide();  // still available from the "Multiplexer" menu

  auto bottomRow = new QHBoxLayout;
  bottomRow->setSpacing(12);

  // attachments shelf (accepts dropped files)
  auto shelf = new Util::FilesDragDropWidget{this};
  shelf->setObjectName(u"wsqShelfOuter"_s);
  auto shelfOuterLayout = new QVBoxLayout{shelf};
  shelfOuterLayout->setContentsMargins(0, 0, 0, 0);

  auto shelfFrame  = new QFrame{shelf};
  shelfFrame->setObjectName(u"wsqShelf"_s);
  shelfOuterLayout->addWidget(shelfFrame);

  auto shelfLayout = new QVBoxLayout{shelfFrame};
  shelfLayout->setContentsMargins(12, 10, 12, 12);
  shelfLayout->setSpacing(8);

  auto shelfHeader = new QHBoxLayout;
  shelfHeader->setSpacing(8);

  p.wsqShelfTitle      = new QLabel{shelfFrame};
  p.wsqShelfTitle->setObjectName(u"wsqSectionTitle"_s);
  p.wsqFolderLabel     = new QLabel{shelfFrame};
  p.wsqFolderLabel->setObjectName(u"wsqMuted"_s);
  p.wsqFolderChip      = new QPushButton{shelfFrame};
  p.wsqFolderChip->setObjectName(u"wsqFolderChip"_s);
  p.wsqFolderChip->setCursor(Qt::PointingHandCursor);
  p.wsqChangeFolder    = new QPushButton{shelfFrame};
  p.wsqChangeFolder->setObjectName(u"wsqLinkButton"_s);
  p.wsqChangeFolder->setCursor(Qt::PointingHandCursor);
  p.wsqShowAttachments = new QPushButton{shelfFrame};
  p.wsqShowAttachments->setObjectName(u"wsqLinkButton"_s);
  p.wsqShowAttachments->setCursor(Qt::PointingHandCursor);

  shelfHeader->addWidget(p.wsqShelfTitle);
  shelfHeader->addSpacing(8);
  shelfHeader->addWidget(p.wsqFolderLabel);
  shelfHeader->addWidget(p.wsqFolderChip);
  shelfHeader->addStretch(1);
  shelfHeader->addWidget(p.wsqShowAttachments);
  shelfHeader->addWidget(p.wsqChangeFolder);
  shelfLayout->addLayout(shelfHeader);

  auto tilesScroll = new QScrollArea{shelfFrame};
  tilesScroll->setFrameShape(QFrame::NoFrame);
  tilesScroll->setWidgetResizable(true);
  tilesScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
  tilesScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  tilesScroll->setStyleSheet(u"QScrollArea { background: transparent; } QScrollArea > QWidget > QWidget { background: transparent; }"_s);

  p.wsqTilesContainer = new QWidget{tilesScroll};
  p.wsqTilesLayout    = new QHBoxLayout{p.wsqTilesContainer};
  p.wsqTilesLayout->setContentsMargins(0, 0, 0, 0);
  p.wsqTilesLayout->setSpacing(10);
  tilesScroll->setWidget(p.wsqTilesContainer);
  tilesScroll->setFixedHeight(126 + tilesScroll->horizontalScrollBar()->sizeHint().height());
  shelfLayout->addWidget(tilesScroll);

  // the two permanent "add" tiles
  p.wsqAddTile = new QToolButton{p.wsqTilesContainer};
  p.wsqAddTile->setObjectName(u"wsqAddTile"_s);
  p.wsqAddTile->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
  p.wsqAddTile->setIcon(QIcon::fromTheme(u"list-add"_s));
  p.wsqAddTile->setIconSize({26, 26});
  p.wsqAddTile->setFixedSize(120, 122);
  p.wsqAddTile->setCursor(Qt::PointingHandCursor);

  p.wsqNewestTile = new QToolButton{p.wsqTilesContainer};
  p.wsqNewestTile->setObjectName(u"wsqNewestTile"_s);
  p.wsqNewestTile->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  p.wsqNewestTile->setIconSize(s_newestThumbSize);
  p.wsqNewestTile->setFixedSize(250, 122);
  p.wsqNewestTile->setCursor(Qt::PointingHandCursor);

  // mux card
  auto muxCard = new QFrame{this};
  muxCard->setObjectName(u"wsqMuxCard"_s);
  muxCard->setMinimumWidth(280);
  muxCard->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
  auto muxLayout = new QVBoxLayout{muxCard};
  muxLayout->setContentsMargins(16, 16, 16, 16);
  muxLayout->setSpacing(10);
  muxLayout->addStretch(1);

  p.ui->startMuxing->setParent(muxCard);
  p.ui->startMuxing->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  p.ui->startMuxing->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  p.ui->startMuxing->setIconSize({18, 18});
  p.ui->startMuxing->show();
  muxLayout->addWidget(p.ui->startMuxing);

  p.wsqMuxInfo = new QLabel{muxCard};
  p.wsqMuxInfo->setObjectName(u"wsqMuted"_s);
  p.wsqMuxInfo->setAlignment(Qt::AlignCenter);
  muxLayout->addWidget(p.wsqMuxInfo);
  muxLayout->addStretch(1);

  bottomRow->addWidget(shelf, 1);
  bottomRow->addWidget(muxCard, 0);
  outerLayout->addLayout(bottomRow);

  outerLayout->setSpacing(10);

  // ── signals ─────────────────────────────────────────────────────────────────

  p.wsqShelfTimer = new QTimer{this};
  p.wsqShelfTimer->setSingleShot(true);
  p.wsqShelfTimer->setInterval(0);
  connect(p.wsqShelfTimer, &QTimer::timeout, this, &Tab::wsqRefreshShelf);

  p.wsqWatcher = new QFileSystemWatcher{this};
  connect(p.wsqWatcher, &QFileSystemWatcher::directoryChanged, this, [this]() { wsqScheduleShelfRefresh(); });

  connect(p.attachmentsModel, &QStandardItemModel::rowsInserted, this, [this]() { wsqScheduleShelfRefresh(); });
  connect(p.attachmentsModel, &QStandardItemModel::rowsRemoved,  this, [this]() { wsqScheduleShelfRefresh(); });
  connect(p.attachmentsModel, &QStandardItemModel::dataChanged, this, [this]() { wsqScheduleShelfRefresh(); });
  connect(p.attachmentsModel, &QStandardItemModel::modelReset,  this, [this]() { wsqScheduleShelfRefresh(); });
  connect(p.filesModel,       &QStandardItemModel::rowsInserted, this, [this]() { wsqScheduleShelfRefresh(); });
  connect(p.filesModel,       &QStandardItemModel::rowsRemoved,  this, [this]() { wsqScheduleShelfRefresh(); });
  connect(p.tracksModel,      &QStandardItemModel::itemChanged,  this, [this]() { wsqScheduleShelfRefresh(); });

  connect(shelf, &Util::FilesDragDropWidget::filesDropped, this, &Tab::addAttachments);

  connect(p.wsqAddTile, &QToolButton::clicked, this, [this]() {
    auto folder    = wsqAttachmentsFolder();
    auto startDir  = !folder.isEmpty() && QDir{folder}.exists() ? folder : Util::Settings::get().lastOpenDirPath();
    auto fileNames = Util::getOpenFileNames(this, QY("Add attachments"), startDir, QY("All files") + u" (*)"_s);
    if (!fileNames.isEmpty())
      addAttachments(fileNames);
  });

  connect(p.wsqNewestTile, &QToolButton::clicked, this, [this]() {
    auto &p = *p_func();
    if (!p.wsqNewestFile.isEmpty() && QFileInfo::exists(p.wsqNewestFile))
      addAttachments({ p.wsqNewestFile });
  });

  connect(p.wsqFolderChip, &QPushButton::clicked, this, [this]() {
    auto folder = wsqAttachmentsFolder();
    if (folder.isEmpty() || !QDir{folder}.exists())
      wsqChooseAttachmentsFolder();
    else
      QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
  });

  connect(p.wsqChangeFolder,    &QPushButton::clicked, this, &Tab::wsqChooseAttachmentsFolder);
  connect(p.wsqShowAttachments, &QPushButton::clicked, this, [this]() {
    auto &p = *p_func();
    p.ui->tabs->setCurrentWidget(p.ui->attachmentsTab);
  });

  connect(MainWindow::get(), &MainWindow::preferencesChanged, this, [this]() {
    p_func()->wsqThumbCache.clear();
    wsqApplyStyleSheet();
    wsqScheduleShelfRefresh();
  });

  wsqApplyStyleSheet();
  wsqRetranslateUi();

  auto folder = wsqAttachmentsFolder();
  if (!folder.isEmpty() && QDir{folder}.exists())
    p.wsqWatcher->addPath(folder);

  wsqScheduleShelfRefresh();
}

void
Tab::wsqRetranslateUi() {
  auto &p = *p_func();

  if (!p.wsqLayout)
    return;

  p.wsqOutputTitle->setText(QY("DESTINATION FILE"));
  p.wsqTitleFromSource->setText(QY("Title = source name"));
  p.wsqTitleFromSource->setToolTip(QY("Uses the name of the first source file (without extension) as the file title."));
  p.wsqClearTitle->setText(QY("Clear"));
  p.wsqTitleLabel->setText(QY("File title"));
  p.wsqDestinationLabel->setText(QY("Destination file"));
  p.wsqFolderLabel->setText(QY("Folder:"));
  p.wsqChangeFolder->setText(QY("Change folder…"));
  p.wsqShowAttachments->setText(QY("Details…"));
  p.wsqShowAttachments->setToolTip(QY("Edit names, descriptions and MIME types on the \"Attachments\" tab."));
  p.wsqAddTile->setText(QY("From folder…"));

  wsqScheduleShelfRefresh();
}

void
Tab::wsqChooseAttachmentsFolder() {
  auto current = wsqAttachmentsFolder();
  auto folder  = Util::getExistingDirectory(this, QY("Select the attachments folder"), current.isEmpty() ? Util::Settings::get().lastOpenDirPath() : current);

  if (!folder.isEmpty())
    wsqSetAttachmentsFolder(QDir::toNativeSeparators(folder));
}

void
Tab::wsqScheduleShelfRefresh() {
  auto &p = *p_func();

  if (p.wsqShelfTimer)
    p.wsqShelfTimer->start();
}

void
Tab::wsqRefreshShelf() {
  auto &p = *p_func();

  if (!p.wsqLayout)
    return;

  auto dark        = isDarkPalette(*this);
  auto attachments = p.attachmentsModel->attachments();

  // header
  p.wsqShelfTitle->setText(QY("ATTACHMENTS (%1)").arg(attachments.size()));

  auto folder       = wsqAttachmentsFolder();
  auto folderExists = !folder.isEmpty() && QDir{folder}.exists();
  p.wsqFolderChip->setText(folderExists ? QDir::toNativeSeparators(folder) : QY("choose…"));
  p.wsqFolderChip->setToolTip(folderExists ? QY("Open the folder in Explorer") : QY("Select the attachments folder"));

  // remove old attachment tiles (keep the two permanent tiles)
  for (auto tile : p.wsqTiles)
    tile->deleteLater();
  p.wsqTiles.clear();

  while (p.wsqTilesLayout->count())
    delete p.wsqTilesLayout->takeAt(0);

  QSet<QString> attachedPaths;

  for (auto const &attachment : attachments) {
    auto info = QFileInfo{attachment->m_fileName};
    attachedPaths << QDir::cleanPath(info.absoluteFilePath()).toLower();

    auto tile = new QFrame{p.wsqTilesContainer};
    tile->setObjectName(u"wsqTile"_s);
    tile->setFixedSize(250, 122);
    tile->setCursor(Qt::PointingHandCursor);
    tile->setToolTip(QDir::toNativeSeparators(attachment->m_fileName));

    auto tileLayout = new QHBoxLayout{tile};
    tileLayout->setContentsMargins(8, 8, 4, 8);
    tileLayout->setSpacing(10);

    auto thumb = new QLabel{tile};
    thumb->setFixedSize(s_thumbSize);
    thumb->setPixmap(wsqThumbnailFor(attachment->m_fileName, attachment->m_MIMEType, s_thumbSize));
    tileLayout->addWidget(thumb, 0, Qt::AlignTop);

    auto textLayout = new QVBoxLayout;
    textLayout->setSpacing(2);

    auto nameRow = new QHBoxLayout;
    nameRow->setSpacing(2);
    auto name = new QLabel{tile};
    name->setObjectName(u"wsqTileName"_s);
    name->setText(name->fontMetrics().elidedText(attachment->m_name, Qt::ElideMiddle, 128));
    nameRow->addWidget(name, 1);

    auto remove = new QToolButton{tile};
    remove->setObjectName(u"wsqTileRemove"_s);
    remove->setText(u"✕"_s);
    remove->setToolTip(QY("Remove this attachment"));
    remove->setCursor(Qt::PointingHandCursor);
    nameRow->addWidget(remove, 0, Qt::AlignTop);
    textLayout->addLayout(nameRow);

    auto originalLabel = new QLabel{QY("original:"), tile};
    originalLabel->setObjectName(u"wsqMuted"_s);
    textLayout->addWidget(originalLabel);

    auto original = new QLabel{tile};
    original->setObjectName(u"wsqTileOriginal"_s);
    original->setWordWrap(true);
    original->setText(info.fileName());
    original->setMaximumHeight(original->fontMetrics().lineSpacing() * 2 + 2);
    textLayout->addWidget(original);

    textLayout->addStretch(1);

    auto meta = new QLabel{tile};
    meta->setObjectName(u"wsqMuted"_s);
    meta->setText(u"%1 · %2"_s.arg(attachment->m_MIMEType.isEmpty() ? u"?"_s : attachment->m_MIMEType).arg(Q(mtx::string::format_file_size(info.size()))));
    textLayout->addWidget(meta);

    tileLayout->addLayout(textLayout, 1);

    auto attachmentPtr = attachment.get();

    connect(remove, &QToolButton::clicked, this, [this, attachmentPtr]() {
      selectAttachments({ attachmentPtr });
      onRemoveAttachments();
    });

    // clicking a tile opens it on the "Attachments" tab for editing
    tile->installEventFilter(this);
    tile->setProperty("wsqAttachment", QVariant::fromValue(reinterpret_cast<quintptr>(attachmentPtr)));

    p.wsqTilesLayout->addWidget(tile);
    p.wsqTiles << tile;
  }

  p.wsqTilesLayout->addWidget(p.wsqAddTile);

  // newest file in the attachments folder that isn't attached yet
  p.wsqNewestFile.clear();

  if (folderExists) {
    auto entries = QDir{folder}.entryInfoList(QDir::Files | QDir::Readable | QDir::NoDotAndDotDot, QDir::Time);
    for (auto const &entry : entries) {
      if (attachedPaths.contains(QDir::cleanPath(entry.absoluteFilePath()).toLower()))
        continue;
      p.wsqNewestFile = entry.absoluteFilePath();

      p.wsqNewestTile->setIcon(QIcon{wsqThumbnailFor(p.wsqNewestFile, {}, s_newestThumbSize)});
      p.wsqNewestTile->setText(u"%1\n%2\n%3 · %4"_s
                               .arg(QY("+ Newest from folder"))
                               .arg(p.wsqNewestTile->fontMetrics().elidedText(entry.fileName(), Qt::ElideMiddle, 150))
                               .arg(humanAge(entry.lastModified()))
                               .arg(Q(mtx::string::format_file_size(entry.size()))));
      p.wsqNewestTile->setToolTip(QDir::toNativeSeparators(p.wsqNewestFile));
      break;
    }
  }

  p.wsqNewestTile->setEnabled(!p.wsqNewestFile.isEmpty());
  if (p.wsqNewestFile.isEmpty()) {
    p.wsqNewestTile->setIcon({});
    p.wsqNewestTile->setText(folderExists ? QY("+ Newest from folder\n(no new files)") : QY("+ Newest from folder\n(choose a folder first)"));
    p.wsqNewestTile->setToolTip({});
  }

  p.wsqTilesLayout->addWidget(p.wsqNewestTile);
  p.wsqTilesLayout->addStretch(1);

  // mux card summary
  auto numTracks  = 0;
  auto numEnabled = 0;
  for (auto const &file : p.config.m_files)
    for (auto const &track : file->m_tracks) {
      ++numTracks;
      if (track->m_muxThis)
        ++numEnabled;
    }

  p.wsqMuxInfo->setText(p.config.m_files.isEmpty() ? QY("Add source files to begin") : QY("%1 of %2 tracks · %3 attachments").arg(numEnabled).arg(numTracks).arg(attachments.size()));

  Q_UNUSED(dark);
}

bool
Tab::wsqHandleTileEvent(QObject *watched,
                        QEvent *event) {
  auto &p = *p_func();

  if (!p.wsqLayout || (event->type() != QEvent::MouseButtonPress))
    return false;

  auto tile = qobject_cast<QFrame *>(watched);
  if (!tile || !p.wsqTiles.contains(tile))
    return false;

  auto attachmentPtr = reinterpret_cast<Attachment *>(tile->property("wsqAttachment").value<quintptr>());

  for (auto const &attachment : p.attachmentsModel->attachments())
    if (attachment.get() == attachmentPtr) {
      p.ui->tabs->setCurrentWidget(p.ui->attachmentsTab);
      selectAttachments({ attachmentPtr });
      return true;
    }

  return false;
}

}
