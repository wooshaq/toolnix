#include "common/common_pch.h"

// WsQ: modern, condensed layout of the multiplexer tab ("wariant C2"):
//
//   ┌ output card: file title + destination file (wide) ─────────────┐
//   ├ tabs: [ tracks │ source files + track properties ] / output / … ┤
//   └ attachments shelf (thumbnails, folder, "+", "+ newest") │ mux ─┘

#include <QAbstractItemView>
#include <QApplication>
#include <QButtonGroup>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QProcess>
#include <QHeaderView>
#include <QLineEdit>
#include <QMouseEvent>
#include <QRegularExpression>
#include <QStyledItemDelegate>
#include <QToolTip>
#include <QTreeView>
#include <QHelpEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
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

#include "common/id_info.h"
#include "common/iso639.h"
#include "common/qt.h"
#include "common/strings/formatting.h"
#include "mkvtoolnix-gui/main_window/main_window.h"
#include "mkvtoolnix-gui/merge/attached_file_model.h"
#include "mkvtoolnix-gui/merge/attachment_model.h"
#include "mkvtoolnix-gui/merge/source_file.h"
#include "mkvtoolnix-gui/merge/source_file_model.h"
#include "mkvtoolnix-gui/merge/track_model.h"
#include "mkvtoolnix-gui/util/basic_tree_view.h"
#include "mkvtoolnix-gui/util/language_display_widget.h"
#include "mkvtoolnix-gui/merge/track.h"
#include "mkvtoolnix-gui/merge/tab.h"
#include "mkvtoolnix-gui/merge/tab_p.h"
#include "mkvtoolnix-gui/forms/merge/tab.h"
#include "mkvtoolnix-gui/util/file_dialog.h"
#include "mkvtoolnix-gui/util/file.h"
#include "mkvtoolnix-gui/util/files_drag_drop_widget.h"
#include "mkvtoolnix-gui/util/message_box.h"
#include "mkvtoolnix-gui/util/settings.h"
#include "mkvtoolnix-gui/util/wsq_flags.h"
#include "mkvtoolnix-gui/app.h"

