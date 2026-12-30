#include "sidebarbutton.h"

#include "core/thememanager.h"

#include <QFont>
#include <QPainter>
#include <QPainterPath>

SidebarButton::SidebarButton(const QString &iconPath, const QString &tooltip,
                             ThemeManager *theme, QWidget *parent)
    : QPushButton(parent)
    , m_theme(theme)
    , m_icon(iconPath)
{
    setCheckable(true);
    setAttribute(Qt::WA_Hover, true);
    setToolTip(tooltip);
    setCursor(Qt::PointingHandCursor);
    setFixedSize(44, 44);
    setFlat(true);
    setStyleSheet(QStringLiteral("QPushButton { border: none; background: transparent; }"));

    if (m_theme) {
        connect(m_theme, &ThemeManager::sigThemeChanged, this, [this]() { update(); });
    }
}

void SidebarButton::setBadgeCount(int count)
{
    if (m_badgeCount == count) return;
    m_badgeCount = qMax(0, count);
    update();
}

void SidebarButton::setRedDot(bool visible)
{
    if (m_redDot == visible) return;
    m_redDot = visible;
    update();
}

void SidebarButton::paintEvent(QPaintEvent *ev)
{
    Q_UNUSED(ev);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const ThemePalette pal = m_theme ? m_theme->palette() : ThemePalette{};

    if (isChecked()) {
        QPainterPath bg;
        bg.addRoundedRect(rect().adjusted(2, 2, -2, -2), 10, 10);
        p.fillPath(bg, pal.bgSelected);
        // 左侧 3px 激活指示条
        p.setPen(Qt::NoPen);
        p.setBrush(pal.primary);
        p.drawRoundedRect(QRectF(0, 10, 3, height() - 20), 1.5, 1.5);
    } else if (underMouse()) {
        QPainterPath bg;
        bg.addRoundedRect(rect().adjusted(2, 2, -2, -2), 10, 10);
        p.fillPath(bg, pal.bgHover);
    }

    const QRect iconRect((width() - 20) / 2, (height() - 20) / 2, 20, 20);
    m_icon.paint(&p, iconRect);

    if (m_badgeCount > 0) {
        const QString text = (m_badgeCount > 99) ? QStringLiteral("99+") : QString::number(m_badgeCount);
        QFont f = p.font();
        f.setPixelSize(10);
        f.setBold(true);
        p.setFont(f);
        const int w = qMax(18, QFontMetrics(f).horizontalAdvance(text) + 8);
        const QRect badgeRect(width() - w - 1, 2, w, 16);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.statusDanger);
        p.drawRoundedRect(badgeRect, 8, 8);
        p.setPen(Qt::white);
        p.drawText(badgeRect, Qt::AlignCenter, text);
    } else if (m_redDot) {
        p.setPen(Qt::NoPen);
        p.setBrush(pal.statusDanger);
        p.drawEllipse(QRect(width() - 12, 6, 8, 8));
    }
}
