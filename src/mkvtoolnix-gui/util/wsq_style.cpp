#include "common/common_pch.h"

#include <QApplication>
#include <QPalette>

#include "common/qt.h"
#include "mkvtoolnix-gui/util/wsq_style.h"

namespace mtx::gui::Util {

void
applyWsQAppStyle() {
  auto app = qobject_cast<QApplication *>(QCoreApplication::instance());
  if (!app || (QApplication::palette().color(QPalette::Window).lightness() >= 128))
    return;

  auto const bg      = QColor{u"#111318"_s};
  auto const base    = QColor{u"#15181e"_s};
  auto const card    = QColor{u"#181b22"_s};
  auto const button  = QColor{u"#1d212b"_s};
  auto const text    = QColor{u"#e3e7ee"_s};
  auto const muted   = QColor{u"#9aa3b2"_s};
  auto const accent  = QColor{u"#4c8dff"_s};
  auto const dimText = QColor{u"#6b7280"_s};

  auto pal = QApplication::palette();
  for (auto group : { QPalette::Active, QPalette::Inactive }) {
    pal.setColor(group, QPalette::Window,          bg);
    pal.setColor(group, QPalette::Base,            base);
    pal.setColor(group, QPalette::AlternateBase,   card);
    pal.setColor(group, QPalette::Button,          button);
    pal.setColor(group, QPalette::Text,            text);
    pal.setColor(group, QPalette::WindowText,      text);
    pal.setColor(group, QPalette::ButtonText,      text);
    pal.setColor(group, QPalette::ToolTipBase,     button);
    pal.setColor(group, QPalette::ToolTipText,     text);
    pal.setColor(group, QPalette::Link,            QColor{u"#c3c9d4"_s});
    pal.setColor(group, QPalette::LinkVisited,     QColor{u"#c3c9d4"_s});
    pal.setColor(group, QPalette::PlaceholderText, dimText);
  }
  pal.setColor(QPalette::Active,   QPalette::Highlight, accent);
  pal.setColor(QPalette::Inactive, QPalette::Highlight, QColor{u"#2a3a5c"_s});
  pal.setColor(QPalette::Disabled, QPalette::Window,     bg);
  pal.setColor(QPalette::Disabled, QPalette::Base,       bg);
  pal.setColor(QPalette::Disabled, QPalette::Button,     button);
  pal.setColor(QPalette::Disabled, QPalette::Text,       dimText);
  pal.setColor(QPalette::Disabled, QPalette::WindowText, dimText);
  pal.setColor(QPalette::Disabled, QPalette::ButtonText, dimText);
  QApplication::setPalette(pal);

  app->setStyleSheet(QString::fromUtf8(R"(
QDialog, QMessageBox, QWizard { background: #111318; }

QGroupBox { background: #181b22; border: 1px solid #262b36; border-radius: 12px; margin-top: 24px; padding: 12px 10px 10px 10px; }
QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; left: 6px; top: 3px; padding: 0 2px; color: #9aa3b2; font-weight: 600; }

QLineEdit, QPlainTextEdit, QTextEdit, QSpinBox, QDoubleSpinBox, QDateTimeEdit {
  background: #111318; border: 1px solid #2a3040; border-radius: 7px; padding: 2px 8px; min-height: 22px;
  color: #e3e7ee; selection-background-color: #4c8dff; selection-color: white; }
QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QDateTimeEdit:focus { border-color: #4c8dff; }
QLineEdit:disabled, QPlainTextEdit:disabled, QTextEdit:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled { color: #6b7280; border-color: #222733; background: #13151b; }
QSpinBox::up-button, QDoubleSpinBox::up-button, QDateTimeEdit::up-button { subcontrol-origin: border; subcontrol-position: top right; width: 18px; border: none; background: transparent; }
QSpinBox::down-button, QDoubleSpinBox::down-button, QDateTimeEdit::down-button { subcontrol-origin: border; subcontrol-position: bottom right; width: 18px; border: none; background: transparent; }
QSpinBox::up-arrow, QDoubleSpinBox::up-arrow, QDateTimeEdit::up-arrow { image: url(:/wsq/chevron-up.svg); width: 10px; height: 10px; }
QSpinBox::down-arrow, QDoubleSpinBox::down-arrow, QDateTimeEdit::down-arrow { image: url(:/wsq/chevron-down.svg); width: 10px; height: 10px; }

QComboBox { background: #111318; border: 1px solid #2a3040; border-radius: 7px; padding: 2px 8px; min-height: 22px; color: #e3e7ee; }
QComboBox:hover { border-color: #4c8dff; }
QComboBox:disabled { color: #6b7280; border-color: #222733; background: #13151b; }
QComboBox::drop-down { border: none; width: 22px; subcontrol-origin: padding; subcontrol-position: center right; }
QComboBox::down-arrow { image: url(:/wsq/chevron-down.svg); width: 12px; height: 12px; }
QComboBox QAbstractItemView { background: #15181e; border: 1px solid #2a3040; selection-background-color: #4c8dff; selection-color: white; color: #e3e7ee; outline: 0; }

QPushButton { background: #1d212b; border: 1px solid #2a3040; border-radius: 7px; padding: 4px 14px; min-height: 22px; color: #e3e7ee; }
QPushButton:hover { border-color: #4c8dff; }
QPushButton:pressed { background: #232836; }
QPushButton:default { border-color: #4c8dff; background: #1b2a45; }
QPushButton:disabled { color: #6b7280; border-color: #222733; background: #15181e; }
QPushButton:flat { border: none; background: transparent; }

QCheckBox, QRadioButton { color: #e3e7ee; spacing: 8px; }
QCheckBox:disabled, QRadioButton:disabled { color: #6b7280; }

QTreeView, QListView, QTableView, QTreeWidget, QListWidget, QTableWidget {
  background: #15181e; alternate-background-color: #181b22; border: 1px solid #262b36; border-radius: 8px;
  color: #e3e7ee; selection-background-color: #1b2a45; selection-color: #e3e7ee; outline: 0; }
QHeaderView { background: transparent; border: none; }
QHeaderView::section { background: #181b22; color: #9aa3b2; border: none; border-bottom: 1px solid #262b36; border-right: 1px solid #1f232c; padding: 5px 8px; font-weight: 600; }

QTabWidget::pane { border: 1px solid #262b36; border-radius: 10px; background: #111318; top: -1px; }
QTabBar::tab { background: transparent; color: #9aa3b2; border: none; border-radius: 8px; padding: 6px 14px; margin: 0 4px 6px 0; }
QTabBar::tab:selected { background: #1b2a45; color: #e3e7ee; }
QTabBar::tab:hover:!selected { color: #e3e7ee; }

QScrollBar:vertical { background: transparent; width: 10px; margin: 2px 2px 2px 0; border: none; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 0 2px 2px 2px; border: none; }
QScrollBar::handle:vertical { background: #353c4c; border-radius: 4px; min-height: 28px; margin: 0 1px; }
QScrollBar::handle:horizontal { background: #353c4c; border-radius: 4px; min-width: 28px; margin: 1px 0; }
QScrollBar::handle:hover, QScrollBar::handle:pressed { background: #4c8dff; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; border: none; background: none; }
QScrollBar::add-page, QScrollBar::sub-page { background: none; }
QAbstractScrollArea::corner { background: transparent; }

QMenuBar { background: #111318; color: #c3c9d4; padding: 2px 6px; border: none; }
QMenuBar::item { background: transparent; padding: 5px 10px; border-radius: 6px; }
QMenuBar::item:selected, QMenuBar::item:pressed { background: #1a1d25; color: #e3e7ee; }
QMenu { background: #181b22; border: 1px solid #262b36; border-radius: 8px; padding: 4px; color: #e3e7ee; }
QMenu::item { padding: 6px 24px 6px 12px; border-radius: 6px; background: transparent; }
QMenu::item:selected { background: #1b2a45; }
QMenu::item:disabled { color: #6b7280; }
QMenu::separator { height: 1px; background: #262b36; margin: 4px 8px; }

QToolTip { background: #1d212b; color: #e3e7ee; border: 1px solid #2a3040; border-radius: 6px; padding: 4px 8px; }

QMainWindow, QMainWindow > QWidget { background: #111318; }
QStatusBar { background: #111318; border: none; color: #9aa3b2; }
QStatusBar::item { border: none; }
QStatusBar QLabel { color: #9aa3b2; }
QProgressBar { background: #232836; border: none; border-radius: 4px; color: #e3e7ee; text-align: center; min-height: 14px; }
QProgressBar::chunk { background: #4c8dff; border-radius: 4px; }

/* scroll areas inside cards/dialogs take the colour of what they sit on */
QGroupBox QScrollArea, QGroupBox QScrollArea > QWidget > QWidget, QDialog QScrollArea, QDialog QScrollArea > QWidget > QWidget,
QGroupBox QStackedWidget, QGroupBox QStackedWidget > QWidget { background: transparent; border: none; }
QDialog QScrollArea { background: transparent; border: none; }

QSplitter::handle { background: transparent; }
QSplitter::handle:hover { background: #262b36; }
)"));
}

}