namespace mtx::gui::Merge {

using namespace mtx::gui;

namespace {

auto const s_thumbSize       = QSize{64, 92};    // placeholders
auto const s_thumbMaxSize    = QSize{158, 104};  // covers are shown whole, scaled to fit in here
auto const s_newestThumbSize = QSize{52, 76};
auto const s_newestMaxSize   = QSize{124, 84};

// a title longer than this opens the field for a shorter file name on its own
constexpr auto s_longTitle       = 200;
constexpr auto s_maxFileNameSize = 255;  // NTFS

QString
settingsKeyAttachmentsFolder() {
  return u"wsq/attachmentsFolder"_s;
}

bool
isDarkPalette(QWidget const &) {
  return QApplication::palette().color(QPalette::Window).lightness() < 128;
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


// ── row painters for the track and source file lists (card rows like the "C2" mockup) ──────

QColor
typeColor(TrackType type) {
  switch (type) {
    case TrackType::Video:     return QColor{u"#6ea8ff"_s};
    case TrackType::Audio:     return QColor{u"#5ccb98"_s};
    case TrackType::Subtitles: return QColor{u"#d79bff"_s};
    default:                   return QColor{u"#c3c9d4"_s};
  }
}

struct RowColors {
  QColor row, rowSelected, border, text, muted, chip, chipText, badge, badgeText, accent, toggleOff;
};

RowColors
rowColors(QWidget const &widget) {
  if (isDarkPalette(widget))
    return { QColor{u"#1b1e26"_s}, QColor{u"#1b2a45"_s}, QColor{u"#4c8dff"_s}, QColor{u"#e3e7ee"_s}, QColor{u"#9aa3b2"_s},
             QColor{u"#222734"_s}, QColor{u"#d3d8e0"_s}, QColor{u"#1b2a45"_s}, QColor{u"#9cc0ff"_s}, QColor{u"#4c8dff"_s}, QColor{u"#323849"_s} };

  return { QColor{u"#ffffff"_s}, QColor{u"#e3edff"_s}, QColor{u"#4c8dff"_s}, QColor{u"#1d2230"_s}, QColor{u"#5d6575"_s},
           QColor{u"#e8ecf3"_s}, QColor{u"#2a3040"_s}, QColor{u"#d6e5ff"_s}, QColor{u"#2a5bb8"_s}, QColor{u"#4c8dff"_s}, QColor{u"#c4cbd8"_s} };
}

QString
trackDetail(Track const &track) {
  auto prop = [&track](char const *key) { return track.m_properties.value(Q(key)).toString(); };

  if (track.isVideo()) {
    auto dims = prop("pixel_dimensions");
    auto dur  = track.m_properties.value(u"default_duration"_s).toLongLong();
    auto fps  = dur > 0 ? QString::number(1000000000.0 / dur, 'f', 3).replace(u'.', u',') + u" fps"_s : QString{};
    if (fps.endsWith(u",000 fps"_s))
      fps.replace(u",000 fps"_s, u" fps"_s);
    return QStringList{dims.replace(u'x', u'×'), fps}.filter(QRegularExpression{u"."_s}).join(u" · "_s);
  }

  if (track.isAudio()) {
    auto channels = prop("audio_channels");
    auto freq     = track.m_properties.value(u"audio_sampling_frequency"_s).toUInt();
    auto chText   = channels == u"2"_s ? u"2.0"_s : channels == u"6"_s ? u"5.1"_s : channels == u"8"_s ? u"7.1"_s : channels == u"1"_s ? u"mono"_s : channels;
    auto fText    = freq ? QString::number(freq / 1000.0, 'g', 3).replace(u'.', u',') + u" kHz"_s : QString{};
    return QStringList{chText, fText}.filter(QRegularExpression{u"."_s}).join(u" · "_s);
  }

  if (track.isSubtitles())
    return prop("text_subtitles") == u"true"_s || prop("encoding").size() ? (prop("encoding").isEmpty() ? u"tekst"_s : prop("encoding")) : QString{};

  if (track.isChapters()) {
    auto entries = prop("num_entries");
    return entries.isEmpty() ? QString{} : QY("%1 entries").arg(entries);
  }

  return {};
}

// the row may be wider than the visible area (saved column widths) – never paint past the viewport
QRect
visibleRowRect(QStyleOptionViewItem const &option, QWidget *view) {
  auto rect = option.rect;
  if (auto itemView = qobject_cast<QAbstractItemView *>(view))
    rect.setRight(std::min(rect.right(), itemView->viewport()->width() - 2));
  return rect;
}

class TrackRowDelegate : public QStyledItemDelegate {
public:
  TrackModel *m_model;
  QWidget *m_view;

  TrackRowDelegate(TrackModel *model, QWidget *view) : QStyledItemDelegate{view}, m_model{model}, m_view{view} {}

  QSize sizeHint(QStyleOptionViewItem const &, QModelIndex const &) const override { return {200, 34}; }

  static QRect toggleRect(QRect const &r) { return { r.right() - 10 - 30, r.center().y() - 8, 30, 16 }; }

  void
  paint(QPainter *painter, QStyleOptionViewItem const &option, QModelIndex const &index) const override {
    if (index.column() != 0)
      return;
    auto track = m_model->fromIndex(index.sibling(index.row(), 0));
    if (!track) {
      QStyledItemDelegate::paint(painter, option, index);
      return;
    }

    auto c        = rowColors(*m_view);
    auto selected = option.state & QStyle::State_Selected;
    auto on       = index.sibling(index.row(), 0).data(Qt::CheckStateRole).toInt() == Qt::Checked;
    auto visible  = visibleRowRect(option, m_view);
    auto r        = QRectF{visible}.adjusted(1, 1.5, -1, -1.5);
    auto cy       = r.center().y();

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setOpacity(on ? 1.0 : 0.5);

    painter->setPen(selected ? QPen{c.border, 1} : Qt::NoPen);
    painter->setBrush(selected ? c.rowSelected : c.row);
    painter->drawRoundedRect(r, 7, 7);

    painter->setPen(Qt::NoPen);
    painter->setBrush(typeColor(track->m_type));
    painter->drawRoundedRect(QRectF{r.left() + 8, cy - 9, 3, 18}, 1.5, 1.5);

    auto font  = option.font;
    auto bold  = font;
    bold.setBold(true);
    auto small = font;
    small.setPointSizeF(font.pointSizeF() * 0.88);

    // toggle
    auto tRect = QRectF{toggleRect(visible)};
    painter->setBrush(on ? c.accent : c.toggleOff);
    painter->drawRoundedRect(tRect, 8, 8);
    painter->setBrush(Qt::white);
    painter->drawEllipse(QRectF{on ? tRect.right() - 14 : tRect.left() + 2, tRect.top() + 2, 12, 12});
    auto right = tRect.left() - 10;

    // badges
    QStringList badges;
    if (!track->isChapters() && !track->isGlobalTags() && !track->isTags() && !track->isAttachment()) {
      if (track->m_defaultTrackFlag)     badges << u"DOM"_s;
      if (track->m_forcedTrackFlag == 1) badges << u"WYM"_s;
      if (track->m_originalFlag)         badges << u"ORG"_s;
      if (track->m_commentaryFlag)       badges << u"KOM"_s;
    }
    auto badgeFont = small;
    badgeFont.setBold(true);
    badgeFont.setPointSizeF(small.pointSizeF() * 0.92);
    painter->setFont(badgeFont);
    auto badgeArea = 92;
    auto bx        = right - badgeArea;
    for (auto const &badge : badges) {
      auto w = painter->fontMetrics().horizontalAdvance(badge) + 10;
      if (bx + w > right)
        break;
      auto br = QRectF{double(bx), cy - 8, double(w), 16};
      painter->setPen(Qt::NoPen);
      painter->setBrush(c.badge);
      painter->drawRoundedRect(br, 4, 4);
      painter->setPen(c.badgeText);
      painter->drawText(br, Qt::AlignCenter, badge);
      bx += w + 3;
    }
    right -= badgeArea + 8;

    // name
    painter->setFont(font);
    auto nameW = 130;
    auto name  = track->m_name.isEmpty() ? u"—"_s : track->m_name;
    painter->setPen(c.muted.lighter(125));
    painter->drawText(QRectF{right - nameW, r.top(), double(nameW), r.height()}, Qt::AlignVCenter | Qt::AlignLeft, painter->fontMetrics().elidedText(name, Qt::ElideRight, nameW));
    right -= nameW + 8;

    // language chip
    auto lang = track->m_language.is_valid() ? Q(track->m_language.format()) : u"—"_s;
    painter->setFont(small);
    auto lw = std::max(34, painter->fontMetrics().horizontalAdvance(lang) + 14);
    auto lr = QRectF{right - lw, cy - 9, double(lw), 18};
    painter->setPen(Qt::NoPen);
    painter->setBrush(c.chip);
    painter->drawRoundedRect(lr, 9, 9);
    painter->setPen(c.chipText);
    painter->drawText(lr, Qt::AlignCenter, lang);
    right = lr.left() - 10;

    // one line: codec · details · source file / ID
    auto left   = r.left() + 20;
    auto avail  = std::max(40.0, right - left);
    auto codec  = index.sibling(index.row(), TrackModel::CodecColumn).data().toString();
    auto detail = trackDetail(*track);
    auto src    = QFileInfo{track->m_file ? track->m_file->m_fileName : QString{}}.fileName();
    auto tail   = src.isEmpty() ? QString{} : track->m_id < 0 ? src : u"%1 · ID %2"_s.arg(src).arg(track->m_id);
    auto box    = QRectF{left, r.top(), avail, r.height()};

    painter->setFont(bold);
    painter->setPen(c.text);
    auto codecText = painter->fontMetrics().elidedText(codec, Qt::ElideRight, avail);
    painter->drawText(box, Qt::AlignLeft | Qt::AlignVCenter, codecText);
    auto x = left + painter->fontMetrics().horizontalAdvance(codecText);

    if (!detail.isEmpty() && (x < right)) {
      painter->setFont(font);
      painter->setPen(c.muted.lighter(115));
      auto t = painter->fontMetrics().elidedText(u"  ·  "_s + detail, Qt::ElideRight, right - x);
      painter->drawText(QRectF{x, r.top(), right - x, r.height()}, Qt::AlignLeft | Qt::AlignVCenter, t);
      x += painter->fontMetrics().horizontalAdvance(t);
    }
    if (!tail.isEmpty() && (x + 30 < right)) {
      painter->setFont(small);
      painter->setPen(c.muted);
      painter->drawText(QRectF{x, r.top(), right - x, r.height()}, Qt::AlignLeft | Qt::AlignVCenter, painter->fontMetrics().elidedText(u"   "_s + tail, Qt::ElideMiddle, right - x));
    }

    painter->restore();
  }

  bool
  helpEvent(QHelpEvent *event, QAbstractItemView *view, QStyleOptionViewItem const &option, QModelIndex const &index) override {
    auto track = m_model->fromIndex(index.sibling(index.row(), 0));
    if (!track || !event || (event->type() != QEvent::ToolTip))
      return QStyledItemDelegate::helpEvent(event, view, option, index);
    auto type = index.sibling(index.row(), TrackModel::TypeColumn).data().toString();
    auto src  = track->m_file ? QDir::toNativeSeparators(track->m_file->m_fileName) : QString{};
    QToolTip::showText(event->globalPos(), u"<b>%1</b> (%2)<br>%3<br>ID %4"_s.arg(index.sibling(index.row(), 0).data().toString().toHtmlEscaped(), type.toHtmlEscaped(), src.toHtmlEscaped()).arg(track->m_id), view);
    return true;
  }

  bool
  editorEvent(QEvent *event, QAbstractItemModel *model, QStyleOptionViewItem const &option, QModelIndex const &index) override {
    if ((event->type() == QEvent::MouseButtonRelease) || (event->type() == QEvent::MouseButtonPress) || (event->type() == QEvent::MouseButtonDblClick)) {
      auto pos = static_cast<QMouseEvent *>(event)->position().toPoint();
      if (toggleRect(visibleRowRect(option, m_view)).adjusted(-4, -6, 4, 6).contains(pos)) {
        if (event->type() == QEvent::MouseButtonRelease) {
          auto idx   = index.sibling(index.row(), 0);
          auto state = idx.data(Qt::CheckStateRole).toInt() == Qt::Checked ? Qt::Unchecked : Qt::Checked;
          model->setData(idx, state, Qt::CheckStateRole);
        }
        return true;
      }
    }
    return QStyledItemDelegate::editorEvent(event, model, option, index);
  }
};

class SourceFileRowDelegate : public QStyledItemDelegate {
public:
  SourceFileModel *m_model;
  QWidget *m_view;

  SourceFileRowDelegate(SourceFileModel *model, QWidget *view) : QStyledItemDelegate{view}, m_model{model}, m_view{view} {}

  QSize sizeHint(QStyleOptionViewItem const &, QModelIndex const &) const override { return {200, 42}; }

  void
  paint(QPainter *painter, QStyleOptionViewItem const &option, QModelIndex const &index) const override {
    if (index.column() != 0)
      return;
    auto file = m_model->fromIndex(index.sibling(index.row(), 0));
    if (!file) {
      QStyledItemDelegate::paint(painter, option, index);
      return;
    }

    auto c        = rowColors(*m_view);
    auto selected = option.state & QStyle::State_Selected;
    auto r        = QRectF{visibleRowRect(option, m_view)}.adjusted(1, 1.5, -1, -1.5);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);

    painter->setPen(selected ? QPen{c.border, 1} : Qt::NoPen);
    painter->setBrush(selected ? c.rowSelected : c.row);
    painter->drawRoundedRect(r, 7, 7);

    // icon tile: colour of the first track type
    auto hasVideo = false, hasAudio = false;
    for (auto const &track : file->m_tracks) {
      hasVideo |= track->isVideo();
      hasAudio |= track->isAudio();
    }
    auto tileColor = hasVideo ? typeColor(TrackType::Video) : hasAudio ? typeColor(TrackType::Audio) : typeColor(TrackType::Subtitles);
    auto tile      = QRectF{r.left() + 6, r.center().y() - 14, 28, 28};
    auto tileBg    = tileColor;
    tileBg.setAlpha(45);
    painter->setPen(Qt::NoPen);
    painter->setBrush(tileBg);
    painter->drawRoundedRect(tile, 6, 6);

    QPen pen{tileColor, 1.7};
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    auto ir = tile.adjusted(7, 8.5, -7, -8.5);
    painter->drawRoundedRect(ir, 2, 2);
    if (hasVideo) {
      painter->drawLine(QPointF{ir.left() + 4, ir.top()}, QPointF{ir.left() + 4, ir.bottom()});
      painter->drawLine(QPointF{ir.right() - 4, ir.top()}, QPointF{ir.right() - 4, ir.bottom()});
    } else {
      painter->drawLine(QPointF{ir.left() + 3, ir.bottom() - 4}, QPointF{ir.right() - 3, ir.bottom() - 4});
      painter->drawLine(QPointF{ir.left() + 3, ir.top() + 5}, QPointF{ir.center().x(), ir.top() + 5});
    }

    auto font  = option.font;
    auto bold  = font;
    bold.setBold(true);
    auto small = font;
    small.setPointSizeF(font.pointSizeF() * 0.9);

    auto left  = tile.right() + 10;
    auto textW = r.right() - 10 - left;
    auto info  = QFileInfo{file->m_fileName};
    auto name  = file->isAdditionalPart() ? QY("(additional part)") + u" "_s + info.fileName() : info.fileName();
    auto line2 = u"%1 · %2 · %3"_s.arg(file->container())
                                  .arg(Q(mtx::string::format_file_size(info.size())))
                                  .arg(QY("%1 tracks").arg(file->m_tracks.size()));

    painter->setFont(bold);
    painter->setPen(c.text);
    painter->drawText(QRectF{left, r.top() + 3, textW, r.height() / 2 - 2}, Qt::AlignLeft | Qt::AlignVCenter, painter->fontMetrics().elidedText(name, Qt::ElideMiddle, textW));
    painter->setFont(small);
    painter->setPen(c.muted);
    painter->drawText(QRectF{left, r.center().y(), textW, r.height() / 2 - 3}, Qt::AlignLeft | Qt::AlignVCenter, painter->fontMetrics().elidedText(line2, Qt::ElideRight, textW));

    painter->restore();
  }
};

void
hideAllButFirstColumn(QTreeView &view) {
  if (!view.model())
    return;
  view.setColumnHidden(0, false);
  for (auto col = 1, num = view.model()->columnCount(); col < num; ++col)
    view.setColumnHidden(col, true);
  if (view.header()->count() > 0)
    view.header()->setSectionResizeMode(0, QHeaderView::Stretch);
}

void
turnIntoCardList(QTreeView &view) {
  view.header()->hide();
  hideAllButFirstColumn(view);
  // the header manager restores the saved column layout asynchronously – hide again afterwards
  QTimer::singleShot(0,   &view, [&view]() { hideAllButFirstColumn(view); });
  QTimer::singleShot(250, &view, [&view]() { hideAllButFirstColumn(view); });
  QObject::connect(view.model(), &QAbstractItemModel::columnsInserted, &view, [&view]() { hideAllButFirstColumn(view); });
  QObject::connect(view.model(), &QAbstractItemModel::modelReset,      &view, [&view]() { hideAllButFirstColumn(view); });
  QObject::connect(view.header(), &QHeaderView::sectionCountChanged,   &view, [&view]() { QTimer::singleShot(0, &view, [&view]() { hideAllButFirstColumn(view); }); });
  view.header()->setStretchLastSection(true);
  view.header()->setMinimumSectionSize(40);
  view.setRootIsDecorated(false);
  view.setIndentation(14);
  view.setUniformRowHeights(false);
  view.setFrameShape(QFrame::NoFrame);
  view.setAlternatingRowColors(false);
  view.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  view.setMouseTracking(true);
  view.setAttribute(Qt::WA_Hover);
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
                     QSize const &maxSize,
                     QSize const &placeholderSize) {
  auto &p   = *p_func();
  auto dpr  = devicePixelRatioF();
  auto dark = isDarkPalette(*this);
  auto info = QFileInfo{fileName};
  auto key  = u"%1|%2|%3x%4"_s.arg(info.absoluteFilePath()).arg(info.lastModified().toMSecsSinceEpoch()).arg(maxSize.width()).arg(maxSize.height());

  if (p.wsqThumbCache.contains(key))
    return p.wsqThumbCache.value(key);

  QPixmap result;

  if (mimeType.startsWith(u"image/"_s) || QImageReader::imageFormat(fileName).size()) {
    QImageReader reader{fileName};
    reader.setAutoTransform(true);

    // the whole picture, never cropped
    auto sourceSize = reader.size();
    if (sourceSize.isValid() && !sourceSize.isEmpty()) {
      auto rotated = reader.transformation().testFlag(QImageIOHandler::TransformationRotate90);
      auto box     = maxSize * dpr;
      reader.setScaledSize(sourceSize.scaled(rotated ? box.transposed() : box, Qt::KeepAspectRatio).expandedTo({1, 1}));
    }

    auto image = reader.read();
    if (!image.isNull()) {
      auto size = QSizeF{image.size()}.scaled(QSizeF{maxSize}, Qt::KeepAspectRatio).toSize().expandedTo({1, 1});

      QPixmap pixmap{size * dpr};
      pixmap.setDevicePixelRatio(dpr);
      pixmap.fill(Qt::transparent);

      QPainter painter{&pixmap};
      painter.setRenderHint(QPainter::Antialiasing);
      painter.setRenderHint(QPainter::SmoothPixmapTransform);
      QPainterPath clip;
      clip.addRoundedRect(QRectF{QPointF{0, 0}, QSizeF{size}}, 5, 5);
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

    result = isFont ? placeholderThumbnail(u"Aa"_s, placeholderSize, bg, fg, dpr, true)
           :          placeholderThumbnail(suffix.isEmpty() ? u"?"_s : suffix.toUpper(), placeholderSize, bg, fg, dpr, false);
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
    "  padding: 0 10px; min-height: 30px; font-size: 13.5px; color: %7; }"
    "QFrame#wsqOutputCard QLineEdit:focus { border-color: %13; }"
    "QFrame#wsqOutputCard QPushButton, QFrame#wsqShelf QPushButton#wsqSmallButton {"
    "  background: %9; border: 1px solid %6; border-radius: 7px; padding: 4px 10px; color: %7; }"
    "QFrame#wsqOutputCard QPushButton:hover, QFrame#wsqShelf QPushButton#wsqSmallButton:hover { border-color: %13; }"
    "QFrame#wsqOutputCard QPushButton#browseOutput, QFrame#wsqOutputCard QPushButton#outputRecentlyUsed {"
    "  min-width: 32px; max-width: 32px; min-height: 30px; padding: 0; }"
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
    "QPushButton#wsqQuickSave { background: %9; color: %7; border: 1.5px solid %13; border-radius: 11px;"
    "  font-size: 14px; font-weight: 600; padding: 8px 18px; min-height: 22px; }"
    "QPushButton#wsqQuickSave:hover { background: %12; }"
    "QPushButton#wsqQuickSave:pressed { border-color: %15; }"
    "QPushButton#wsqQuickSave:disabled { background: transparent; color: %8; border-color: %2; }"
    "QWidget[wsqCard=\"true\"] { background: %1; border: 1px solid %2; border-radius: 12px; }"
    "QLabel[wsqSection=\"true\"] { color: %8; font-weight: 600; letter-spacing: 1px; background: transparent; border: none; }"
    "QTreeView#tracks, QTreeView#files { background: transparent; border: none; selection-background-color: transparent; outline: 0; }"
    "QTreeView#tracks::item, QTreeView#files::item, QTreeView#tracks::item:selected, QTreeView#files::item:selected,"
    "QTreeView#tracks::item:hover, QTreeView#files::item:hover { background: transparent; border: none; }"
    "QTreeView#tracks::branch, QTreeView#files::branch { background: transparent; }"
    "QTabWidget#tabs::pane { border: none; background: transparent; top: 0px; }"
    "QTabWidget#tabs > QTabBar { background: transparent; }"
    "QTabWidget#tabs > QTabBar::tab { background: transparent; color: %8; border: none; border-radius: 8px;"
    "  padding: 7px 16px; margin: 0 4px 8px 0; }"
    "QTabWidget#tabs > QTabBar::tab:selected { background: %12; color: %7; }"
    "QTabWidget#tabs > QTabBar::tab:hover:!selected { color: %7; }"
    "QWidget#wsqTrackCard QLineEdit, QWidget#wsqTrackCard QComboBox:editable { background: %5; border: 1px solid %6; border-radius: 7px;"
    "  padding: 0 8px; min-height: 28px; color: %7; }"
    "QWidget#wsqTrackCard QLineEdit:focus { border-color: %13; }"
    "QScrollArea#propertiesScrollArea, QTabWidget#twProperties::pane { background: %1; border: 1px solid %2; border-radius: 12px; }"
    "QScrollBar:vertical { background: transparent; width: 10px; margin: 2px 2px 2px 0; border: none; }"
    "QScrollBar:horizontal { background: transparent; height: 10px; margin: 0 2px 2px 2px; border: none; }"
    "QScrollBar::handle:vertical { background: %16; border-radius: 4px; min-height: 28px; margin: 0 1px; }"
    "QScrollBar::handle:horizontal { background: %16; border-radius: 4px; min-width: 28px; margin: 1px 0; }"
    "QScrollBar::handle:hover, QScrollBar::handle:pressed { background: %13; }"
    "QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; border: none; background: none; }"
    "QScrollBar::add-page, QScrollBar::sub-page { background: none; }"
    "QSplitter::handle { background: transparent; }"
    "QSplitter::handle:vertical { height: 8px; }"
    "QSplitter::handle:horizontal { width: 8px; }"
    "QSplitter::handle:hover { background: %2; border-radius: 3px; }"
    "QWidget#wProperties QGroupBox, QTabWidget#twProperties QGroupBox { border: none; border-top: 1px solid %2; margin-top: 14px; padding-top: 10px;"
    "  font-weight: 600; color: %8; background: transparent; }"
    "QWidget#wProperties QLabel, QTabWidget#twProperties QLabel { color: %8; font-weight: normal; }"
    "QWidget#wsqTrackCard QComboBox, QWidget#wProperties QComboBox, QTabWidget#twProperties QComboBox {"
    "  background: %5; border: 1px solid %6; border-radius: 7px; padding: 2px 8px; min-height: 22px; color: %7; font-weight: normal; }"
    "QWidget#wsqTrackCard QComboBox:hover, QWidget#wProperties QComboBox:hover, QTabWidget#twProperties QComboBox:hover { border-color: %13; }"
    "QWidget#wsqTrackCard QComboBox:disabled, QWidget#wProperties QComboBox:disabled, QTabWidget#twProperties QComboBox:disabled { color: %8; border-color: %2; }"
    "QWidget#wsqTrackCard QComboBox::drop-down, QWidget#wProperties QComboBox::drop-down, QTabWidget#twProperties QComboBox::drop-down {"
    "  border: none; width: 22px; subcontrol-origin: padding; subcontrol-position: center right; }"
    "QWidget#wsqTrackCard QComboBox::down-arrow, QWidget#wProperties QComboBox::down-arrow, QTabWidget#twProperties QComboBox::down-arrow {"
    "  image: url(:/wsq/chevron-down.svg); width: 12px; height: 12px; }"
    "QComboBox QAbstractItemView { background: %5; border: 1px solid %6; selection-background-color: %13; selection-color: white; color: %7; outline: 0; }"
    "QWidget#wProperties QLineEdit, QTabWidget#twProperties QLineEdit { background: %5; border: 1px solid %6; border-radius: 7px;"
    "  padding: 0 8px; min-height: 24px; color: %7; }"
    "QWidget#wProperties QLineEdit:focus, QTabWidget#twProperties QLineEdit:focus { border-color: %13; }"
    "QWidget#wProperties QCheckBox, QWidget#wProperties QRadioButton { color: %7; font-weight: normal; }"
    "QPushButton#wsqPillButton { background: %9; border: 1px solid %6; border-radius: 13px; padding: 3px 14px; color: %8; }"
    "QPushButton#wsqPillButton:hover { border-color: %13; color: %7; }"
    "QPushButton#wsqPillButton:disabled { color: %2; border-color: %2; }"
    "QPushButton#wsqFolderToggle { background: %9; border: 1px solid %6; border-radius: 7px; padding: 4px 10px; color: %8; }"
    "QPushButton#wsqSplitTitle { font-size: 15px; font-weight: 600; padding: 0; min-height: 30px; }"
    "QPushButton#wsqSplitTitle:checked { background: %12; border-color: %13; color: %7; }"
    "QPushButton#wsqFolderToggle:checked { background: %12; border-color: %13; color: %7; }"
    "QFrame#wsqSourceTile { background: %4; border: 1px dashed %10; border-radius: 10px; }"
    "QToolButton#wsqKeepButton { background: transparent; border: 1px solid %6; border-radius: 6px; padding: 2px 8px; color: %8; }"
    "QToolButton#wsqKeepButton:checked { background: %12; border-color: %13; color: %7; }"
    "QWidget#outputTab QGroupBox, QWidget#attachmentsTab QGroupBox { background: %1; border: 1px solid %2; border-radius: 12px;"
    "  margin-top: 26px; padding: 14px 10px 10px 10px; font-weight: 600; color: %8; }"
    "QWidget#outputTab QGroupBox::title, QWidget#attachmentsTab QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left;"
    "  left: 6px; top: 4px; padding: 0 2px; color: %8; }"
    "QWidget#outputTab QLabel, QWidget#attachmentsTab QLabel { color: %8; font-weight: normal; background: transparent; }"
    "QWidget#outputTab QLineEdit, QWidget#attachmentsTab QLineEdit { background: %5; border: 1px solid %6; border-radius: 7px;"
    "  padding: 0 8px; min-height: 24px; color: %7; font-weight: normal; }"
    "QWidget#outputTab QLineEdit:focus, QWidget#attachmentsTab QLineEdit:focus { border-color: %13; }"
    "QWidget#outputTab QLineEdit:disabled, QWidget#attachmentsTab QLineEdit:disabled { color: %8; border-color: %2; }"
    "QWidget#outputTab QComboBox, QWidget#attachmentsTab QComboBox { background: %5; border: 1px solid %6; border-radius: 7px;"
    "  padding: 2px 8px; min-height: 22px; color: %7; font-weight: normal; }"
    "QWidget#outputTab QComboBox:disabled, QWidget#attachmentsTab QComboBox:disabled { color: %8; border-color: %2; }"
    "QWidget#outputTab QComboBox::drop-down, QWidget#attachmentsTab QComboBox::drop-down { border: none; width: 22px; }"
    "QWidget#outputTab QComboBox::down-arrow, QWidget#attachmentsTab QComboBox::down-arrow { image: url(:/wsq/chevron-down.svg); width: 12px; height: 12px; }"
    "QWidget#outputTab QPushButton, QWidget#attachmentsTab QPushButton { background: %9; border: 1px solid %6; border-radius: 7px; min-height: 24px; min-width: 28px; padding: 0 6px; }"
    "QWidget#outputTab QPushButton:hover, QWidget#attachmentsTab QPushButton:hover { border-color: %13; }"
    "QWidget#outputTab QCheckBox, QWidget#attachmentsTab QCheckBox { color: %7; font-weight: normal; }"
    "QWidget#outputTab QCheckBox:disabled { color: %8; }"
    "QWidget#attachmentsTab QTreeView { background: %1; border: 1px solid %2; border-radius: 10px; color: %7;"
    "  selection-background-color: %12; selection-color: %7; outline: 0; }"
    "QWidget#attachmentsTab QTreeView::item { padding: 4px 2px; border: none; }"
    "QWidget#attachmentsTab QTreeView::item:selected { background: %12; }"
    "QWidget#attachmentsTab QHeaderView::section { background: %1; color: %8; border: none; border-bottom: 1px solid %2; padding: 5px 8px; font-weight: 600; }"
    "QWidget#attachmentsTab QHeaderView { background: transparent; border: none; }"
    "QWidget#attachmentsTab QLabel[wsqSection=\"true\"] { font-weight: 600; letter-spacing: 1px; }"
    "QFrame#wsqSegment { background: %5; border: none; border-radius: 9px; }"
    "QPushButton#wsqFlagButton { background: transparent; border: none; border-radius: 7px; color: %8; padding: 6px 4px; min-height: 18px; }"
    "QPushButton#wsqFlagButton:hover { color: %7; }"
    "QToolButton#wsqLanguageButton { background: transparent; border: 1px solid transparent; border-radius: 5px; padding: 0; }"
    "QToolButton#wsqLanguageButton:hover { border-color: %6; background: %5; }"
    "QToolButton#wsqLanguageButton:checked { border-color: %13; background: %12; }"
    "QPushButton#wsqFlagButton:checked { background: %13; color: white; }"
    "QPushButton#wsqFlagButton:disabled { color: %2; }"
  }.arg(card, cardBrd, shelf, tile, field, fieldB, text, muted, button, dashed, newest)
   .arg(dark ? u"#1b2a45"_s : u"#d6e5ff"_s, accent, accentH, accentP)
   .arg(dark ? u"#353c4c"_s : u"#c2c9d6"_s);

  setStyleSheet(css);

  // dark backgrounds for everything inside the tab (combos, scroll areas, …)
  if (dark) {
    auto pal = QApplication::palette();
    pal.setColor(QPalette::Window,        QColor{u"#111318"_s});
    pal.setColor(QPalette::Base,          QColor{u"#15181e"_s});
    pal.setColor(QPalette::AlternateBase, QColor{u"#1a1d24"_s});
    pal.setColor(QPalette::Button,        QColor{u"#1d212b"_s});
    setPalette(pal);
    setAutoFillBackground(true);
  } else {
    setPalette(QApplication::palette());
    setAutoFillBackground(false);
  }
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
  outputLayout->setContentsMargins(14, 8, 14, 10);
  outputLayout->setHorizontalSpacing(6);
  outputLayout->setVerticalSpacing(5);

  p.wsqOutputTitle = new QLabel{outputCard};
  p.wsqOutputTitle->setObjectName(u"wsqSectionTitle"_s);

  p.wsqTitleFromSource = new QPushButton{outputCard};
  p.wsqClearTitle      = new QPushButton{outputCard};

  auto headerLayout = new QHBoxLayout;
  headerLayout->setSpacing(6);
  p.wsqFolderToggle = new QPushButton{outputCard};
  p.wsqFolderToggle->setObjectName(u"wsqFolderToggle"_s);
  p.wsqFolderToggle->setCheckable(true);
  p.wsqFolderToggle->setCursor(Qt::PointingHandCursor);
  p.wsqFolderToggle->setChecked(wsqFolderPrefixEnabled());

  headerLayout->addWidget(p.wsqOutputTitle);
  headerLayout->addStretch(1);
  headerLayout->addWidget(p.wsqFolderToggle);
  headerLayout->addSpacing(6);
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

  // title row – "+" splits it: full title (metadata) on the left, a shorter name for the file on the right
  p.wsqShortNameLabel = new QLabel{outputCard};
  p.wsqShortNameLabel->setObjectName(u"wsqFieldLabel"_s);
  p.wsqShortName = new QLineEdit{outputCard};
  p.wsqShortName->setObjectName(u"wsqShortName"_s);
  p.wsqShortName->setClearButtonEnabled(true);
  p.wsqShortNameLabel->setBuddy(p.wsqShortName);
  p.wsqSplitTitle = new QPushButton{outputCard};
  p.wsqSplitTitle->setObjectName(u"wsqSplitTitle"_s);
  p.wsqSplitTitle->setCheckable(true);
  p.wsqSplitTitle->setCursor(Qt::PointingHandCursor);
  p.wsqSplitTitle->setFixedWidth(34);

  auto titleLabelsLayout = new QHBoxLayout;
  titleLabelsLayout->setSpacing(6);
  titleLabelsLayout->addWidget(p.wsqTitleLabel,     3);
  titleLabelsLayout->addWidget(p.wsqShortNameLabel, 2);
  titleLabelsLayout->addSpacing(40);

  auto titleFieldsLayout = new QHBoxLayout;
  titleFieldsLayout->setSpacing(6);
  titleFieldsLayout->addWidget(p.ui->title,      3);
  titleFieldsLayout->addWidget(p.wsqShortName,   2);
  titleFieldsLayout->addWidget(p.wsqSplitTitle);

  p.wsqShortNameLabel->hide();
  p.wsqShortName->hide();

  outputLayout->addLayout(headerLayout,         0, 0);
  outputLayout->addLayout(titleLabelsLayout,     1, 0);
  outputLayout->addLayout(titleFieldsLayout,     2, 0);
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
  connect(p.wsqSplitTitle, &QPushButton::toggled, this, [this](bool on) { wsqSetSplitTitle(on); });
  connect(p.wsqSplitTitle, &QPushButton::pressed, this, [this]() { p_func()->wsqAutoSplit = false; });
  connect(p.ui->output,    &QLineEdit::textChanged, this, [this]() { wsqUpdateNameLength(); });
  connect(p.wsqShortName,  &QLineEdit::textChanged, this, [this]() { wsqApplyShortFileName(); });

  // folder name as prefix of the destination file name – remembered across sessions
  connect(p.wsqFolderToggle, &QPushButton::toggled, this, [this](bool on) {
    Util::Settings::registry()->setValue(u"wsq/prefixFolderName"_s, on);
    wsqRetranslateUi();
    wsqRedecorateDestination(true);
  });

  // a destination file name typed or pasted by hand gets the same treatment: '' ꞉ ？ …, the
  // folder prefix and the [S]/[Sv] marker
  connect(p.ui->output, &QLineEdit::editingFinished, this, [this]() { wsqRedecorateDestination(false); });
  connect(p.ui->output, &QLineEdit::textChanged, this, [this](QString const &text) {
    auto info = QFileInfo{text.trimmed()};
    if (text.contains(u'/') || text.contains(u'\\'))
      p_func()->wsqLastDestinationDir = info.path();
  });

  // ── 2. Input tab: tracks in the middle, source files + properties on the right ──

  auto inputSplitter = p.ui->mergeInputSplitter;
  auto rightSplitter = new QSplitter{Qt::Vertical, inputSplitter};
  rightSplitter->setObjectName(u"wsqMergeRightSplitter2"_s);
  p.wsqRightSplitter = rightSplitter;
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
    cfg.m_splitterSizes[rightSplitter->objectName()] = { 150, 260, 400, 400 };
  wsqSetupInputCards();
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
  muxLayout->setContentsMargins(14, 12, 14, 12);
  muxLayout->setSpacing(8);
  muxLayout->addStretch(1);

  p.ui->startMuxing->setParent(muxCard);
  p.ui->startMuxing->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  p.ui->startMuxing->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  p.ui->startMuxing->setIconSize({18, 18});
  p.ui->startMuxing->show();
  muxLayout->addWidget(p.ui->startMuxing);

  p.wsqQuickSave = new QPushButton{muxCard};
  p.wsqQuickSave->setObjectName(u"wsqQuickSave"_s);
  p.wsqQuickSave->setCursor(Qt::PointingHandCursor);
  p.wsqQuickSave->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  muxLayout->addWidget(p.wsqQuickSave);

  p.wsqSaveTitle = new QPushButton{muxCard};
  p.wsqSaveTitle->setObjectName(u"wsqPillButton"_s);
  p.wsqSaveTitle->setCursor(Qt::PointingHandCursor);

  p.wsqDeleteChapters = new QPushButton{muxCard};
  p.wsqDeleteChapters->setObjectName(u"wsqPillButton"_s);
  p.wsqDeleteChapters->setCursor(Qt::PointingHandCursor);
  p.wsqDeleteChaptersTimer = new QTimer{this};
  p.wsqDeleteChaptersTimer->setSingleShot(true);
  p.wsqDeleteChaptersTimer->setInterval(4000);

  auto inPlaceLayout = new QHBoxLayout;
  inPlaceLayout->setSpacing(6);
  inPlaceLayout->addStretch(1);
  inPlaceLayout->addWidget(p.wsqSaveTitle);
  inPlaceLayout->addWidget(p.wsqDeleteChapters);
  inPlaceLayout->addStretch(1);
  muxLayout->addLayout(inPlaceLayout);

  p.wsqMuxInfo = new QLabel{muxCard};
  p.wsqMuxInfo->setObjectName(u"wsqMuted"_s);
  p.wsqMuxInfo->setAlignment(Qt::AlignCenter);
  p.wsqMuxInfo->setWordWrap(true);
  muxLayout->addWidget(p.wsqMuxInfo);
  muxLayout->addStretch(1);

  connect(p.wsqSaveTitle, &QPushButton::clicked, this, &Tab::wsqSaveTitleOnly);
  connect(p.wsqQuickSave, &QPushButton::clicked, this, &Tab::wsqQuickSave);
  connect(p.wsqDeleteChaptersTimer, &QTimer::timeout, this, [this]() { p_func()->wsqDeleteChapters->setText(QY("Delete chapters")); });
  connect(p.wsqDeleteChapters, &QPushButton::clicked, this, [this]() {
    auto &p = *p_func();
    // there is no way back, so the first click only asks
    if (!p.wsqDeleteChaptersTimer->isActive()) {
      p.wsqDeleteChapters->setText(QY("Sure? Click again"));
      p.wsqDeleteChaptersTimer->start();
      return;
    }
    p.wsqDeleteChaptersTimer->stop();
    p.wsqDeleteChapters->setText(QY("Delete chapters"));
    wsqRemoveChapters();
  });

  bottomRow->addWidget(shelf, 1);
  bottomRow->addWidget(muxCard, 0);
  outerLayout->addLayout(bottomRow);

  outerLayout->setSpacing(8);
  outerLayout->setContentsMargins(8, 4, 8, 8);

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
  connect(p.attachedFilesModel, &QStandardItemModel::rowsInserted, this, [this]() { wsqScheduleShelfRefresh(); });
  connect(p.attachedFilesModel, &QStandardItemModel::rowsRemoved,  this, [this]() { wsqScheduleShelfRefresh(); });
  connect(p.attachedFilesModel, &QStandardItemModel::itemChanged,  this, [this]() { wsqScheduleShelfRefresh(); });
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
    wsqRebuildLanguageButtons();
    wsqSyncTrackCard();
    wsqRedecorateDestination(false);   // the marker rules may have changed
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
Tab::wsqSetupInputCards() {
  auto &p = *p_func();

  // ── track + source file lists as card rows ──
  p.ui->tracks->setItemDelegate(new TrackRowDelegate{p.tracksModel, p.ui->tracks});
  turnIntoCardList(*p.ui->tracks);
  p.ui->files->setItemDelegate(new SourceFileRowDelegate{p.filesModel, p.ui->files});
  turnIntoCardList(*p.ui->files);

  connect(p.tracksModel, &QStandardItemModel::dataChanged, this, [this]() { p_func()->ui->tracks->viewport()->update(); });
  connect(p.filesModel,  &QStandardItemModel::dataChanged, this, [this]() { p_func()->ui->files->viewport()->update(); });

  for (auto label : { p.ui->tracksLabel, p.ui->filesLabel, p.ui->attachedFilesLabel, p.ui->attachmentsLabel })
    label->setProperty("wsqSection", true);
  p.ui->propertiesLabel->hide();

  for (auto widget : { p.ui->layoutWidget1, p.ui->layoutWidget }) {
    widget->setAttribute(Qt::WA_StyledBackground);
    widget->setProperty("wsqCard", true);
    if (widget->layout())
      widget->layout()->setContentsMargins(10, 8, 10, 10);
  }

  // ── compact track properties ──
  auto compact = new QWidget{p.wsqRightSplitter};
  compact->setObjectName(u"wsqTrackCard"_s);
  compact->setAttribute(Qt::WA_StyledBackground);
  compact->setProperty("wsqCard", true);

  auto vbox = new QVBoxLayout{compact};
  vbox->setContentsMargins(12, 9, 12, 11);
  vbox->setSpacing(6);

  auto header = new QHBoxLayout;
  p.wsqTrackTitle = new QLabel{compact};
  p.wsqTrackTitle->setProperty("wsqSection", true);
  p.wsqTrackSelected = new QLabel{compact};
  p.wsqMoreButton = new QPushButton{compact};
  p.wsqMoreButton->setObjectName(u"wsqLinkButton"_s);
  p.wsqMoreButton->setCheckable(true);
  p.wsqMoreButton->setCursor(Qt::PointingHandCursor);
  header->addWidget(p.wsqTrackTitle);
  header->addSpacing(6);
  header->addWidget(p.wsqTrackSelected, 1);
  header->addWidget(p.wsqMoreButton);
  vbox->addLayout(header);

  auto grid = new QGridLayout;
  grid->setHorizontalSpacing(10);
  grid->setVerticalSpacing(2);

  auto addField = [&](int row, int col, QLabel *&label, QWidget *field, QLabel *oldLabel) {
    label = new QLabel{compact};
    label->setObjectName(u"wsqFieldLabel"_s);
    if (oldLabel)
      oldLabel->hide();
    field->setParent(compact);
    field->show();
    if (field == p.ui->trackLanguage) {
      // often used languages as flags next to the label – one click changes the language
      p.wsqLanguageRow = new QHBoxLayout;
      p.wsqLanguageRow->setSpacing(1);
      p.wsqLanguageRow->setContentsMargins(0, 0, 0, 0);
      p.wsqLanguageRow->addWidget(label);
      p.wsqLanguageRow->addStretch(1);
      grid->addLayout(p.wsqLanguageRow, row * 2, col);
    } else
      grid->addWidget(label, row * 2,   col);
    grid->addWidget(field, row * 2 + 1, col);
  };

  addField(0, 0, p.wsqLblName,        p.ui->trackName,     p.ui->trackNameLabel);
  addField(0, 1, p.wsqLblLanguage,    p.ui->trackLanguage, p.ui->trackLanguageLabel);
  addField(1, 0, p.wsqLblDelay,       p.ui->delay,         p.ui->delayLabel);
  addField(1, 1, p.wsqLblCompression, p.ui->compression,   p.ui->compressionLabel);
  grid->setColumnStretch(0, 1);
  grid->setColumnStretch(1, 1);
  vbox->addLayout(grid);

  p.wsqLblFlags = new QLabel{compact};
  p.wsqLblFlags->setObjectName(u"wsqFieldLabel"_s);
  vbox->addWidget(p.wsqLblFlags);

  auto segment = new QFrame{compact};
  segment->setObjectName(u"wsqSegment"_s);
  auto segLayout = new QHBoxLayout{segment};
  segLayout->setContentsMargins(3, 3, 3, 3);
  segLayout->setSpacing(4);

  auto combos = QList<QComboBox *>{ p.ui->defaultTrackFlag, p.ui->forcedTrackFlag, p.ui->originalFlag, p.ui->commentaryFlag };
  p.wsqFlagButtons.clear();

  for (auto combo : combos) {
    auto button = new QPushButton{segment};
    button->setObjectName(u"wsqFlagButton"_s);
    button->setCheckable(true);
    button->setCursor(Qt::PointingHandCursor);
    segLayout->addWidget(button, 1);
    p.wsqFlagButtons << button;

    connect(button, &QPushButton::clicked, this, [combo](bool checked) {
      for (auto idx = 0, num = combo->count(); idx < num; ++idx) {
        auto data = combo->itemData(idx);
        if (data.isValid() && (data.toBool() == checked)) {
          combo->setCurrentIndex(idx);
          return;
        }
      }
    });
    connect(combo, &QComboBox::currentIndexChanged, this, [this]() { wsqSyncTrackCard(); });
  }
  vbox->addWidget(segment);
  vbox->addStretch(1);

  // these are in the compact card / the row toggle already – don't show them twice in the full list
  for (auto widget : QList<QWidget *>{ p.ui->muxThisLabel, p.ui->muxThis, p.ui->defaultTrackFlagLabel, p.ui->defaultTrackFlag,
                                       p.ui->forcedTrackFlagLabel, p.ui->forcedTrackFlag, p.ui->originalFlagLabel, p.ui->originalFlag,
                                       p.ui->commentaryFlagLabel, p.ui->commentaryFlag })
    widget->hide();

  p.wsqRightSplitter->insertWidget(1, compact);
  p.wsqRightSplitter->setStretchFactor(1, 0);

  // the full property list only on demand
  p.wsqFullPropertiesUseTabs = !p.ui->twProperties->isHidden();
  p.ui->wProperties->hide();
  p.ui->twProperties->hide();

  connect(p.wsqMoreButton, &QPushButton::toggled, this, [this]() { wsqSyncTrackCard(); });
  connect(p.ui->tracks->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this]() { QTimer::singleShot(0, this, [this]() { wsqSyncTrackCard(); }); });
  connect(MainWindow::get(), &MainWindow::preferencesChanged, this, [this]() {
    auto &p = *p_func();
    p.wsqFullPropertiesUseTabs = !p.ui->twProperties->isHidden() || (p.ui->wProperties->isHidden() && p.wsqFullPropertiesUseTabs);
    wsqSyncTrackCard();
  });

  // the language field is a link label – keep it in the normal text colour
  for (auto label : p.ui->trackLanguage->findChildren<QWidget *>() + p.ui->chapterLanguage->findChildren<QWidget *>()) {
    auto pal = label->palette();
    pal.setColor(QPalette::Link,        pal.color(QPalette::Text));
    pal.setColor(QPalette::LinkVisited, pal.color(QPalette::Text));
    label->setPalette(pal);
  }

  connect(p.ui->trackLanguage, &Util::LanguageDisplayWidget::languageChanged, this, [this]() { wsqSyncTrackCard(); });

  wsqRebuildLanguageButtons();
  wsqSyncTrackCard();
}

void
Tab::wsqRebuildLanguageButtons() {
  auto &p = *p_func();

  if (!p.wsqLanguageRow)
    return;

  for (auto button : p.wsqLanguageButtons)
    button->deleteLater();
  p.wsqLanguageButtons.clear();

  // the same list as in the language drop-down boxes (Preferences → Often used selections); more
  // than ten don't fit next to the label
  for (auto const &[description, code] : App::commonIso639Languages()) {
    if (p.wsqLanguageButtons.size() >= 10)
      break;

    auto entry = mtx::iso639::look_up(to_utf8(code));
    auto tag   = entry && !entry->alpha_2_code.empty() ? Q(entry->alpha_2_code) : code;

    auto button = new QToolButton{p.wsqLblLanguage->parentWidget()};
    button->setObjectName(u"wsqLanguageButton"_s);
    button->setCheckable(true);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::NoFocus);
    button->setIcon(QIcon{Util::wsqLanguageFlag(tag, {18, 12}, devicePixelRatioF())});
    button->setIconSize({18, 12});
    button->setFixedSize(24, 18);
    button->setToolTip(description);
    button->setProperty("wsqLanguage", tag);
    connect(button, &QToolButton::clicked, this, [this, tag]() {
      changeTrackLanguage(tag, {});
      wsqSyncTrackCard();
    });

    p.wsqLanguageRow->addWidget(button);
    p.wsqLanguageButtons << button;
  }
}

void
Tab::wsqSyncTrackCard() {
  auto &p = *p_func();

  if (!p.wsqMoreButton)
    return;

  wsqCleanPropertyLabels();

  auto more    = p.wsqMoreButton->isChecked();
  auto wasMore = p.ui->wProperties->isVisibleTo(this) || p.ui->twProperties->isVisibleTo(this);
  p.ui->wProperties->setVisible(more && !p.wsqFullPropertiesUseTabs);
  p.ui->twProperties->setVisible(more && p.wsqFullPropertiesUseTabs);

  // give the full property list most of the column when it is opened
  if (more && !wasMore && p.wsqRightSplitter && (p.wsqRightSplitter->count() == 4)) {
    auto sizes = p.wsqRightSplitter->sizes();
    auto total = 0;
    for (auto size : sizes)
      total += size;
    auto rows    = std::clamp(p.filesModel->rowCount(), 1, 3);
    auto files   = std::min(rows * 42 + 74, total / 3);
    auto compact = std::min(p.wsqRightSplitter->widget(1)->sizeHint().height(), total / 3);
    auto rest    = std::max(100, total - files - compact);
    p.wsqRightSplitter->setSizes(p.wsqFullPropertiesUseTabs ? QList<int>{ files, compact, 0, rest } : QList<int>{ files, compact, rest, 0 });
  }
  p.wsqMoreButton->setText(more ? QY("Less ▴") : QY("More: accessibility, timestamps, FPS ▾"));

  auto combos = QList<QComboBox *>{ p.ui->defaultTrackFlag, p.ui->forcedTrackFlag, p.ui->originalFlag, p.ui->commentaryFlag };
  for (auto idx = 0; idx < combos.size(); ++idx) {
    auto button = p.wsqFlagButtons.value(idx);
    if (!button)
      continue;
    auto data = combos[idx]->currentData();
    QSignalBlocker blocker{button};
    button->setEnabled(combos[idx]->isEnabled());
    button->setChecked(combos[idx]->isEnabled() && data.isValid() && data.toBool());
  }

  auto tracks = selectedTracks();

  for (auto button : p.wsqLanguageButtons) {
    auto language = mtx::bcp47::language_c::parse(to_utf8(button->property("wsqLanguage").toString())).get_language();
    auto isSet    = !tracks.isEmpty();
    for (auto const &track : tracks)
      isSet = isSet && track->m_language.is_valid() && (track->m_language.get_language() == language);
    button->setEnabled(p.ui->trackLanguage->isEnabled());
    button->setChecked(isSet && button->isEnabled());
  }

  if (tracks.isEmpty())
    p.wsqTrackSelected->setText(QY("no track selected"));
  else if (tracks.size() > 1)
    p.wsqTrackSelected->setText(QY("%1 tracks selected").arg(tracks.size()));
  else {
    auto track = tracks.first();
    auto lang  = track->m_language.is_valid() ? Q(track->m_language.format()) : QString{};
    p.wsqTrackSelected->setText(lang.isEmpty() ? track->m_codec : u"%1 · %2"_s.arg(track->m_codec, lang));
  }
}

void
Tab::wsqCleanPropertyLabels() {
  auto &p = *p_func();

  // full property list: 'Flaga "Śledzenie włączone":' → 'Śledzenie włączone', no trailing colons
  static auto const s_quoted = QRegularExpression{u"[\"„“”«»]([^\"„“”«»]+)[\"„“”«»]"_s};

  for (auto container : QList<QWidget *>{ p.ui->wProperties, p.ui->twProperties })
    for (auto label : container->findChildren<QLabel *>()) {
      auto text   = label->text();
      auto quoted = s_quoted.match(text);
      if (quoted.hasMatch())
        text = quoted.captured(1);
      text = text.trimmed();
      if (text.endsWith(u':'))
        text.chop(1);
      if (!text.isEmpty())
        text[0] = text[0].toUpper();
      if (text != label->text())
        label->setText(text);
    }
}

QString
Tab::wsqExtractedSourceAttachment(Track const &attachedFile) {
  auto &p = *p_func();

  auto sourceInfo = QFileInfo{attachedFile.m_file->m_fileName};
  auto key        = QString::fromLatin1(QCryptographicHash::hash(u"%1|%2|%3|%4"_s.arg(sourceInfo.absoluteFilePath()).arg(sourceInfo.lastModified().toMSecsSinceEpoch()).arg(attachedFile.m_id).arg(attachedFile.m_name).toUtf8(), QCryptographicHash::Md5).toHex());
  auto suffix     = QFileInfo{attachedFile.m_name}.suffix();
  auto dir        = QDir{QDir::tempPath()};
  dir.mkpath(u"toolnix-wsq-covers"_s);
  auto target     = dir.filePath(u"toolnix-wsq-covers/%1.%2"_s.arg(key, suffix.isEmpty() ? u"img"_s : suffix));

  if (QFileInfo{target}.size() > 0)
    return target;

  if (p.wsqExtracting.contains(target))
    return {};

  auto mkvextract = Util::Settings::exeWithPath(u"mkvextract"_s);
  if (mkvextract.isEmpty())
    return {};

  p.wsqExtracting << target;

  auto process = new QProcess{this};
  connect(process, &QProcess::finished, this, [this, process, target]() {
    p_func()->wsqExtracting.remove(target);
    process->deleteLater();
    p_func()->wsqThumbCache.clear();
    wsqScheduleShelfRefresh();
  });
  connect(process, &QProcess::errorOccurred, this, [this, process, target](QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart)
      return;
    p_func()->wsqExtracting.remove(target);
    process->deleteLater();
  });

