#include "ProgressDelegate.h"

#include <QApplication>
#include <QPainter>

#include <algorithm>

void ProgressDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                             const QModelIndex &index) const
{
    const QVariant v = index.data(ProgressRole);
    if (!v.isValid() || v.toInt() < 0 || v.toInt() >= 100) {
        QStyledItemDelegate::paint(painter, option, index);
        return;
    }

    // Fondo de selección, si lo hay.
    QStyleOptionViewItem bg = option;
    initStyleOption(&bg, index);
    bg.text.clear();
    const QWidget *w = option.widget;
    QStyle *style = w ? w->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &bg, painter, w);

    // Dibujada a mano: el estilo nativo de macOS anima las barras de progreso
    // y deja restos al pintarlas dentro de una vista de elementos.
    const QRectF track = QRectF(option.rect).adjusted(4, option.rect.height() / 2.0 - 7,
                                                      -4, -(option.rect.height() / 2.0 - 7));
    const qreal radius = track.height() / 2;
    QColor trackColor = option.palette.color(QPalette::Text);
    trackColor.setAlphaF(0.12f);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(trackColor);
    painter->drawRoundedRect(track, radius, radius);

    const int pct = v.toInt();
    if (pct > 0) {
        QRectF fill = track;
        fill.setWidth(std::max(track.height(), track.width() * pct / 100.0));
        painter->setBrush(option.palette.color(QPalette::Highlight));
        painter->drawRoundedRect(fill, radius, radius);
    }

    QFont f = option.font;
    f.setPointSizeF(f.pointSizeF() * 0.85);
    painter->setFont(f);
    painter->setPen(option.palette.color(QPalette::Text));
    painter->drawText(track, Qt::AlignCenter, QStringLiteral("%1 %").arg(pct));
    painter->restore();
}
