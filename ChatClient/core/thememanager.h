#ifndef THEMEMANAGER_H
#define THEMEMANAGER_H

#include <QColor>
#include <QObject>
#include <QString>

enum class AppTheme {
    Light = 0,
    Dark = 1
};

struct ThemePalette {
    QColor bgRail;
    QColor bgList;
    QColor bgChat;
    QColor bgSurface;
    QColor bgHover;
    QColor bgSelected;
    QColor primary;
    QColor primaryHover;
    QColor textPrimary;
    QColor textOnPrimary;
    QColor textSecondary;
    QColor borderSubtle;
    QColor statusOnline;
    QColor statusWarning;
    QColor statusDanger;
    QColor linkOnIncoming;
    QColor linkOnOutgoing;
};

class ThemeManager : public QObject
{
    Q_OBJECT
public:
    explicit ThemeManager(QObject *parent = nullptr);

    void loadSavedTheme();
    void applyTheme(AppTheme theme);
    void toggleTheme();

    AppTheme currentTheme() const { return m_theme; }
    bool isDark() const { return m_theme == AppTheme::Dark; }
    const ThemePalette &palette() const { return m_palette; }

signals:
    void sigThemeChanged(AppTheme theme);

private:
    static ThemePalette makePalette(AppTheme theme);

    AppTheme m_theme = AppTheme::Light;
    ThemePalette m_palette;
};

#endif // THEMEMANAGER_H