  process->start(mkvextract, { QDir::toNativeSeparators(attachedFile.m_file->m_fileName), u"attachments"_s, u"%1:%2"_s.arg(attachedFile.m_id).arg(QDir::toNativeSeparators(target)) });

  return {};
}

bool
Tab::wsqFolderPrefixEnabled()
  const {
  return Util::Settings::registry()->value(u"wsq/prefixFolderName"_s, false).toBool();
}

// "TAKARADA MONAMI" → "Takarada Monami" (every word capitalised, rest lower case)
QString
Tab::wsqFolderPrefix()
  const {
  auto &p = *p_func();

  auto source = p.config.m_firstInputFileName;
  if (source.isEmpty() && !p.config.m_files.isEmpty())
    source = p.config.m_files.first()->m_fileName;
  if (source.isEmpty())
    return {};

  auto folder = QFileInfo{source}.absoluteDir().dirName().trimmed();
  if (folder.isEmpty() || folder.endsWith(u':'))
    return {};

  auto result         = folder.toLower();
  auto startOfWord    = true;
  for (auto &ch : result) {
    if (startOfWord && ch.isLetter())
      ch = ch.toUpper();
    startOfWord = ch.isSpace() || (ch == u'-') || (ch == u'_') || (ch == u'.') || (ch == u'(') || (ch == u'[');
  }

  return Util::replaceInvalidFileNameCharacters(result);
}

QString
Tab::wsqDecorateBaseName(QString baseName) {
  baseName = Util::replaceInvalidFileNameCharacters(baseName).trimmed();

  if (wsqFolderPrefixEnabled()) {
    auto prefix = wsqFolderPrefix();
    if (   !prefix.isEmpty()
        && (baseName.compare(prefix, Qt::CaseInsensitive) != 0)
        && !baseName.startsWith(prefix + u" - "_s, Qt::CaseInsensitive))
      baseName = baseName.isEmpty() ? prefix : prefix + u" - "_s + baseName;
  }

  return wsqApplySubtitleMarker(baseName);
}

// re-applies the WsQ naming rules to the destination file name currently in the field
void
Tab::wsqRedecorateDestination(bool stripOldPrefix) {
  auto &p = *p_func();

  auto current = p.ui->output->text().trimmed();
  if (current.isEmpty())
    return;

  auto info      = QFileInfo{current};
  auto dir       = current.contains(u'/') || current.contains(u'\\') ? QDir::toNativeSeparators(info.path()) : QString{};

  // only a file name typed/pasted: keep the folder the destination was in
  if (dir.isEmpty()) {
    auto previous = !p.wsqLastDestinationDir.isEmpty() ? p.wsqLastDestinationDir
                  : !p.config.m_destinationAuto.isEmpty() ? QFileInfo{p.config.m_destinationAuto}.path()
                  : !p.config.m_firstInputFileName.isEmpty() ? QFileInfo{p.config.m_firstInputFileName}.path()
                  : QString{};
    dir = QDir::toNativeSeparators(previous);
  }
  auto fileName  = info.fileName();
  auto extension = QString{};

  static auto const s_extensions = QStringList{ u"mkv"_s, u"mka"_s, u"mks"_s, u"mk3d"_s, u"webm"_s };
  auto suffix = info.suffix().toLower();
  if (s_extensions.contains(suffix)) {
    extension = u"."_s + info.suffix();
    fileName.chop(extension.size());
  }

  auto base = fileName;

  if (stripOldPrefix) {
    for (auto const &prefix : QStringList{ wsqFolderPrefix(), p.wsqLastFolderPrefix })
      if (!prefix.isEmpty() && base.startsWith(prefix + u" - "_s, Qt::CaseInsensitive))
        base = base.mid(prefix.size() + 3);
  }

  auto decorated = wsqDecorateBaseName(base);
  p.wsqLastFolderPrefix = wsqFolderPrefix();

  if (extension.isEmpty())
    extension = u"."_s + suggestOutputFileNameExtension();

  auto result = dir.isEmpty() ? decorated + extension : QDir::toNativeSeparators(dir + u"/"_s + decorated + extension);
  if (result == current)
    return;

  auto wasAuto = QDir::toNativeSeparators(current) == QDir::toNativeSeparators(p.config.m_destinationAuto);

  p.ui->output->setText(result);
  setDestination(result);

  if (wasAuto)
    p.config.m_destinationAuto = result;
}

// "+" next to the title: a second, shorter title that only names the file
void
Tab::wsqSetSplitTitle(bool on) {
  auto &p = *p_func();

  p.wsqShortName->setVisible(on);
  p.wsqShortNameLabel->setVisible(on);
  wsqRetranslateUi();

  if (on) {
    if (!p.wsqAutoSplit)   // don't take the cursor out of the title while it is being typed
      p.wsqShortName->setFocus();
    if (!p.wsqShortName->text().isEmpty())
      wsqApplyShortFileName();
    return;
  }

  // back to one field: the file is named after the title again
  QSignalBlocker blocker{p.wsqShortName};
  p.wsqShortName->clear();
  if (!p.wsqAutoSplit)
    wsqApplyShortFileName();
}

// a title longer than 200 characters opens the field for a shorter file name by itself; as long as
// that field stays empty the file keeps the full, long name
void
Tab::wsqTitleLengthChanged() {
  auto &p = *p_func();

  if (!p.wsqLayout || !p.wsqSplitTitle)
    return;

  auto isLong = p.config.m_title.size() > s_longTitle;

  // only when the limit is crossed, so closing the field by hand with "×" is respected
  if (isLong && !p.wsqTitleWasLong && !p.wsqSplitTitle->isChecked()) {
    p.wsqAutoSplit = true;
    p.wsqSplitTitle->setChecked(true);
    wsqFollowTitle();

  } else if (p.wsqAutoSplit && wsqShortFileName().isEmpty()) {
    // keeps following the title afterwards, too – it usually gets shorter or longer letter by letter
    if (!isLong)
      p.wsqSplitTitle->setChecked(false);
    wsqFollowTitle();
  }

  // everything removed: the short name belonged to the previous file
  if (p.config.m_title.isEmpty() && p.config.m_files.isEmpty() && p.wsqSplitTitle->isChecked()) {
    p.wsqAutoSplit = true;
    p.wsqSplitTitle->setChecked(false);
    p.wsqAutoSplit = false;
  }

  p.wsqTitleWasLong = isLong;
  wsqUpdateNameLength();
}

// names the file after the changed title unless the destination was edited by hand
void
Tab::wsqFollowTitle() {
  auto &p      = *p_func();
  auto current = p.ui->output->text().trimmed();

  if (   current.isEmpty()
      || p.config.m_title.trimmed().isEmpty()
      || !Util::Settings::get().m_mergeSetDestinationFromTitle
      || (QDir::toNativeSeparators(current) != QDir::toNativeSeparators(p.config.m_destinationAuto)))
    return;

  wsqApplyShortFileName();
}

void
Tab::wsqUpdateNameLength() {
  auto &p = *p_func();

  if (!p.wsqLayout || !p.wsqDestinationLabel)
    return;

  auto isSplit    = p.wsqSplitTitle && p.wsqSplitTitle->isChecked();
  auto titleText  = isSplit ? QY("File title (metadata)") : QY("File title");
  auto titleSize  = p.config.m_title.size();
  if (titleSize > s_longTitle)
    titleText += u" · "_s + QY("%1 characters").arg(titleSize);
  p.wsqTitleLabel->setText(titleText);

  auto output   = p.ui->output->text();
  auto nameSize = output.size() - std::max(output.lastIndexOf(u'/'), output.lastIndexOf(u'\\')) - 1;
  auto tooLong  = nameSize > s_maxFileNameSize;
  auto text     = QY("Destination file").toHtmlEscaped();

  if (tooLong)
    text += u" · <span style=\"color:#ff6b6b\">%1</span>"_s.arg(QY("the name has %1 characters, Windows allows %2 – shorten it").arg(nameSize).arg(s_maxFileNameSize).toHtmlEscaped());
  else if (nameSize > s_longTitle)
    text += u" · "_s + QY("the name has %1 of %2 characters").arg(nameSize).arg(s_maxFileNameSize).toHtmlEscaped();

  p.wsqDestinationLabel->setText(text);
}

QString
Tab::wsqShortFileName()
  const {
  auto &p = *p_func();

  if (!p.wsqShortName || !p.wsqSplitTitle || !p.wsqSplitTitle->isChecked())
    return {};

  return p.wsqShortName->text().trimmed();
}

// destination = same folder + decorated short name (or the title when the short name is empty) + extension
void
Tab::wsqApplyShortFileName() {
  auto &p = *p_func();

  auto base = wsqShortFileName();
  if (base.isEmpty())
    base = p.config.m_title.trimmed();
  if (base.isEmpty() && !p.config.m_firstInputFileName.isEmpty())
    base = QFileInfo{p.config.m_firstInputFileName}.completeBaseName();
  if (base.isEmpty())
    return;

  auto current = p.ui->output->text().trimmed();
  auto dir     = !current.isEmpty() && (current.contains(u'/') || current.contains(u'\\')) ? QFileInfo{current}.path()
               : !p.wsqLastDestinationDir.isEmpty()                                       ? p.wsqLastDestinationDir
               : !p.config.m_firstInputFileName.isEmpty()                                 ? QFileInfo{p.config.m_firstInputFileName}.path()
               :                                                                            QString{};
  if (dir.isEmpty())
    return;

  // never suggests the name of an existing file, e.g. the source file itself
  auto result = generateUniqueOutputFileName(wsqDecorateBaseName(base), QDir{dir});
  p.wsqLastFolderPrefix = wsqFolderPrefix();

  if (result == QDir::toNativeSeparators(current))
    return;

  p.config.m_destinationAuto = result;
  p.ui->output->setText(result);
  setDestination(result);
}

// the one Matroska source file whose title can be changed in place, or an empty string
QString
Tab::wsqTitleOnlyTarget()
  const {
  auto &p = *p_func();

  if (p.config.m_files.size() != 1)
    return {};

  auto const &file = p.config.m_files.first();
  if (!file->m_appendedFiles.isEmpty() || !file->m_additionalParts.isEmpty())
    return {};

  static auto const s_matroska = QStringList{ u"mkv"_s, u"mka"_s, u"mks"_s, u"mk3d"_s, u"webm"_s };
  if (!s_matroska.contains(QFileInfo{file->m_fileName}.suffix().toLower()))
    return {};

  return file->m_fileName;
}

void
Tab::wsqSaveTitleOnly() {
  auto title = p_func()->ui->title->text();
  auto args  = QStringList{ u"--edit"_s, u"info"_s };
  if (title.isEmpty())
    args << u"--delete"_s << u"title"_s;
  else
    args << u"--set"_s << u"title=%1"_s.arg(title);

  auto fileName = QFileInfo{wsqTitleOnlyTarget()}.fileName();
  wsqRunPropEdit(args, QY("Saving the title…"), QY("✕ The title could not be saved"), [fileName]() { return QY("✓ Title saved in %1").arg(fileName); });
}

bool
Tab::wsqSourceHasChapters()
  const {
  auto &p = *p_func();

  if (wsqTitleOnlyTarget().isEmpty())
    return false;

  for (auto const &track : p.config.m_files.first()->m_tracks)
    if (track->isChapters())
      return true;

  return false;
}

// deletes the chapters inside the source file itself (mkvpropedit), no multiplexing
void
Tab::wsqRemoveChapters() {
  if (!wsqSourceHasChapters())
    return;

  auto target = wsqTitleOnlyTarget();

  wsqRunPropEdit({ u"--chapters"_s, QString{} }, QY("Deleting the chapters…"), QY("✕ The chapters could not be deleted"), [this, target]() {
    auto &p = *p_func();

    // take them out of the track list, too – the source file doesn't have them anymore
    if (wsqTitleOnlyTarget() == target) {
      auto &fileTracks = p.config.m_files.first()->m_tracks;
      auto gone        = QList<TrackPtr>{};
      auto goneTracks  = QSet<Track *>{};

      for (auto const &track : fileTracks)
        if (track->isChapters()) {
          gone       << track;
          goneTracks << track.get();
        }

      p.tracksModel->removeTracks(goneTracks);
      for (auto const &track : gone)
        fileTracks.removeAll(track);

      onTrackSelectionChanged();
    }

    return QY("✓ Chapters deleted from %1").arg(QFileInfo{target}.fileName());
  });
}

void
Tab::wsqRunPropEdit(QStringList const &actionArgs,
                    QString const &workingText,
                    QString const &failedText,
                    std::function<QString()> const &onSuccess) {
  auto &p     = *p_func();
  auto target = wsqTitleOnlyTarget();

  if (target.isEmpty() || p.wsqPropEditRunning)
    return;

  auto mkvpropedit = Util::Settings::exeWithPath(u"mkvpropedit"_s);
  if (mkvpropedit.isEmpty()) {
    p.wsqMuxInfo->setText(QY("mkvpropedit was not found next to the program."));
    return;
  }

  p.wsqPropEditRunning = true;
  p.wsqSaveTitle->setEnabled(false);
  p.wsqDeleteChapters->setEnabled(false);
  p.wsqQuickSave->setEnabled(false);
  p.wsqMuxInfoLocked = true;
  p.wsqMuxInfo->setText(workingText);

  auto process = new QProcess{this};
  process->setProcessChannelMode(QProcess::MergedChannels);

  connect(process, &QProcess::finished, this, [this, process, failedText, onSuccess](int exitCode, QProcess::ExitStatus status) {
    auto &p     = *p_func();
    auto output = QString::fromUtf8(process->readAll()).trimmed();
    process->deleteLater();

    p.wsqPropEditRunning = false;

    if ((status == QProcess::NormalExit) && (exitCode == 0))
      p.wsqMuxInfo->setText(onSuccess());
    else {
      p.wsqMuxInfo->setText(failedText);
      Util::MessageBox::critical(this)->title(failedText).text(output.isEmpty() ? QY("mkvpropedit failed.") : output).exec();
    }

    wsqScheduleShelfRefresh();

    QTimer::singleShot(8000, this, [this]() {
      p_func()->wsqMuxInfoLocked = false;
      wsqScheduleShelfRefresh();
    });
  });

  connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart)
      return;
    auto &p = *p_func();
    process->deleteLater();
    p.wsqPropEditRunning = false;
    p.wsqMuxInfoLocked   = false;
    p.wsqSaveTitle->setEnabled(true);
    p.wsqDeleteChapters->setEnabled(wsqSourceHasChapters());
    p.wsqQuickSave->setEnabled(true);
    p.wsqMuxInfo->setText(QY("mkvpropedit could not be started."));
  });

  process->start(mkvpropedit, QStringList{ QDir::toNativeSeparators(target) } + actionArgs);
}

