#include "common/common_pch.h"

#include <QHash>
#include <QPainter>
#include <QPainterPath>

#include "common/qt.h"
#include "mkvtoolnix-gui/util/wsq_flags.h"

namespace mtx::gui::Util {

namespace {

struct Stripes {
  bool vertical{};
  QList<QColor> colors;
  QList<double> weights;
};

QHash<QString, Stripes> const &
stripeFlags() {
  auto c = [](char const *name) { return QColor{QString::fromLatin1(name)}; };
  static QHash<QString, Stripes> const s_flags{
    { u"pl"_s, { false, { c("#ffffff"), c("#dc143c") },               {} } },
    { u"de"_s, { false, { c("#111111"), c("#dd0000"), c("#ffce00") }, {} } },
    { u"ru"_s, { false, { c("#ffffff"), c("#0039a6"), c("#d52b1e") }, {} } },
    { u"uk"_s, { false, { c("#0057b7"), c("#ffd700") },               {} } },
    { u"nl"_s, { false, { c("#ae1c28"), c("#ffffff"), c("#21468b") }, {} } },
    { u"hu"_s, { false, { c("#ce2939"), c("#ffffff"), c("#477050") }, {} } },
    { u"bg"_s, { false, { c("#ffffff"), c("#00966e"), c("#d62612") }, {} } },
    { u"lt"_s, { false, { c("#fdb913"), c("#006a44"), c("#c1272d") }, {} } },
    { u"et"_s, { false, { c("#0072ce"), c("#111111"), c("#ffffff") }, {} } },
    { u"id"_s, { false, { c("#ff0000"), c("#ffffff") },               {} } },
    { u"es"_s, { false, { c("#aa151b"), c("#f1bf00"), c("#aa151b") }, { 1, 2, 1 } } },
    { u"lv"_s, { false, { c("#9e3039"), c("#ffffff"), c("#9e3039") }, { 2, 1, 2 } } },
    { u"th"_s, { false, { c("#a51931"), c("#f4f5f8"), c("#2d2a4a"), c("#f4f5f8"), c("#a51931") }, { 1, 1, 2, 1, 1 } } },
    { u"fr"_s, { true,  { c("#0055a4"), c("#ffffff"), c("#ef4135") }, {} } },
    { u"it"_s, { true,  { c("#009246"), c("#ffffff"), c("#ce2b37") }, {} } },
    { u"ro"_s, { true,  { c("#002b7f"), c("#fcd116"), c("#ce1126") }, {} } },
  };
  return s_flags;
}

QString
normalizedCode(QString const &code) {
  static QHash<QString, QString> const s_threeToTwo{
    { u"pol"_s, u"pl"_s }, { u"ger"_s, u"de"_s }, { u"deu"_s, u"de"_s }, { u"rus"_s, u"ru"_s }, { u"ukr"_s, u"uk"_s }, { u"dut"_s, u"nl"_s },
    { u"nld"_s, u"nl"_s }, { u"hun"_s, u"hu"_s }, { u"bul"_s, u"bg"_s }, { u"lit"_s, u"lt"_s }, { u"est"_s, u"et"_s }, { u"ind"_s, u"id"_s },
    { u"spa"_s, u"es"_s }, { u"lav"_s, u"lv"_s }, { u"tha"_s, u"th"_s }, { u"fre"_s, u"fr"_s }, { u"fra"_s, u"fr"_s }, { u"ita"_s, u"it"_s },
    { u"rum"_s, u"ro"_s }, { u"ron"_s, u"ro"_s }, { u"eng"_s, u"en"_s }, { u"jpn"_s, u"ja"_s }, { u"cze"_s, u"cs"_s }, { u"ces"_s, u"cs"_s },
    { u"chi"_s, u"zh"_s }, { u"zho"_s, u"zh"_s }, { u"swe"_s, u"sv"_s }, { u"fin"_s, u"fi"_s }, { u"dan"_s, u"da"_s },
  };
  auto lower = code.toLower();
  return s_threeToTwo.value(lower, lower);
}

void
drawCross(QPainter &painter,
          QRectF const &r,
          double centerX,
          double thickness,
          QColor const &color) {
  painter.fillRect(QRectF{r.left() + centerX * r.width() - thickness / 2, r.top(), thickness, r.height()}, color);
  painter.fillRect(QRectF{r.left(), r.center().y() - thickness / 2, r.width(), thickness}, color);
}

bool
drawFlag(QPainter &painter,
         QRectF const &r,
         QString const &code) {
  auto h = r.height();
  auto w = r.width();

  auto stripes = stripeFlags().constFind(code);
  if (stripes != stripeFlags().constEnd()) {
    auto total = 0.0;
    for (auto idx = 0; idx < stripes->colors.size(); ++idx)
      total += stripes->weights.value(idx, 1);
    auto done = 0.0;
    for (auto idx = 0; idx < stripes->colors.size(); ++idx) {
      auto from = done / total;
      done     += stripes->weights.value(idx, 1);
      auto to   = done / total;
      painter.fillRect(stripes->vertical ? QRectF{r.left() + from * w, r.top(), (to - from) * w, h} : QRectF{r.left(), r.top() + from * h, w, (to - from) * h}, stripes->colors[idx]);
    }
    return true;
  }

  if (code == u"ja"_s) {
    painter.fillRect(r, Qt::white);
    painter.setBrush(QColor{u"#bc002d"_s});
    painter.drawEllipse(r.center(), h * 0.3, h * 0.3);
    return true;
  }

  if (code == u"cs"_s) {
    painter.fillRect(r, Qt::white);
    painter.fillRect(QRectF{r.left(), r.center().y(), w, h / 2}, QColor{u"#d7141a"_s});
    QPainterPath wedge;
    wedge.moveTo(r.topLeft());
    wedge.lineTo(r.center());
    wedge.lineTo(r.bottomLeft());
    wedge.closeSubpath();
    painter.fillPath(wedge, QColor{u"#11457e"_s});
    return true;
  }

  if (code == u"en"_s) {
    painter.fillRect(r, QColor{u"#012169"_s});
    painter.setPen(QPen{Qt::white, h * 0.22});
    painter.drawLine(r.topLeft(), r.bottomRight());
    painter.drawLine(r.topRight(), r.bottomLeft());
    painter.setPen(QPen{QColor{u"#c8102e"_s}, h * 0.08});
    painter.drawLine(r.topLeft(), r.bottomRight());
    painter.drawLine(r.topRight(), r.bottomLeft());
    painter.setPen(Qt::NoPen);
    drawCross(painter, r, 0.5, h * 0.36, Qt::white);
    drawCross(painter, r, 0.5, h * 0.2,  QColor{u"#c8102e"_s});
    return true;
  }

  if (code == u"zh"_s) {
    painter.fillRect(r, QColor{u"#de2910"_s});
    QPainterPath star;
    auto center = QPointF{r.left() + w * 0.24, r.top() + h * 0.36};
    for (auto idx = 0; idx < 10; ++idx) {
      auto radius = h * (idx % 2 ? 0.1 : 0.25);
      auto angle  = -M_PI / 2 + idx * M_PI / 5;
      auto point  = center + QPointF{std::cos(angle) * radius, std::sin(angle) * radius};
      if (idx)
        star.lineTo(point);
      else
        star.moveTo(point);
    }
    star.closeSubpath();
    painter.fillPath(star, QColor{u"#ffde00"_s});
    return true;
  }

  if (code == u"sv"_s) {
    painter.fillRect(r, QColor{u"#006aa7"_s});
    drawCross(painter, r, 0.36, h * 0.2, QColor{u"#fecc02"_s});
    return true;
  }

  if (code == u"fi"_s) {
    painter.fillRect(r, Qt::white);
    drawCross(painter, r, 0.36, h * 0.27, QColor{u"#002f6c"_s});
    return true;
  }

  if (code == u"da"_s) {
    painter.fillRect(r, QColor{u"#c8102e"_s});
    drawCross(painter, r, 0.36, h * 0.15, Qt::white);
    return true;
  }

  return false;
}

} // anonymous namespace

QPixmap
wsqLanguageFlag(QString const &code,
                QSize const &size,
                qreal devicePixelRatio) {
  QPixmap pixmap{size * devicePixelRatio};
  pixmap.setDevicePixelRatio(devicePixelRatio);
  pixmap.fill(Qt::transparent);

  QPainter painter{&pixmap};
  painter.setRenderHint(QPainter::Antialiasing);
  painter.setPen(Qt::NoPen);

  auto r = QRectF{QPointF{0, 0}, QSizeF{size}};
  QPainterPath clip;
  clip.addRoundedRect(r, 2.5, 2.5);
  painter.setClipPath(clip);

  if (drawFlag(painter, r, normalizedCode(code)))
    return pixmap;

  painter.fillRect(r, QColor{u"#3a4254"_s});
  auto font = painter.font();
  auto text = code.toLower() == u"und"_s ? u"?"_s : code.toUpper();
  font.setBold(true);
  font.setPixelSize(text.size() > 2 ? size.height() * 0.6 : size.height() * 0.8);
  painter.setFont(font);
  painter.setPen(QColor{u"#e3e7ee"_s});
  painter.drawText(r, Qt::AlignCenter, text);

  return pixmap;
}

}
