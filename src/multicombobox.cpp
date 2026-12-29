#include "multicombobox.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QTimer>

namespace
{
class MultiCheckDelegate : public QStyledItemDelegate
{
public:
    explicit MultiCheckDelegate(QObject *parent = nullptr) : QStyledItemDelegate(parent) {}

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QSize s = QStyledItemDelegate::sizeHint(option, index);
        s.setHeight(qMax(s.height(), 34));
        s.setWidth(s.width() + 26);
        return s;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        QColor accent = qApp->property("miuixAccent").value<QColor>();
        if(!accent.isValid())
            accent = QColor("#3482FF");
        const bool dark = qApp->property("miuixDark").toBool();
        const bool enabled = option.state & QStyle::State_Enabled;
        const bool selected = option.state & QStyle::State_Selected;
        const bool hover = option.state & QStyle::State_MouseOver;

        // Same rounded pill highlight as MiuixItemDelegate (standard combo popup).
        const QRect r = option.rect.adjusted(4, 2, -4, -2);
        if(selected)
        {
            QColor c = accent;
            c.setAlpha(dark ? 72 : 40);
            painter->setPen(Qt::NoPen);
            painter->setBrush(c);
            painter->drawRoundedRect(r, 10, 10);
        }
        else if(hover)
        {
            painter->setPen(Qt::NoPen);
            painter->setBrush(dark ? QColor(255, 255, 255, 22) : QColor(0, 0, 0, 12));
            painter->drawRoundedRect(r, 10, 10);
        }

        // Check box
        const bool checked = index.data(Qt::CheckStateRole).toInt() == Qt::Checked;
        const int boxSize = 16;
        const QRect box(r.left() + 11, r.center().y() - boxSize / 2 + 1, boxSize, boxSize);
        const QColor outline = dark ? QColor(255, 255, 255, 104) : QColor(143, 152, 172);
        painter->setPen(QPen(checked ? accent : outline, 1.5));
        painter->setBrush(checked ? accent : QColor(0, 0, 0, 0));
        painter->drawRoundedRect(box, 5, 5);
        if(checked)
        {
            QPen pen(QColor("#FFFFFF"), 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            painter->setPen(pen);
            const QPointF p1(box.left() + 4.0, box.center().y() + 1.0);
            const QPointF p2(box.left() + 6.8, box.center().y() + 3.8);
            const QPointF p3(box.left() + 11.8, box.center().y() - 3.2);
            painter->drawPolyline(QPolygonF() << p1 << p2 << p3);
        }

        QColor text = dark ? QColor("#F2F3F7") : QColor("#1F2329");
        if(!enabled)
            text = dark ? QColor("#6E7382") : QColor("#B4B8C4");
        else if(selected)
            text = dark ? accent.lighter(135) : accent.darker(115);
        const QRect textRect = r.adjusted(boxSize + 21, 0, -10, 0);
        const QString label = index.data(Qt::DisplayRole).toString();
        QFont f = option.font;
        painter->setFont(f);
        painter->setPen(text);
        QFontMetrics fm(f);
        painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                          fm.elidedText(label, Qt::ElideRight, textRect.width()));
        painter->restore();
    }
};
} // namespace

MultiSelectComboBox::MultiSelectComboBox(QWidget *parent)
    : QComboBox(parent)
{
    m_model = new QStandardItemModel(this);
    setModel(m_model);
    setEditable(true);
    if(lineEdit())
    {
        lineEdit()->setReadOnly(true);
        lineEdit()->setFocusPolicy(Qt::NoFocus);
        lineEdit()->setCursor(Qt::ArrowCursor);
        lineEdit()->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    }
    setInsertPolicy(QComboBox::NoInsert);
    setMaxVisibleItems(12);
    view()->viewport()->installEventFilter(this);
    view()->viewport()->setMouseTracking(true);
    // Arrow keys / mouse presses may move QComboBox's current index; keep the
    // display text showing all checked fields instead of a single item.
    connect(this, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int)
    {
        if(!m_updating)
            updateDisplayText();
    });
}

void MultiSelectComboBox::setItems(const QStringList &items, const QStringList &selected)
{
    m_updating = true;
    m_model->clear();
    for(const QString &name : items)
    {
        QStandardItem *item = new QStandardItem(name);
        item->setEditable(false);
        item->setCheckable(true);
        item->setData(Qt::Unchecked, Qt::CheckStateRole);
        m_model->appendRow(item);
    }
    m_updating = false;
    QStringList wanted = selected;
    if(wanted.isEmpty() && !items.isEmpty())
        wanted << items.first();
    setSelectedItems(wanted);
}