// ── WsQ: quick save – everything that mkvpropedit can change in place, then rename ─────────────

// fills "args" with the mkvpropedit options; returns why it needs a real multiplexing run (empty = OK)
QString
Tab::wsqQuickSaveArgs(QStringList &args)
  const {
  auto &p = *p_func();

  if (wsqTitleOnlyTarget().isEmpty())
    return QY("Quick save works with exactly one Matroska source file.");

  if (p.config.m_splitMode != MuxConfig::DoNotSplit)
    return QY("Splitting needs multiplexing.");

  // additional options equal to the defaults from the preferences only matter for multiplexing
  if (!p.config.m_segmentInfo.isEmpty() || (p.config.m_additionalOptions.trimmed() != Util::Settings::get().m_defaultAdditionalMergeOptions.trimmed()))
    return QY("The options on the \"Output\" tab need multiplexing.");

  auto const &file = *p.config.m_files.first();

  // track:@<number> – the track number inside the file; the ID order is the fallback
  auto selectorFor = [&file](int64_t id) -> QString {
    for (auto const &track : file.m_tracks)
      if (track->isRegular() && (track->m_id == id)) {
        auto number = track->m_properties.value(u"number"_s).toULongLong();
        if (number)
          return u"track:@%1"_s.arg(number);
      }
    return u"track:%1"_s.arg(id + 1);
  };

  auto title = p.ui->title->text();
  args << u"--edit"_s << u"info"_s;
  if (title.isEmpty())
    args << u"--delete"_s << u"title"_s;
  else
    args << u"--set"_s << u"title=%1"_s.arg(title);

  auto deleteChapters = false;

  for (auto const &track : file.m_tracks) {
    if (track->isChapters()) {
      deleteChapters = !track->m_muxThis;
      continue;
    }

    if (track->isGlobalTags()) {
      if (!track->m_muxThis)
        args << u"--tags"_s << u"global:"_s;
      continue;
    }

    if (track->isTags()) {
      if (!track->m_muxThis)
        args << u"--tags"_s << u"%1:"_s.arg(selectorFor(track->m_id));
      continue;
    }

    if (!track->isRegular())
      continue;

    auto name = track->m_name.isEmpty() ? u"%1 (ID %2)"_s.arg(track->m_codec).arg(track->m_id) : track->m_name;

    if (!track->m_muxThis)
      return QY("Removing a track (%1) needs multiplexing.").arg(name);

    // display dimensions and cropping are pre-filled from the file itself – only a change counts
    auto fileDisplay   = track->m_properties.value(Q(mtx::id::display_dimensions)).toString();
    auto display       = (track->m_displayWidth.isEmpty() || track->m_displayHeight.isEmpty()) ? QString{} : u"%1x%2"_s.arg(track->m_displayWidth).arg(track->m_displayHeight);
    auto displayChange = !track->m_setAspectRatio && !display.isEmpty() && (display != fileDisplay);
    auto cropChanged   = track->m_cropping.trimmed() != track->m_properties.value(Q(mtx::id::cropping)).toString().trimmed();

    if (!track->m_delay.isEmpty() || !track->m_stretchBy.isEmpty() || !track->m_defaultDuration.isEmpty() || !track->m_timestamps.isEmpty()
        || (track->m_setAspectRatio && !track->m_aspectRatio.isEmpty()) || cropChanged
        || !track->m_additionalOptions.trimmed().isEmpty() || (track->m_compression == TrackCompression::Zlib) || track->m_fixBitstreamTimingInfo
        || track->m_reduceAudioToCore)
      return QY("The timing or picture settings of %1 need multiplexing.").arg(name);

    args << u"--edit"_s << selectorFor(track->m_id);

    if (displayChange)
      args << u"--set"_s << u"display-width=%1"_s.arg(track->m_displayWidth) << u"--set"_s << u"display-height=%1"_s.arg(track->m_displayHeight);

    if (track->m_language.is_valid())
      args << u"--set"_s << u"language=%1"_s.arg(Q(track->m_language.format()));

    if (!track->m_name.isEmpty())
      args << u"--set"_s << u"name=%1"_s.arg(track->m_name);
    else if (track->m_nameWasPresent)
      args << u"--delete"_s << u"name"_s;

    auto flag = [&args](QString const &property, bool value) {
      args << u"--set"_s << u"%1=%2"_s.arg(property).arg(value ? 1 : 0);
    };

    if (track->m_defaultTrackFlagWasSet != track->m_defaultTrackFlag)
      flag(u"flag-default"_s,           track->m_defaultTrackFlag);
    if (track->m_forcedTrackFlagWasSet != !!track->m_forcedTrackFlag)
      flag(u"flag-forced"_s,            track->m_forcedTrackFlag == 1);
    if (track->m_trackEnabledFlagWasSet != !!track->m_trackEnabledFlag)
      flag(u"flag-enabled"_s,           track->m_trackEnabledFlag == 1);
    if (track->m_hearingImpairedFlagWasSet != track->m_hearingImpairedFlag)
      flag(u"flag-hearing-impaired"_s,  track->m_hearingImpairedFlag);
    if (track->m_visualImpairedFlagWasSet != track->m_visualImpairedFlag)
      flag(u"flag-visual-impaired"_s,   track->m_visualImpairedFlag);
    if (track->m_textDescriptionsFlagWasSet != track->m_textDescriptionsFlag)
      flag(u"flag-text-descriptions"_s, track->m_textDescriptionsFlag);
    if (track->m_originalFlagWasSet != track->m_originalFlag)
      flag(u"flag-original"_s,          track->m_originalFlag);
    if (track->m_commentaryFlagWasSet != track->m_commentaryFlag)
      flag(u"flag-commentary"_s,        track->m_commentaryFlag);

    if (!track->m_tags.isEmpty())
      args << u"--tags"_s << u"%1:%2"_s.arg(selectorFor(track->m_id)).arg(QDir::toNativeSeparators(track->m_tags));
  }

  if (!p.config.m_chapters.isEmpty())
    args << u"--chapters"_s << QDir::toNativeSeparators(p.config.m_chapters);
  else if (deleteChapters)
    args << u"--chapters"_s << QString{};

  if (!p.config.m_globalTags.isEmpty())
    args << u"--tags"_s << u"global:%1"_s.arg(QDir::toNativeSeparators(p.config.m_globalTags));

  // attachments already inside the file that were switched off
  for (auto const &attachedFile : file.m_attachedFiles)
    if (!attachedFile->m_muxThis) {
      auto uid = attachedFile->m_properties.value(u"uid"_s).toULongLong();
      args << u"--delete-attachment"_s << (uid ? u"=%1"_s.arg(uid) : QString::number(attachedFile->m_id));
    }

  // new attachments (covers, …)
  for (auto const &attachment : p.attachmentsModel->attachments()) {
    if (!attachment->m_name.isEmpty())
      args << u"--attachment-name"_s << attachment->m_name;
    if (!attachment->m_MIMEType.isEmpty())
      args << u"--attachment-mime-type"_s << attachment->m_MIMEType;
    if (!attachment->m_description.isEmpty())
      args << u"--attachment-description"_s << attachment->m_description;
    args << u"--add-attachment"_s << QDir::toNativeSeparators(attachment->m_fileName);
  }

  return {};
}

