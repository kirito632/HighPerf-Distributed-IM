#ifndef TIMERBTN_H
#define TIMERBTN_H

#include <QPushButton>
#include <QTimer>

// 倒计时按钮：不重写 mouseReleaseEvent，彻底避免双重触发 clicked()
class TimerBtn : public QPushButton
{
    Q_OBJECT
public:
    explicit TimerBtn(const QString &idleText = QStringLiteral("获取验证码"),
                      int totalSeconds = 60, QWidget *parent = nullptr);
    ~TimerBtn() override;

    void start();
    void reset();
    bool isCounting() const { return m_timer.isActive(); }

private:
    QTimer m_timer;
    QString m_idleText;
    int m_totalSeconds = 60;
    int m_remaining = 0;
};

#endif // TIMERBTN_H
