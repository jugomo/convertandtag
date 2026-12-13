#pragma once

#include <QStyledItemDelegate>

// Dibuja una barra de progreso en la celda mientras el valor de ProgressRole
// esté entre 0 y 99; en otro caso pinta el texto normal.
class ProgressDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    static constexpr int ProgressRole = Qt::UserRole + 100;

    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;
};
