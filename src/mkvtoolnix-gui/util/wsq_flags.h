#pragma once

#include "common/common_pch.h"

#include <QPixmap>
#include <QSize>
#include <QString>

namespace mtx::gui::Util {

// WsQ: small flag for a language (ISO 639 code, 2 or 3 letters); languages without a drawn flag
// get a neutral chip with their code
QPixmap wsqLanguageFlag(QString const &code, QSize const &size, qreal devicePixelRatio);

}
