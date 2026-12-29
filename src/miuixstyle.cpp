#include "miuixstyle.h"

#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QEvent>
#include <QFile>
#include <QFrame>
#include <QImage>
#include <QPainter>
#include <QPointer>
#include <QProxyStyle>
#include <QSettings>
#include <QStyleFactory>
#include <QScreen>
#include <QGuiApplication>
#include <QLayout>
#include <QLineEdit>
#include <QScrollBar>
#include <QTimer>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>
#include <QTextStream>
#include <QVariant>
#include <QtMath>
#include <cmath>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace
{
QColor colorFromRgbF(double r, double g, double b)
{
    QColor c;
    c.setRgbF(qBound(0.0, r, 1.0), qBound(0.0, g, 1.0), qBound(0.0, b, 1.0));
    return c;
}

QColor blend(const QColor &a, const QColor &b, double t)
{
    return colorFromRgbF(a.redF() * (1.0 - t) + b.redF() * t,
                         a.greenF() * (1.0 - t) + b.greenF() * t,
                         a.blueF() * (1.0 - t) + b.blueF() * t);
}

// Material-style tonal palette: keep the source hue, reduce chroma for
// neutral/container roles and set an HSL "tone" (0..1) instead of
// arbitrary lighter()/darker() steps.
QColor materialTone(const QColor &seed, double tone, double satScale)
{
    qreal h = 0, s = 0, l = 0;
    seed.getHslF(&h, &s, &l);
    if(h < 0)
        h = 0;
    QColor c;
    c.setHslF(h, qBound(0.0, s * satScale, 1.0), qBound(0.0, tone, 1.0));
    return c;
}

double relativeLuminance(const QColor &c)
{
    auto chan = [](double v)
    {
        return (v <= 0.03928) ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * chan(c.redF()) + 0.7152 * chan(c.greenF()) + 0.0722 * chan(c.blueF());
}

double contrastRatio(const QColor &a, const QColor &b)
{
    const double la = relativeLuminance(a);
    const double lb = relativeLuminance(b);
    return (qMax(la, lb) + 0.05) / (qMin(la, lb) + 0.05);
}

QColor onColor(const QColor &bg)
{
    // "On" colors are chosen by contrast, not by a fixed luminance threshold.
    const QColor light("#FFFFFF");
    const QColor dark("#141820");
    return (contrastRatio(bg, light) >= contrastRatio(bg, dark)) ? light : dark;
}

class MiuixProxyStyle : public QProxyStyle
{
public:
    explicit MiuixProxyStyle(QStyle *base) : QProxyStyle(base) {}

    int styleHint(StyleHint hint, const QStyleOption *option = nullptr, const QWidget *widget = nullptr,
                  QStyleHintReturn *returnData = nullptr) const override
    {
        // Use the regular list popup (with a scroll bar) instead of the
        // Fusion "menu" popup, whose full-width arrow scrollers clash with
        // the Miuix rounded card.
        if(hint == QStyle::SH_ComboBox_Popup)
            return 0;
        return QProxyStyle::styleHint(hint, option, widget, returnData);
    }
};

class MiuixItemDelegate : public QStyledItemDelegate
{
public:
    explicit MiuixItemDelegate(QObject *parent = nullptr) : QStyledItemDelegate(parent) {}

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QSize s = QStyledItemDelegate::sizeHint(option, index);
        s.setHeight(qMax(s.height(), 34));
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

        const QRect r = option.rect.adjusted(3, 2, -3, -2);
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

        QColor text = dark ? QColor("#F2F3F7") : QColor("#1F2329");
        if(!enabled)
            text = dark ? QColor("#6E7382") : QColor("#B4B8C4");
        else if(selected)
            text = dark ? accent.lighter(135) : accent.darker(115);

        const QRect textRect = r.adjusted(11, 0, -10, 0);
        const int flags = Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine;
        QString textStr = index.data(Qt::DisplayRole).toString();
        QFont f = option.font;
        painter->setFont(f);
        painter->setPen(text);
        QFontMetrics fm(f);
        painter->drawText(textRect, flags, fm.elidedText(textStr, Qt::ElideRight, textRect.width()));

        painter->restore();
    }
};

class MiuixEventFilter : public QObject
{
public:
    explicit MiuixEventFilter(QObject *parent = nullptr) : QObject(parent) {}

    static void ensureMiuixDelegate(QAbstractItemView *v)
    {
        if(!v)
            return;
        // Qt may replace the view delegate while creating the popup container
        // (notably for editable combo boxes), so verify the actual delegate
        // type instead of trusting a one-shot flag.
        if(dynamic_cast<MiuixItemDelegate *>(v->itemDelegate()) == nullptr)
            v->setItemDelegate(new MiuixItemDelegate(v));
        v->setMouseTracking(true);
    }

    static void styleComboPopup(QWidget *w, bool initialPolish)
    {
        if(!w)
            return;
        if(initialPolish)
        {
            w->setWindowFlags(Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
            w->setAttribute(Qt::WA_NoSystemBackground, true);
            w->setAttribute(Qt::WA_StyledBackground, true);
        }
        w->setAttribute(Qt::WA_TranslucentBackground, true);
        const bool dark = qApp->property("miuixDark").toBool();
        const QString bg = dark ? "#30303B" : "#FFFFFF";
        const QString sheet = QString("QComboBoxPrivateContainer { background-color: %1; border: none; border-radius: 16px; }").arg(bg);
        if(w->styleSheet() != sheet)
            w->setStyleSheet(sheet);
        const QList<QAbstractItemView *> views = w->findChildren<QAbstractItemView *>();
        const QString barSheet = dark
            ? "QScrollBar:vertical { background: transparent; width: 8px; margin: 6px 3px 6px 0; }"
              "QScrollBar::handle:vertical { background-color: rgba(255,255,255,0.30); border-radius: 3px; min-height: 26px; }"
              "QScrollBar::handle:vertical:hover { background-color: rgba(255,255,255,0.46); }"
              "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; width: 0; background: transparent; border: none; }"
              "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"
            : "QScrollBar:vertical { background: transparent; width: 8px; margin: 6px 3px 6px 0; }"
              "QScrollBar::handle:vertical { background-color: rgba(20,35,70,0.28); border-radius: 3px; min-height: 26px; }"
              "QScrollBar::handle:vertical:hover { background-color: rgba(20,35,70,0.42); }"
              "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; width: 0; background: transparent; border: none; }"
              "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }";
        for(QAbstractItemView *v : views)
        {
            ensureMiuixDelegate(v);
            v->setFrameShape(QFrame::NoFrame);
            v->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            v->setAttribute(Qt::WA_TranslucentBackground, true);
            if(QScrollBar *bar = v->verticalScrollBar())
            {
                if(bar->styleSheet() != barSheet)
                    bar->setStyleSheet(barSheet);
            }
            if(v->viewport())
            {
                v->viewport()->setAutoFillBackground(false);
                v->viewport()->setAttribute(Qt::WA_TranslucentBackground, true);
            }
        }
        // The Fusion style adds full-width arrow scrollers for long lists;
        // hide them and let the view fill the whole rounded card instead.
        for(QWidget *ch : w->findChildren<QWidget *>())
        {
            if(QByteArray(ch->metaObject()->className()) == "QComboBoxPrivateScroller" && ch->isVisible())
                ch->hide();
        }
        if(QLayout *lay = w->layout())
        {
            if(lay->contentsMargins() != QMargins(0, 0, 0, 0))
                lay->setContentsMargins(0, 0, 0, 0);
        }
    }

    static void placeComboPopup(QComboBox *combo, QWidget *w)
    {
        if(!combo || !w)
            return;
        const QRect comboGlobal(combo->mapToGlobal(QPoint(0, 0)), combo->size());
        QScreen *screen = QGuiApplication::screenAt(comboGlobal.center());
        if(!screen)
            screen = QGuiApplication::primaryScreen();
        if(!screen)
            return;
        const QRect avail = screen->availableGeometry();

        QAbstractItemView *view = w->findChild<QAbstractItemView *>();
        ensureMiuixDelegate(view);
        const int rows = combo->count();
        int rowH = 34;
        if(view && view->model() && rows > 0)
        {
            const int hint = view->sizeHintForRow(0);
            if(hint > 0)
                rowH = qMax(hint, 24);
        }
        else if(rows > 0)
        {
            const QFontMetrics fm(combo->font());
            rowH = qMax(24, fm.height() + 14);
        }
        // View padding (6px top + 6px bottom) and 1px border on each side.
        const int extra = 14;
        const int visibleRows = qMin(rows, 12);
        int desiredH = qMax(rowH, visibleRows * rowH + extra);
        int popupW = qMax(w->width(), comboGlobal.width());
        popupW = qMin(popupW, avail.width());

        const int gap = 4;
        const int belowY = comboGlobal.y() + comboGlobal.height() + gap;
        const int spaceBelow = avail.bottom() - belowY + 1;
        const int spaceAbove = comboGlobal.y() - gap - avail.top();
        int y = belowY;
        int popupH = desiredH;
        if(desiredH <= spaceBelow)
        {
            y = belowY;
        }
        else if(desiredH <= spaceAbove)
        {
            y = comboGlobal.y() - gap - desiredH;
        }
        else if(spaceAbove > spaceBelow)
        {
            popupH = qBound(rowH + extra, spaceAbove, desiredH);
            y = comboGlobal.y() - gap - popupH;
        }
        else
        {
            popupH = qBound(rowH + extra, spaceBelow, desiredH);
            y = belowY;
        }
        int x = comboGlobal.x();
        if(x + popupW > avail.right() + 1)
            x = avail.right() + 1 - popupW;
        if(x < avail.left())
            x = avail.left();
        if(y < avail.top())
            y = avail.top();
        w->setGeometry(x, y, popupW, popupH);
    }

    static void paintComboPopup(QWidget *w)
    {
        if(!w)
            return;
        const bool dark = qApp->property("miuixDark").toBool();
        const QColor bg = dark ? QColor("#30303B") : QColor("#FFFFFF");
        const QColor bd = dark ? QColor(255, 255, 255, 46) : QColor(20, 35, 70, 41);
        QPainter p(w);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(w->rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        p.setPen(QPen(bd, 1.0));
        p.setBrush(bg);
        p.drawRoundedRect(r, 16, 16);
    }

    bool eventFilter(QObject *obj, QEvent *event) override
    {
        if(event->type() == QEvent::Wheel)
        {
            // Mouse wheel must never edit values by accident: hovering over a
            // spin box / combo box (or the line edit embedded in one) while
            // scrolling the page used to change its value. Swallow those wheel
            // events; scrolling inside an open combo popup list still works
            // because that list is a plain item view, not a combo/spin box.
            QWidget *w = qobject_cast<QWidget *>(obj);
            if(w)
            {
                bool block = w->inherits("QComboBox") || w->inherits("QAbstractSpinBox");
                if(!block && w->inherits("QLineEdit"))
                {
                    for(QWidget *p = w->parentWidget(); p; p = p->parentWidget())
                    {
                        if(p->inherits("QAbstractSpinBox"))
                        {
                            block = true;
                            break;
                        }
                        if(p->inherits("QComboBox"))
                            break; // editable combo: the combo itself blocks it
                    }
                }
                if(block)
                {
                    event->ignore();
                    return true;
                }
            }
        }
        if(event->type() == QEvent::Resize)
        {
            QWidget *rw = qobject_cast<QWidget *>(obj);
            if(rw && rw->inherits("QComboBoxPrivateContainer"))
            {
                QPointer<QWidget> safe(rw);
                QTimer::singleShot(0, rw, [safe]()
                {
                    if(!safe)
                        return;
                    for(QWidget *ch : safe->findChildren<QWidget *>())
                    {
                        if(QByteArray(ch->metaObject()->className()) == "QComboBoxPrivateScroller" && ch->isVisible())
                            ch->hide();
                    }
                    if(QLayout *lay = safe->layout())
                    {
                        if(lay->contentsMargins() != QMargins(0, 0, 0, 0))
                            lay->setContentsMargins(0, 0, 0, 0);
                    }
                });
            }
        }
        if(event->type() == QEvent::Paint)
        {
            QWidget *pw = qobject_cast<QWidget *>(obj);
            if(pw && pw->inherits("QComboBoxPrivateContainer"))
            {
                // The popup is a translucent window; paint the opaque rounded
                // card ourselves instead of relying on the container's
                // style-sheet background (which is not drawn reliably and
                // left the popup see-through).
                paintComboPopup(pw);
                return true;
            }
        }
        if(event->type() == QEvent::Polish)
        {
            QWidget *w = qobject_cast<QWidget *>(obj);
            if(w)
            {
                if(w->inherits("QComboBox"))
                {
                    QComboBox *combo = qobject_cast<QComboBox *>(w);
                    if(combo && combo->view())
                        ensureMiuixDelegate(combo->view());
                }
                // Make the combo popup a frameless translucent window so the
                // rounded corners of the styled item view are preserved.
                if(w->inherits("QComboBoxPrivateContainer"))
                {
                    styleComboPopup(w, true);
                }
                else if(w->inherits("QMenu"))
                {
                    w->setAttribute(Qt::WA_TranslucentBackground, true);
                    w->setWindowFlags(w->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
                }
            }
        }
        else if(event->type() == QEvent::Show || event->type() == QEvent::Polish)
        {
            QWidget *w = qobject_cast<QWidget *>(obj);
            if(w && w->inherits("QAbstractItemView"))
            {
                bool inComboPopup = false;
                for(QWidget *p = w->parentWidget(); p && p != w; p = p->parentWidget())
                {
                    if(p->inherits("QComboBox") || p->inherits("QComboBoxPrivateContainer"))
                    {
                        inComboPopup = true;
                        break;
                    }
                }
                if(!inComboPopup && w->window() && w->window()->inherits("QComboBoxPrivateContainer"))
                    inComboPopup = true;
                if(inComboPopup)
                {
                    QAbstractItemView *v = qobject_cast<QAbstractItemView *>(w);
                    ensureMiuixDelegate(v);
                    v->setFrameShape(QFrame::NoFrame);
                    v->setAttribute(Qt::WA_TranslucentBackground, true);
                    if(v->viewport())
                    {
                        v->viewport()->setAutoFillBackground(false);
                        v->viewport()->setAttribute(Qt::WA_TranslucentBackground, true);
                    }
                    return false;
                }
            }
            if(event->type() != QEvent::Show)
                return false;
            if(w && w->inherits("QComboBoxPrivateContainer"))
            {
                // Covers lazy-created views of editable combo boxes (e.g. the
                // encoding selector): apply the Miuix delegate and translucency
                // before measuring item heights so nothing gets clipped.
                styleComboPopup(w, false);
                if(QComboBox *combo = qobject_cast<QComboBox *>(w->parentWidget()))
                {
                    QPointer<QComboBox> safeCombo(combo);
                    QPointer<QWidget> safePopup(w);
                    auto place = [safeCombo, safePopup]()
                    {
                        if(safeCombo && safePopup)
                            placeComboPopup(safeCombo.data(), safePopup.data());
                    };
                    place();
                    QTimer::singleShot(0, w, place);
                }
            }
        }
        return false;
    }
};
} // namespace

namespace MiuixStyle
{
namespace
{
ColorScheme s_currentScheme;

QColor rotateHue(const QColor &c, double degrees)
{
    qreal h = 0, s = 0, l = 0;
    c.getHslF(&h, &s, &l);
    if(h < 0)
        h = 0;
    const double nh = std::fmod(h + degrees / 360.0 + 2.0, 1.0);
    QColor out;
    out.setHslF(nh, s, l);
    return out;
}

// Material tone roles: light/dark tones with reduced chroma for secondary,
// tertiary and neutral palettes.
QColor roleColor(const QColor &seed, bool dark, double lightTone, double darkTone,
                 double lightSat, double darkSat)
{
    return materialTone(seed, dark ? darkTone : lightTone, dark ? darkSat : lightSat);
}

QString rgbaOf(const QColor &c, double alpha)
{
    return QString("rgba(%1,%2,%3,%4)")
        .arg(c.red()).arg(c.green()).arg(c.blue()).arg(alpha, 0, 'f', 3);
}

QVector<QColor> normalizeSeeds(bool dark, const QVector<QColor> &input)
{
    QVector<QColor> seeds;
    for(const QColor &c : input)
        if(c.isValid())
            seeds.append(c);
    if(seeds.isEmpty())
        seeds.append(defaultAccent(dark));
    // Expressive schemes use five related hues; missing ones are generated by
    // harmonious hue rotations (analogous / triadic / neutral-variant).
    if(seeds.size() < 2) seeds.append(rotateHue(seeds.at(0), 48));
    if(seeds.size() < 3) seeds.append(rotateHue(seeds.at(0), 132));
    if(seeds.size() < 4) seeds.append(rotateHue(seeds.at(0), 18));
    if(seeds.size() < 5) seeds.append(rotateHue(seeds.at(2), 24));
    if(seeds.size() > 5)
        seeds.resize(5);
    return seeds;
}
} // namespace

QColor defaultAccent(bool dark)
{
    // Original Miuix / Material primary colors (no custom wallpaper color).
    return dark ? QColor("#3F8CFF") : QColor("#3482FF");
}

ColorScheme schemeFromSeeds(bool dark, const QVector<QColor> &rawSeeds)
{
    ColorScheme s;
    s.dark = dark;
    s.seeds = normalizeSeeds(dark, rawSeeds);
    const QColor &p = s.seeds[0];
    const QColor &sec = s.seeds[1];
    const QColor &ter = s.seeds[2];
    const QColor &neu = s.seeds[3];
    const QColor &nv = s.seeds[4];

    // Keep a chosen primary as-is when its tone is usable, otherwise normalize.
    qreal ph = 0, ps = 0, pl = 0;
    p.getHslF(&ph, &ps, &pl);
    s.primary = (pl < (dark ? 0.55 : 0.30) || pl > 0.90)
                    ? materialTone(p, dark ? 0.78 : 0.45, 0.85) : p;
    s.onPrimary = onColor(s.primary);
    s.primaryContainer = roleColor(p, dark, 0.90, 0.28, 0.78, 0.55);
    s.onPrimaryContainer = roleColor(p, dark, 0.15, 0.90, 0.62, 0.38);

    s.secondary = roleColor(sec, dark, 0.48, 0.75, 0.55, 0.48);
    s.onSecondary = onColor(s.secondary);
    s.secondaryContainer = roleColor(sec, dark, 0.91, 0.27, 0.52, 0.42);
    s.onSecondaryContainer = roleColor(sec, dark, 0.18, 0.90, 0.45, 0.30);

    s.tertiary = roleColor(ter, dark, 0.52, 0.76, 0.68, 0.55);
    s.onTertiary = onColor(s.tertiary);
    s.tertiaryContainer = roleColor(ter, dark, 0.90, 0.29, 0.62, 0.48);
    s.onTertiaryContainer = roleColor(ter, dark, 0.17, 0.90, 0.52, 0.32);

    s.surface = materialTone(neu, dark ? 0.105 : 0.975, 0.10);
    s.onSurface = materialTone(neu, dark ? 0.93 : 0.12, 0.12);
    s.onSurfaceVariant = materialTone(nv, dark ? 0.75 : 0.36, 0.20);
    s.outline = materialTone(nv, dark ? 0.62 : 0.58, 0.18);

    // Surfaces receive a different container tint per gradient stop so the
    // whole UI picks up several coordinated hues instead of one accent.
    if(dark)
    {
        s.bg0 = blend(materialTone(neu, 0.112, 0.14), s.secondaryContainer, 0.34);
        s.bg1 = blend(materialTone(nv, 0.075, 0.14), s.tertiaryContainer, 0.30);
        s.bg2 = blend(materialTone(neu, 0.042, 0.12), s.primaryContainer, 0.34);
    }
    else
    {
        s.bg0 = blend(materialTone(neu, 0.963, 0.12), s.secondaryContainer, 0.34);
        s.bg1 = blend(materialTone(nv, 0.928, 0.12), s.tertiaryContainer, 0.30);
        s.bg2 = blend(materialTone(neu, 0.892, 0.12), s.primaryContainer, 0.34);
    }

    // Material state layers (8% hover, 12% pressed) and disabled roles.
    s.accentHover = blend(s.primary, s.onPrimary, 0.08);
    s.accentPress = blend(s.primary, s.onPrimary, 0.12);
    s.accentDisabled = blend(s.surface, s.onSurface, dark ? 0.14 : 0.12);
    s.onAccentDisabled = blend(s.surface, s.onSurface, dark ? 0.42 : 0.38);

    s.accentSeries = {
        s.primary, s.tertiary, s.secondary,
        roleColor(p, dark, 0.38, 0.88, 0.88, 0.70),
        rotateHue(s.tertiary, 28), rotateHue(s.secondary, -32),
        roleColor(ter, dark, 0.34, 0.88, 0.80, 0.65),
        roleColor(sec, dark, 0.34, 0.86, 0.75, 0.60)
    };
    return s;
}

ColorScheme currentScheme()
{
    return s_currentScheme;
}

QVector<QColor> accentSeries()
{
    return s_currentScheme.accentSeries;
}

QColor surfaceColor(bool dark, const QColor &seed)
{
    return schemeFromSeeds(dark, {seed}).surface;
}

QColor onSurfaceColor(bool dark, const QColor &seed)
{
    return schemeFromSeeds(dark, {seed}).onSurface;
}

QColor onPrimaryColor(const QColor &primary)
{
    return onColor(primary);
}

QColor primaryContainerColor(bool dark, const QColor &seed)
{
    return schemeFromSeeds(dark, {seed}).primaryContainer;
}

QString buildStyleSheet(bool dark, const ColorScheme &scheme)
{
    s_currentScheme = scheme; // publish before any widget reads the palette
    const QString path = dark ? ":/miuix/miuix_dark.qss" : ":/miuix/miuix_light.qss";
    QFile f(path);
    QString css;
    if(f.open(QFile::ReadOnly | QFile::Text))
    {
        QTextStream ts(&f);
        css = ts.readAll();
    }
    auto rep = [&css](const char *token, const QColor &c)
    {
        css.replace(QLatin1String(token), c.name(QColor::HexRgb));
    };
    // Longer @ACCENT_*@ tokens must be replaced before @ACCENT@ itself.
    rep("@ACCENT_DISABLED@", scheme.accentDisabled);
    rep("@ACCENT_ON_DISABLED@", scheme.onAccentDisabled);
    rep("@ACCENT_HOVER@", scheme.accentHover);
    rep("@ACCENT_PRESS@", scheme.accentPress);
    rep("@ACCENT_SOFT_STRONG@", blend(scheme.primaryContainer, scheme.primary, dark ? 0.38 : 0.24));
    rep("@ACCENT_SOFT@", scheme.primaryContainer);
    rep("@ON_ACCENT@", scheme.onPrimary);
    rep("@ACCENT@", scheme.primary);

    rep("@SECONDARY@", scheme.secondary);
    rep("@ON_SECONDARY@", scheme.onSecondary);
    rep("@SECONDARY_CONTAINER@", scheme.secondaryContainer);
    rep("@ON_SECONDARY_CONTAINER@", scheme.onSecondaryContainer);
    rep("@TERTIARY@", scheme.tertiary);
    rep("@ON_TERTIARY@", scheme.onTertiary);
    rep("@TERTIARY_CONTAINER@", scheme.tertiaryContainer);
    rep("@ON_TERTIARY_CONTAINER@", scheme.onTertiaryContainer);
    rep("@SURFACE@", scheme.surface);
    rep("@ON_SURFACE@", scheme.onSurface);
    rep("@ON_SURFACE_VARIANT@", scheme.onSurfaceVariant);
    rep("@OUTLINE@", scheme.outline);
    rep("@BG0@", scheme.bg0);
    rep("@BG1@", scheme.bg1);
    rep("@BG2@", scheme.bg2);
    css.replace("@HINT_BG@", rgbaOf(scheme.primary, dark ? 0.16 : 0.09));
    css.replace("@HINT_BORDER@", rgbaOf(scheme.primary, dark ? 0.34 : 0.24));

    if(dark)
    {
        css.replace("@CHEVRON@", ":/miuix/icons/chevron-down-light.svg");
        css.replace("@CHEVRON_UP@", ":/miuix/icons/chevron-up-light.svg");
    }
    else
    {
        css.replace("@CHEVRON@", ":/miuix/icons/chevron-down-dark.svg");
        css.replace("@CHEVRON_UP@", ":/miuix/icons/chevron-up-dark.svg");
    }
    css.replace("@CHEVRON_DISABLED@", ":/miuix/icons/chevron-down-disabled.svg");
    css.replace("@CHECK@", ":/miuix/icons/check.svg");
    return css;
}

QString buildStyleSheet(bool dark, const QColor &accent)
{
    return buildStyleSheet(dark, schemeFromSeeds(dark, {accent}));
}

QVector<QColor> wallpaperPalette(QString *errorOut)
{
    QString path;
#ifdef Q_OS_WIN
    wchar_t buf[MAX_PATH * 2] = {0};
    if(SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH * 2, buf, 0))
        path = QString::fromWCharArray(buf);
    if(path.isEmpty())
    {
        QSettings reg("HKEY_CURRENT_USER\\Control Panel\\Desktop", QSettings::NativeFormat);
        path = reg.value("WallPaper", "").toString();
    }
#endif
    path = path.trimmed();
    if(path.isEmpty())
    {
        if(errorOut)
            *errorOut = QObject::tr("No desktop wallpaper path is available.");
        return QVector<QColor>();
    }
    QImage img(path);
    if(img.isNull())
    {
        if(errorOut)
            *errorOut = QObject::tr("Cannot read the current desktop wallpaper.\n(%1)").arg(path);
        return QVector<QColor>();
    }
    img = img.convertToFormat(QImage::Format_ARGB32);
    img = img.scaled(240, 240, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);

    struct Bucket
    {
        double score = 0.0;
        double r = 0.0, g = 0.0, b = 0.0;
    };
    const int bucketCount = 24;
    QVector<Bucket> buckets(bucketCount);
    for(int y = 0; y < img.height(); ++y)
    {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for(int x = 0; x < img.width(); ++x)
        {
            const QRgb px = line[x];
            if(qAlpha(px) < 16)
                continue;
            QColor c(px);
            qreal h = 0, s = 0, v = 0;
            c.getHsvF(&h, &s, &v);
            if(h < 0 || s < 0.16 || v < 0.12)
                continue;
            const double weight = (s * s) * (1.0 - qAbs(v - 0.62) * 0.75) + 0.005;
            const int idx = qBound(0, int(h * bucketCount), bucketCount - 1);
            Bucket &bk = buckets[idx];
            bk.score += weight;
            bk.r += c.redF() * weight;
            bk.g += c.greenF() * weight;
            bk.b += c.blueF() * weight;
        }
    }
    auto smoothedScore = [&](int i)
    {
        return buckets[i].score
               + 0.45 * buckets[(i + 1) % bucketCount].score
               + 0.45 * buckets[(i + bucketCount - 1) % bucketCount].score;
    };
    QVector<int> ranking;
    for(int i = 0; i < bucketCount; ++i)
        ranking.append(i);
    std::sort(ranking.begin(), ranking.end(), [&](int a, int b)
    {
        return smoothedScore(a) > smoothedScore(b);
    });
    auto colorOfBucket = [&](int idx)
    {
        double sumR = 0, sumG = 0, sumB = 0, sumW = 0;
        const int neighbors[] = {idx, (idx + 1) % bucketCount, (idx + bucketCount - 1) % bucketCount};
        for(int j : neighbors)
        {
            const Bucket &bk = buckets[j];
            const double w = (j == idx) ? 1.0 : 0.5;
            sumW += bk.score * w;
            sumR += bk.r * w;
            sumG += bk.g * w;
            sumB += bk.b * w;
        }
        if(sumW <= 0.0)
            return QColor();
        QColor avg = colorFromRgbF(sumR / sumW, sumG / sumW, sumB / sumW);
        qreal hh = 0, ss = 0, vv = 0;
        avg.getHsvF(&hh, &ss, &vv);
        if(hh < 0)
            hh = 0;
        ss = qBound(0.55, ss, 0.86);
        vv = qBound(0.78, vv, 0.94);
        return QColor::fromHsvF(hh, ss, vv);
    };
    auto hueDistance = [bucketCount](int a, int b)
    {
        const int d = qAbs(a - b);
        return qMin(d, bucketCount - d);
    };

    QVector<QColor> palette;
    QVector<int> chosenHues;
    for(int idx : ranking)
    {
        if(smoothedScore(idx) < 0.35)
            break;
        bool distinct = true;
        for(int used : chosenHues)
            if(hueDistance(idx, used) < 3)
                distinct = false;
        if(!distinct)
            continue;
        const QColor color = colorOfBucket(idx);
        if(!color.isValid())
            continue;
        palette.append(color);
        chosenHues.append(idx);
        if(palette.size() == 5)
            break;
    }
    if(palette.isEmpty())
    {
        if(errorOut)
            *errorOut = QObject::tr("No suitable color was found in the current wallpaper.");
        return QVector<QColor>();
    }
    // Expressive schemes always provide a harmonious 5-color seed set.
    if(palette.size() < 3)
    {
        palette.append(rotateHue(palette.at(0), 48));
        if(palette.size() < 3)
            palette.append(rotateHue(palette.at(0), 132));
    }
    return palette;
}

QColor wallpaperAccent(QString *errorOut)
{
    const QVector<QColor> palette = wallpaperPalette(errorOut);
    return palette.isEmpty() ? QColor() : palette.first();
}

void install(QApplication *app)
{
    if(!app)
        return;
    if(app->property("miuixStyleInstalled").toBool())
        return;
    if(QStyle *fusion = QStyleFactory::create("Fusion"))
        app->setStyle(new MiuixProxyStyle(fusion));
    app->installEventFilter(new MiuixEventFilter(app));
    app->setProperty("miuixStyleInstalled", true);
}
} // namespace MiuixStyle
