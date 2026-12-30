#ifndef SIDEBARBUTTON_H
#define SIDEBARBUTTON_H

#include <QIcon>
#include <QPushButton>

class ThemeManager;

class SidebarButton : public QPushButton
{
    Q_OBJECT
public:
    explicit SidebarButton(const QString &iconPath, const QString &tooltip,
                           ThemeManager *theme, QWidget *parent = nullptr);

    void setBadgeCount(int count);
    void setRedDot(bool visible);
    void setKey(const QString &key) { m_key = key; }
    QString key() const { return m_key; }

protected:
    void paintEvent(QPaintEvent *ev) override;

private:
    ThemeManager *m_theme = nullptr;
    QIcon m_icon;
    QString m_key;
    int m_badgeCount = 0;
    bool m_redDot = false;
};

#endif // SIDEBARBUTTON_H
