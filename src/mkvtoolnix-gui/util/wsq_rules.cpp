#include "common/common_pch.h"

#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>

#include "common/qt.h"
#include "mkvtoolnix-gui/util/file.h"
#include "mkvtoolnix-gui/util/settings.h"
#include "mkvtoolnix-gui/util/wsq_rules.h"

namespace mtx::gui::Util {

namespace {

QString
settingsKeyMarkerRules() {
  return u"wsq/markerRules"_s;
}

struct RuleRow {
  QWidget *m_widget{};
  QLineEdit *m_contains{}, *m_marker{};
};

QString
fileNameOnly(QString const &text) {
  return text.mid(std::max(text.lastIndexOf(u'/'), text.lastIndexOf(u'\\')) + 1).trimmed();
}

QString
withoutExtension(QString const &fileName) {
  static QRegularExpression const s_extensionRE{uR"(\.[A-Za-z][A-Za-z0-9]{1,4}$)"_s};
  return QString{fileName}.remove(s_extensionRE);
}

} // anonymous namespace

QList<WsQMarkerRule>
wsqMarkerRules() {
  // stored as a flat list: contains, marker, contains, marker, …
  auto flat = Settings::registry()->value(settingsKeyMarkerRules()).toStringList();
  QList<WsQMarkerRule> rules;

  for (auto idx = 0; idx + 1 < flat.size(); idx += 2)
    rules << WsQMarkerRule{ flat[idx], flat[idx + 1] };

  return rules;
}

void
setWsQMarkerRules(QList<WsQMarkerRule> const &rules) {
  QStringList flat;

  for (auto const &rule : rules)
    flat << rule.m_contains << rule.m_marker;

  Settings::registry()->setValue(settingsKeyMarkerRules(), flat);
}

QRegularExpression const &
wsqCodeRE() {
  // Code without a dash must be upper case (PPPD384); with a dash any case is accepted (Migd-722).
  static QRegularExpression const s_codeRE{uR"((?<![A-Za-z0-9])(?:[A-Z]{2,6}\d{3,5}|[A-Za-z]{2,6}-\d{3,5})(?![0-9]))"_s};
  return s_codeRE;
}

bool
wsqMarkerRuleMatches(WsQMarkerRule const &rule,
                     QString const &fileName) {
  auto name = withoutExtension(fileNameOnly(fileName));

  for (auto part : rule.m_contains.split(u',')) {
    part = part.trimmed();
    if (QString{part}.remove(u'*').trimmed().isEmpty())
      continue;

    auto startsOpen = part.startsWith(u'*');
    auto endsOpen   = part.endsWith(u'*');

    while (part.startsWith(u'*'))
      part.remove(0, 1);
    while (part.endsWith(u'*'))
      part.chop(1);

    auto isWordChar = [](QChar ch) { return ch.isLetterOrNumber() && (ch.unicode() < 0x2e80); };

    QStringList pieces;
    for (auto const &piece : part.split(u'*'))
      pieces << QRegularExpression::escape(piece);

    auto pattern = pieces.join(u".*"_s);
    if (!startsOpen && isWordChar(part.front()))
      pattern.prepend(u"(?<![\\p{Latin}0-9])"_s);
    if (!endsOpen && isWordChar(part.back()))
      pattern.append(u"(?![\\p{Latin}0-9])"_s);

    if (QRegularExpression{pattern, QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption}.match(name).hasMatch())
      return true;
  }

  return false;
}

QStringList
wsqMarkersForFileNames(QList<WsQMarkerRule> const &rules,
                       QStringList const &fileNames) {
  QStringList markers;

  for (auto const &rule : rules) {
    auto marker = replaceInvalidFileNameCharacters(rule.m_marker.trimmed());
    if (marker.isEmpty() || markers.contains(marker, Qt::CaseInsensitive))
      continue;

    for (auto const &fileName : fileNames)
      if (wsqMarkerRuleMatches(rule, fileName)) {
        markers << marker;
        break;
      }
  }

  return markers;
}

QString
wsqInsertMarkersAfterCode(QString const &baseName,
                          QStringList const &markers,
                          QStringList const &toDrop) {
  if (markers.isEmpty())
    return baseName;

  auto match = wsqCodeRE().match(baseName);
  if (!match.hasMatch())
    return baseName;

  auto head = baseName.left(match.capturedEnd());
  auto rest = baseName.mid(match.capturedEnd());

  // drop the same markers right after the code so that they never pile up
  auto known   = markers + toDrop;
  auto first   = QString{};
  auto keep    = QString{};
  auto changed = true;

  while (changed) {
    changed      = false;
    auto trimmed = rest;
    while (!trimmed.isEmpty() && trimmed.front().isSpace())
      trimmed.remove(0, 1);

    for (auto const &marker : known) {
      if (!trimmed.startsWith(marker, Qt::CaseInsensitive))
        continue;
      // "U" must not eat the first letter of "Ultimate"
      if ((trimmed.size() > marker.size()) && marker.back().isLetterOrNumber() && trimmed[marker.size()].isLetterOrNumber())
        continue;
      rest    = trimmed.mid(marker.size());
      changed = true;
      break;
    }

    if (changed)
      continue;

    // another bracket group typed by hand, e.g. "[4K]": keep it and look behind it
    static QRegularExpression const s_groupRE{uR"(^\[[^\]]*\])"_s};
    auto group = s_groupRE.match(trimmed);
    if (group.hasMatch()) {
      auto text = group.captured(0);
      // a subtitle marker typed by hand stays in front of the other markers
      if ((text.compare(u"[S]"_s, Qt::CaseInsensitive) == 0) || (text.compare(u"[Sv]"_s, Qt::CaseInsensitive) == 0))
        first += u" "_s + text;
      else
        keep  += u" "_s + text;
      rest    = trimmed.mid(group.capturedLength());
      changed = true;
    }
  }

  static QRegularExpression const s_leadingSepRE{uR"(^[\s\-–—_]+)"_s};
  rest.remove(s_leadingSepRE);
  if (!rest.trimmed().isEmpty())
    rest = u" - "_s + rest;
  else
    rest.clear();

  return head + first + u" "_s + markers.join(u' ') + keep + rest;
}

QWidget *
createWsQMarkerRulesPage(QWidget *parent,
                         std::function<void()> &saveFunction) {
  auto page       = new QWidget{parent};
  auto pageLayout = new QVBoxLayout{page};
  pageLayout->setSpacing(10);

  auto rulesBox    = new QGroupBox{QY("Markers after the code"), page};
  auto rulesLayout = new QVBoxLayout{rulesBox};
  rulesLayout->setSpacing(10);
  pageLayout->addWidget(rulesBox, 1);

  auto info = new QLabel{rulesBox};
  info->setWordWrap(true);
  info->setText(QY("If the name of the source file contains the given text, the marker is put right after the code in the destination file name: \"PPPD-752 [U] - title\".")
                + u"\n\n"_s
                + QY("Whole words are compared, upper/lower case doesn't matter. Use * for any characters (\"leak*\" also finds \"leaked\") and commas for several texts. [S]/[Sv] for Subtitle Nexus subtitles keep working on their own and always come first."));
  rulesLayout->addWidget(info);

  auto header       = new QWidget{page};
  auto headerLayout = new QHBoxLayout{header};
  headerLayout->setContentsMargins(0, 0, 0, 0);
  headerLayout->addWidget(new QLabel{QY("Source file name contains"), header}, 3);
  headerLayout->addSpacing(26);
  headerLayout->addWidget(new QLabel{QY("Marker after the code"), header}, 1);
  headerLayout->addSpacing(34);
  rulesLayout->addWidget(header);

  auto scroll = new QScrollArea{page};
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  auto rowsWidget = new QWidget{scroll};
  auto rowsLayout = new QVBoxLayout{rowsWidget};
  rowsLayout->setContentsMargins(0, 0, 0, 0);
  rowsLayout->setSpacing(6);
  rowsLayout->addStretch(1);
  scroll->setWidget(rowsWidget);
  rulesLayout->addWidget(scroll, 1);

  auto addButton = new QPushButton{QY("+ Add rule"), page};
  rulesLayout->addWidget(addButton, 0, Qt::AlignLeft);

  auto testBox    = new QGroupBox{QY("Try it: type or paste the name of a source file"), page};
  auto testLayout = new QVBoxLayout{testBox};
  auto testInput  = new QLineEdit{page};
  auto testResult = new QLabel{page};
  testInput->setPlaceholderText(u"PPPD-752 uncensored.mkv"_s);
  testInput->setClearButtonEnabled(true);
  testResult->setTextInteractionFlags(Qt::TextSelectableByMouse);
  testResult->setWordWrap(true);
  testLayout->addWidget(testInput);
  testLayout->addWidget(testResult);
  pageLayout->addWidget(testBox);

  auto rows = std::make_shared<QList<RuleRow>>();

  auto currentRules = [rows]() {
    QList<WsQMarkerRule> rules;
    for (auto const &row : *rows) {
      auto rule = WsQMarkerRule{ row.m_contains->text().trimmed(), row.m_marker->text().trimmed() };
      if (!rule.m_contains.isEmpty() && !rule.m_marker.isEmpty())
        rules << rule;
    }
    return rules;
  };

  auto updateTest = [currentRules, testInput, testResult]() {
    auto name = fileNameOnly(testInput->text());
    if (name.isEmpty()) {
      testResult->setText(u" "_s);
      return;
    }

    auto markers = wsqMarkersForFileNames(currentRules(), { name });
    auto base    = withoutExtension(name);

    if (markers.isEmpty())
      testResult->setText(QY("→ no rule matches"));
    else if (!wsqCodeRE().match(base).hasMatch())
      testResult->setText(QY("→ %1, but there is no code in this name to put it after").arg(markers.join(u' ')));
    else
      testResult->setText(u"→ %1"_s.arg(wsqInsertMarkersAfterCode(base, markers)));
  };

  auto addRow = [rows, rowsWidget, rowsLayout, updateTest](WsQMarkerRule const &rule) {
    RuleRow row;
    row.m_widget = new QWidget{rowsWidget};
    auto layout  = new QHBoxLayout{row.m_widget};
    layout->setContentsMargins(0, 0, 0, 0);

    row.m_contains = new QLineEdit{rule.m_contains, row.m_widget};
    row.m_contains->setPlaceholderText(QY("e.g. uncensored, leak*"));
    row.m_marker   = new QLineEdit{rule.m_marker, row.m_widget};
    row.m_marker->setPlaceholderText(QY("e.g. [U]"));

    auto remove = new QToolButton{row.m_widget};
    remove->setText(u"✕"_s);
    remove->setAutoRaise(true);
    remove->setFixedWidth(28);
    remove->setToolTip(QY("Remove this rule"));

    layout->addWidget(row.m_contains, 3);
    layout->addWidget(new QLabel{u"→"_s, row.m_widget});
    layout->addWidget(row.m_marker, 1);
    layout->addWidget(remove);
    rowsLayout->insertWidget(rowsLayout->count() - 1, row.m_widget);

    QObject::connect(row.m_contains, &QLineEdit::textChanged, row.m_widget, [updateTest]() { updateTest(); });
    QObject::connect(row.m_marker,   &QLineEdit::textChanged, row.m_widget, [updateTest]() { updateTest(); });

    auto widget = row.m_widget;
    QObject::connect(remove, &QToolButton::clicked, rowsWidget, [rows, widget, updateTest]() {
      for (auto idx = 0; idx < rows->size(); ++idx)
        if ((*rows)[idx].m_widget == widget) {
          rows->removeAt(idx);
          break;
        }
      widget->hide();
      widget->deleteLater();
      updateTest();
    });

    *rows << row;
    return row;
  };

  for (auto const &rule : wsqMarkerRules())
    addRow(rule);
  if (rows->isEmpty())
    addRow({});

  QObject::connect(addButton, &QPushButton::clicked,   page, [addRow]() { addRow({}).m_contains->setFocus(); });
  QObject::connect(testInput, &QLineEdit::textChanged, page, [updateTest]() { updateTest(); });
  updateTest();

  saveFunction = [currentRules]() { setWsQMarkerRules(currentRules()); };

  return page;
}

}
