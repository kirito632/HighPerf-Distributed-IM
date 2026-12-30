#ifndef INLINEBANNER_H
#define INLINEBANNER_H

#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QTimer>

class InlineBanner : public QFrame
{
    Q_OBJECT
public:
    enum class Severity {
        Info,
        Success,
        Warning,
        Error
    };

    explicit InlineBanner(QWidget *parent = nullptr);

    void showMessage(const QString &text, Severity severity = Severity::Info,
                     int autoHideMs = 0);
    void clear();

private:
    QLabel *m_label = nullptr;
    QPushButton *m_closeBtn = nullptr;
    QTimer m_autoHideTimer;
};

#endif // INLINEBANNER_H