QStringList MultiSelectComboBox::items() const
{
    QStringList list;
    for(int r = 0; r < m_model->rowCount(); ++r)
        list << m_model->item(r)->text();
    return list;
}

QStringList MultiSelectComboBox::selectedItems() const
{
    QStringList list;
    for(int r = 0; r < m_model->rowCount(); ++r)
    {
        QStandardItem *item = m_model->item(r);
        if(item && item->checkState() == Qt::Checked)
            list << item->text();
    }
    return list;
}

void MultiSelectComboBox::setSelectedItems(const QStringList &selected)
{
    m_updating = true;
    for(int r = 0; r < m_model->rowCount(); ++r)
    {
        QStandardItem *item = m_model->item(r);
        if(item)
            item->setCheckState(selected.contains(item->text()) ? Qt::Checked : Qt::Unchecked);
    }
    m_updating = false;
    updateDisplayText();
}

QString MultiSelectComboBox::currentText() const
{
    return selectedItems().join(QStringLiteral(", "));
}

void MultiSelectComboBox::updateDisplayText()
{
    const QStringList selected = selectedItems();
    const QString text = selected.isEmpty() ? tr("Select fields...") : selected.join(QStringLiteral(", "));
    if(lineEdit())
    {
        QSignalBlocker blocker(lineEdit());
        lineEdit()->setText(text);
        lineEdit()->setToolTip(selected.join(QStringLiteral(", ")));
    }
    setToolTip(selected.join(QStringLiteral(", ")));
}

void MultiSelectComboBox::showPopup()
{
    view()->setItemDelegate(new MultiCheckDelegate(view()));
    m_ignoreHide = false;
    QComboBox::showPopup();
    // Mirror the rounded translucent card of the standard Miuix combo popup.
    if(QAbstractItemView *v = view())
    {
        v->setAttribute(Qt::WA_TranslucentBackground, true);
        v->viewport()->setAutoFillBackground(false);
        v->viewport()->setAttribute(Qt::WA_TranslucentBackground, true);
        if(QWidget *popup = v->window())
        {
            const bool dark = qApp->property("miuixDark").toBool();
            const QString bg = dark ? "rgba(48,48,59,0.985)" : "rgba(255,255,255,0.985)";
            const QString bd = dark ? "rgba(255,255,255,0.18)" : "rgba(20,35,70,0.16)";
            popup->setAttribute(Qt::WA_TranslucentBackground, true);
            popup->setStyleSheet(QString("QComboBoxPrivateContainer { background-color: %1; border: 1px solid %2; border-radius: 16px; }").arg(bg, bd));
            if(popup->width() < width())
                popup->setMinimumWidth(width());
        }
    }
}

void MultiSelectComboBox::hidePopup()
{
    // Clicking an item asks the popup to close; suppress that request so the
    // user can check several entries in one go. Clicks outside the list still
    // reach QComboBox::hidePopup() normally.
    if(m_ignoreHide)
    {
        m_ignoreHide = false;
        return;
    }
    QComboBox::hidePopup();
}

bool MultiSelectComboBox::eventFilter(QObject *watched, QEvent *event)
{
    if(watched == view()->viewport() && !m_updating)
    {
        if(event->type() == QEvent::MouseButtonPress)
        {
            QMouseEvent *me = static_cast<QMouseEvent *>(event);
            if(me->button() == Qt::LeftButton)
                m_ignoreHide = true;
        }
        else if(event->type() == QEvent::MouseButtonRelease)
        {
            QMouseEvent *me = static_cast<QMouseEvent *>(event);
            if(me->button() == Qt::LeftButton)
            {
                const QModelIndex idx = view()->indexAt(me->pos());
                if(idx.isValid())
                {
                    QStandardItem *item = m_model->itemFromIndex(idx);
                    if(item)
                    {
                        item->setCheckState(item->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
                        updateDisplayText();
                        emit selectionChanged();
                    }
                }
                // Keep the "do not close" request active for any handler that
                // runs later in this same event dispatch, then clear it so the
                // next outside click can close the popup normally.
                QTimer::singleShot(0, this, [this]() { m_ignoreHide = false; });
                // Consume the release so the popup stays open for multi-select.
                return true;
            }
        }
        else if(event->type() == QEvent::MouseButtonDblClick)
        {
            return true;
        }
    }
    return QComboBox::eventFilter(watched, event);
}
