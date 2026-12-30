#include "timerbtn.h"

TimerBtn::TimerBtn(const QString &idleText, int totalSeconds, QWidget *parent)
    : QPushButton(idleText, parent)
    , m_idleText(idleText)
    , m_totalSeconds(totalSeconds > 0 ? totalSeconds : 60)
{
    setCursor(Qt::PointingHandCursor);
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        --m_remaining;
        if (m_remaining <= 0) {
            reset();
            return;
        }
        setText(QStringLiteral("%1s").arg(m_remaining));
    });
}

TimerBtn::~TimerBtn()
{
    m_timer.stop();
}

void TimerBtn::start()
{
    m_remaining = m_totalSeconds;
    setEnabled(false);
    setText(QStringLiteral("%1s").arg(m_remaining));
    m_timer.start();
}

void TimerBtn::reset()
{
    m_timer.stop();
    m_remaining = 0;
    setEnabled(true);
    setText(m_idleText);
}