// the name the source file gets after a quick save; empty = keep the current name
QString
Tab::wsqQuickSaveDestination()
  const {
  auto &p     = *p_func();
  auto source = QFileInfo{wsqTitleOnlyTarget()};
  auto dest   = p.ui->output->text().trimmed();

  if (dest.isEmpty() || source.filePath().isEmpty())
    return {};

  auto destInfo = QFileInfo{dest};
  if (destInfo.isRelative())
    destInfo = QFileInfo{source.absoluteDir(), dest};

  auto same = [](QFileInfo const &a, QFileInfo const &b) {
    return QDir::toNativeSeparators(a.absoluteFilePath()).compare(QDir::toNativeSeparators(b.absoluteFilePath()), Qt::CaseInsensitive) == 0;
  };

  if (same(destInfo, source))
    return {};

  // the generated name got " (1)" only because the source file itself has that name
  auto suffix = p.config.m_destinationUniquenessSuffix;
  if (!suffix.isEmpty() && destInfo.completeBaseName().endsWith(suffix)) {
    auto base     = destInfo.completeBaseName();
    base.chop(suffix.length());
    auto stripped = QFileInfo{destInfo.absoluteDir(), u"%1.%2"_s.arg(base).arg(destInfo.suffix())};
    if (same(stripped, source))
      return {};
    if (!stripped.exists())
      destInfo = stripped;
  }

  return QDir::toNativeSeparators(destInfo.absoluteFilePath());
}

