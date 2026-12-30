#include "thememanager.h"

#include <QApplication>
#include <QDebug>
#include <QFile>
#include <QSettings>

ThemeManager::ThemeManager(QObject *parent)
    : QObject(parent)
    , m_palette(makePalette(AppTheme::Light))
{
}

void ThemeManager::loadSavedTheme()
{
    QSettings settings(QStringLiteral("IMDesktop"), QStringLiteral("ChatClient"));
    const QString saved = settings.value(QStringLiteral("ui/theme"), QStringLiteral("light")).toString();
    applyTheme(saved == QStringLiteral("dark") ? AppTheme::Dark : AppTheme::Light);
}

void ThemeManager::applyTheme(AppTheme theme)
{
    m_theme = theme;
    m_palette = makePalette(theme);

    const QString qssPath = (theme == AppTheme::Dark)
                                ? QStringLiteral(":/styles/dark.qss")
                                : QStringLiteral(":/styles/light.qss");
    QFile file(qssPath);
    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QString qss = QString::fromUtf8(file.readAll());
        if (qApp) {
            qApp->setStyleSheet(qss);
        }
    } else {
        qWarning() << "[ThemeManager] Failed to open QSS:" << qssPath;
    }

    QSettings settings(QStringLiteral("IMDesktop"), QStringLiteral("ChatClient"));
    settings.setValue(QStringLiteral("ui/theme"),
                      theme == AppTheme::Dark ? QStringLiteral("dark") : QStringLiteral("light"));

    emit sigThemeChanged(m_theme);
}

void ThemeManager::toggleTheme()
{
    applyTheme(m_theme == AppTheme::Dark ? AppTheme::Light : AppTheme::Dark);
}

ThemePalette ThemeManager::makePalette(AppTheme theme)
{
    ThemePalette p;
    if (theme == AppTheme::Dark) {
        p.bgRail = QColor(QStringLiteral("#16181D"));
        p.bgList = QColor(QStringLiteral("#1E2028"));
        p.bgChat = QColor(QStringLiteral("#181A20"));
        p.bgSurface = QColor(QStringLiteral("#242731"));
        p.bgHover = QColor(QStringLiteral("#282C37"));
        p.bgSelected = QColor(QStringLiteral("#2D3548"));
        p.primary = QColor(QStringLiteral("#3B82F6"));
        p.primaryHover = QColor(QStringLiteral("#2563EB"));
        p.textPrimary = QColor(QStringLiteral("#F3F4F6"));
        p.textOnPrimary = QColor(QStringLiteral("#FFFFFF"));
        p.textSecondary = QColor(QStringLiteral("#9CA3AF"));
        p.borderSubtle = QColor(QStringLiteral("#2E323E"));
        p.statusOnline = QColor(QStringLiteral("#10B981"));
        p.statusWarning = QColor(QStringLiteral("#F59E0B"));
        p.statusDanger = QColor(QStringLiteral("#EF4444"));
        p.linkOnIncoming = QColor(QStringLiteral("#60A5FA"));
        p.linkOnOutgoing = QColor(QStringLiteral("#DBEAFE"));
    } else {
        p.bgRail = QColor(QStringLiteral("#F1F3F6"));
        p.bgList = QColor(QStringLiteral("#F7F8FA"));
        p.bgChat = QColor(QStringLiteral("#F3F5F8"));
        p.bgSurface = QColor(QStringLiteral("#FFFFFF"));
        p.bgHover = QColor(QStringLiteral("#EEF2F6"));
        p.bgSelected = QColor(QStringLiteral("#E8F0FE"));
        p.primary = QColor(QStringLiteral("#2563EB"));
        p.primaryHover = QColor(QStringLiteral("#1D4ED8"));
        p.textPrimary = QColor(QStringLiteral("#111827"));
        p.textOnPrimary = QColor(QStringLiteral("#FFFFFF"));
        p.textSecondary = QColor(QStringLiteral("#6B7280"));
        p.borderSubtle = QColor(QStringLiteral("#E5E7EB"));
        p.statusOnline = QColor(QStringLiteral("#10B981"));
        p.statusWarning = QColor(QStringLiteral("#F59E0B"));
        p.statusDanger = QColor(QStringLiteral("#EF4444"));
        p.linkOnIncoming = QColor(QStringLiteral("#2563EB"));
        p.linkOnOutgoing = QColor(QStringLiteral("#DBEAFE"));
    }
    return p;
}
