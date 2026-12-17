#pragma once

#include "common/common_pch.h"

#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <functional>

namespace mtx::gui::Util {

// WsQ: markers put right after the code in the destination file name, e.g.
// "source name contains 'uncensored'" → "CODE [U] - title"
struct WsQMarkerRule {
  QString m_contains; // comma separated, whole words, * as wildcard, case-insensitive
  QString m_marker;   // e.g. "[U]"
};

QList<WsQMarkerRule> wsqMarkerRules();
void setWsQMarkerRules(QList<WsQMarkerRule> const &rules);

QRegularExpression const &wsqCodeRE();

bool wsqMarkerRuleMatches(WsQMarkerRule const &rule, QString const &fileName);
QStringList wsqMarkersForFileNames(QList<WsQMarkerRule> const &rules, QStringList const &fileNames);

// "CODE - rest" + {"[S]", "[U]"} → "CODE [S] [U] - rest"; unchanged if there is no code or no marker.
// Markers that are already there are not repeated; "toDrop" lists markers to remove after the code.
QString wsqInsertMarkersAfterCode(QString const &baseName, QStringList const &markers, QStringList const &toDrop = {});

// page for the preferences dialog
QWidget *createWsQMarkerRulesPage(QWidget *parent, std::function<void()> &saveFunction);

}