void
Tab::wsqQuickSave() {
  auto &p = *p_func();

  if (p.wsqPropEditRunning)
    return;

  updateConfigFromControlValues();
  setOutputFileNameMaybe();   // same as "Start multiplexing": the destination follows the title unless edited by hand

  auto args    = QStringList{};
  auto blocker = wsqQuickSaveArgs(args);
  if (!blocker.isEmpty()) {
    Util::MessageBox::warning(this)->title(QY("Quick save is not possible")).text(u"%1\n\n%2"_s.arg(blocker).arg(QY("Use \"Start multiplexing\" for this file."))).exec();
    return;
  }

  auto source      = wsqTitleOnlyTarget();
  auto destination = wsqQuickSaveDestination();

  if (!destination.isEmpty() && QFileInfo::exists(destination)) {
    Util::MessageBox::warning(this)->title(QY("Quick save is not possible")).text(QY("The file %1 already exists.").arg(destination)).exec();
    return;
  }

  if (!destination.isEmpty() && !QDir{}.mkpath(QFileInfo{destination}.absolutePath())) {
    Util::MessageBox::warning(this)->title(QY("Quick save is not possible")).text(QY("The folder %1 could not be created.").arg(QFileInfo{destination}.absolutePath())).exec();
    return;
  }

  wsqRunPropEdit(args, QY("Saving…"), QY("✕ The file could not be saved"), [this, source, destination]() {
    auto finalName = source;

    if (!destination.isEmpty()) {
      if (QFile::rename(source, destination))
        finalName = destination;
      else
        Util::MessageBox::warning(this)->title(QY("Renaming failed"))
          .text(QY("The changes were saved in %1, but the file could not be renamed to %2.").arg(QDir::toNativeSeparators(source)).arg(destination))
          .exec();
    }

    // everything is inside the file now – empty the tab for the next one
    onRemoveAllAttachments();
    onRemoveAllFiles();

    return QY("✓ Saved: %1").arg(QFileInfo{finalName}.fileName());
  });
}

void
Tab::wsqRetranslateUi() {
  auto &p = *p_func();

  if (!p.wsqLayout)
    return;

  p.wsqOutputTitle->setText(QY("DESTINATION FILE"));
  p.wsqTitleFromSource->setText(QY("Title = source name"));
  p.wsqQuickSave->setText(QY("Quick save"));
  p.wsqQuickSave->setToolTip(QY("Saves covers, track languages, names and flags and the title directly in the source file (mkvpropedit) – no multiplexing – and renames it to the destination file name. The file is changed in place, no copy is kept."));
  p.wsqSaveTitle->setText(QY("Save title only"));
  p.wsqSaveTitle->setToolTip(QY("Writes the \"File title\" into the source file itself (mkvpropedit) – no multiplexing, the file is changed in place."));
  p.wsqDeleteChapters->setText(QY("Delete chapters"));
  p.wsqDeleteChapters->setToolTip(QY("Deletes the chapters inside the source file itself (mkvpropedit) – no multiplexing, the file is changed in place."));
  p.wsqFolderToggle->setText(p.wsqFolderToggle->isChecked() ? QY("✓ Folder name in front") : QY("Folder name in front"));
  p.wsqFolderToggle->setToolTip(QY("Puts the name of the source file's folder in front of the destination file name: \"Folder Name - Title\". The setting is remembered."));
  p.wsqTitleFromSource->setToolTip(QY("Uses the name of the first source file (without extension) as the file title."));
  p.wsqClearTitle->setText(QY("Clear"));
  p.wsqShortNameLabel->setText(QY("File name (shorter title)"));
  p.wsqShortName->setPlaceholderText(QY("Paste a shorter title – empty = the full title names the file"));
  p.wsqSplitTitle->setText(p.wsqSplitTitle->isChecked() ? u"×"_s : u"+"_s);
  p.wsqSplitTitle->setToolTip(p.wsqSplitTitle->isChecked()
                              ? QY("Back to one field – the file is named after the title again.")
                              : QY("Splits the field: the full title goes into the metadata, a shorter title on the right names the file (with '' ꞉ ？, the folder name and [S]/[Sv])."));
  wsqUpdateNameLength();
  p.wsqFolderLabel->setText(QY("Folder:"));
  p.wsqChangeFolder->setText(QY("Change folder…"));
  p.wsqShowAttachments->setText(QY("Details…"));
  p.wsqShowAttachments->setToolTip(QY("Edit names, descriptions and MIME types on the \"Attachments\" tab."));
  p.wsqAddTile->setText(QY("From folder…"));
  p.ui->tracksLabel->setText(QY("TRACKS, CHAPTERS AND TAGS"));
  p.ui->filesLabel->setText(QY("SOURCE FILES"));
  wsqCleanPropertyLabels();
  QTimer::singleShot(0, this, [this]() { wsqCleanPropertyLabels(); });

  p.wsqTrackTitle->setText(QY("TRACK"));
  p.wsqLblName->setText(QY("Name"));
  p.wsqLblLanguage->setText(QY("Language"));
  p.wsqLblDelay->setText(QY("Delay (ms)"));
  p.wsqLblCompression->setText(QY("Compression"));
  p.wsqLblFlags->setText(QY("Flags"));
  auto flagTexts = QStringList{ QY("Default (flag)"), QY("Forced (flag)"), QY("Original (flag)"), QY("Commentary (flag)") };
  for (auto idx = 0; idx < std::min<int>(flagTexts.size(), p.wsqFlagButtons.size()); ++idx)
    p.wsqFlagButtons[idx]->setText(flagTexts[idx]);
  wsqSyncTrackCard();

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
    tile->setCursor(Qt::PointingHandCursor);
    tile->setToolTip(QDir::toNativeSeparators(attachment->m_fileName));

    auto tileLayout = new QHBoxLayout{tile};
    tileLayout->setContentsMargins(8, 8, 4, 8);
    tileLayout->setSpacing(10);

    auto thumb = new QLabel{tile};
    auto pixmap = wsqThumbnailFor(attachment->m_fileName, attachment->m_MIMEType, s_thumbMaxSize, s_thumbSize);
    thumb->setPixmap(pixmap);
    thumb->setFixedSize(pixmap.deviceIndependentSize().toSize());
    tile->setFixedSize(186 + thumb->width(), 122);
    tileLayout->addWidget(thumb, 0, Qt::AlignVCenter);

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

      auto pixmap   = wsqThumbnailFor(p.wsqNewestFile, {}, s_newestMaxSize, s_newestThumbSize);
      auto iconSize = pixmap.deviceIndependentSize().toSize();
      p.wsqNewestTile->setIcon(QIcon{pixmap});
      p.wsqNewestTile->setIconSize(iconSize);
      p.wsqNewestTile->setFixedSize(198 + iconSize.width(), 122);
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
    p.wsqNewestTile->setFixedSize(250, 122);
    p.wsqNewestTile->setText(folderExists ? QY("+ Newest from folder\n(no new files)") : QY("+ Newest from folder\n(choose a folder first)"));
    p.wsqNewestTile->setToolTip({});
  }

  p.wsqTilesLayout->addWidget(p.wsqNewestTile);
  p.wsqTilesLayout->addStretch(1);

  // covers (images) already inside the source files – shown at the right end of the shelf
  for (auto row = 0, numRows = p.attachedFilesModel->rowCount(); row < numRows; ++row) {
    auto attachedFile = p.attachedFilesModel->attachedFileForRow(row);
    if (!attachedFile || !attachedFile->m_file)
      continue;

    auto mime   = attachedFile->m_codec.toLower();
    auto suffix = QFileInfo{attachedFile->m_name}.suffix().toLower();
    if (!mime.startsWith(u"image/"_s) && !QStringList{u"jpg"_s, u"jpeg"_s, u"png"_s, u"webp"_s, u"bmp"_s, u"gif"_s}.contains(suffix))
      continue;

    auto image = wsqExtractedSourceAttachment(*attachedFile);
    auto tile  = new QFrame{p.wsqTilesContainer};
    tile->setObjectName(u"wsqSourceTile"_s);
    tile->setToolTip(QY("Attachment inside the source file %1").arg(QDir::toNativeSeparators(attachedFile->m_file->m_fileName)));

    auto tileLayout = new QHBoxLayout{tile};
    tileLayout->setContentsMargins(8, 8, 8, 8);
    tileLayout->setSpacing(10);

    auto thumb = new QLabel{tile};
    auto pixmap = image.isEmpty() ? placeholderThumbnail(u"…"_s, s_thumbSize, dark ? QColor{u"#232836"_s} : QColor{u"#e3e7ef"_s}, dark ? QColor{u"#d3d8e0"_s} : QColor{u"#3a4050"_s}, devicePixelRatioF(), false)
                                  : wsqThumbnailFor(image, attachedFile->m_codec, s_thumbMaxSize, s_thumbSize);
    thumb->setPixmap(pixmap);
    thumb->setFixedSize(pixmap.deviceIndependentSize().toSize());
    tile->setFixedSize(186 + thumb->width(), 122);
    tileLayout->addWidget(thumb, 0, Qt::AlignVCenter);

    auto textLayout = new QVBoxLayout;
    textLayout->setSpacing(2);

    auto name = new QLabel{tile};
    name->setObjectName(u"wsqTileName"_s);
    name->setText(name->fontMetrics().elidedText(attachedFile->m_name, Qt::ElideMiddle, 150));
    textLayout->addWidget(name);

    auto from = new QLabel{QY("in the source file:"), tile};
    from->setObjectName(u"wsqMuted"_s);
    textLayout->addWidget(from);

    auto src = new QLabel{tile};
    src->setObjectName(u"wsqTileOriginal"_s);
    src->setText(src->fontMetrics().elidedText(QFileInfo{attachedFile->m_file->m_fileName}.fileName(), Qt::ElideMiddle, 150));
    textLayout->addWidget(src);
    textLayout->addStretch(1);

    auto keep = new QToolButton{tile};
    keep->setObjectName(u"wsqKeepButton"_s);
    keep->setCheckable(true);
    keep->setChecked(attachedFile->m_muxThis);
    keep->setCursor(Qt::PointingHandCursor);
    keep->setText(attachedFile->m_muxThis ? QY("✓ copy to output") : QY("✕ don't copy"));
    textLayout->addWidget(keep, 0, Qt::AlignLeft);

    tileLayout->addLayout(textLayout, 1);

    auto attachedFilePtr = attachedFile.get();
    connect(keep, &QToolButton::clicked, this, [this, attachedFilePtr](bool checked) {
      attachedFilePtr->m_muxThis = checked;
      p_func()->attachedFilesModel->attachedFileUpdated(*attachedFilePtr);
      wsqScheduleShelfRefresh();
    });

    p.wsqTilesLayout->addWidget(tile);
    p.wsqTiles << tile;
  }

  // mux card summary
  auto numTracks  = 0;
  auto numEnabled = 0;
  for (auto const &file : p.config.m_files)
    for (auto const &track : file->m_tracks) {
      ++numTracks;
      if (track->m_muxThis)
        ++numEnabled;
    }

  if (!p.wsqMuxInfoLocked)
    p.wsqMuxInfo->setText(p.config.m_files.isEmpty() ? QY("Add source files to begin") : QY("%1 of %2 tracks · %3 attachments").arg(numEnabled).arg(numTracks).arg(attachments.size()));
  p.wsqSaveTitle->setEnabled(!p.wsqPropEditRunning && !wsqTitleOnlyTarget().isEmpty());
  p.wsqDeleteChapters->setEnabled(!p.wsqPropEditRunning && wsqSourceHasChapters());
  p.wsqQuickSave->setEnabled(!p.wsqPropEditRunning && !wsqTitleOnlyTarget().isEmpty());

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
