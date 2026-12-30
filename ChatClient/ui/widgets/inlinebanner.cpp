#include "inlinebanner.h"

#include <QHBoxLayout>
#include <QStyle>

InlineBanner::InlineBanner(QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("InlineBanner"));
    setProperty("severity", QStringLiteral("info"));
    setVisible(false);

    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(10, 6, 8, 6);
    lay->setSpacing(8);

    m_label = new QLabel(this);
    m_label->setObjectName(QStringLiteral("InlineBannerText"));
    m_label->setWordWrap(true);

    m_closeBtn = new QPushButton(QStringLiteral("×"), this);
    m_closeBtn->setProperty("role", QStringLiteral("iconBtn"));
    m_closeBtn->setFixedSize(22, 22);
    m_closeBtn->setCursor(Qt::PointingHandCursor);
    connect(m_closeBtn, &QPushButton::clicked, this, &InlineBanner::clear);

    lay->addWidget(m_label, 1);
    lay->addWidget(m_closeBtn, 0, Qt::AlignTop);

    m_autoHideTimer.setSingleShot(true);
    connect(&m_autoHideTimer, &QTimer::timeout, this, &InlineBanner::clear);
}

void InlineBanner::showMessage(const QString &text, Severity severity, int autoHideMs)
{
    QString sev = QStringLiteral("info");
    switch (severity) {
    case Severity::Info:    sev = QStringLiteral("info"); break;
    case Severity::Success: sev = QStringLiteral("success"); break;
    case Severity::Warning: sev = QStringLiteral("warning"); break;
    case Severity::Error:   sev = QStringLiteral("error"); break;
    }

    setProperty("severity", sev);
    style()->unpolish(this);
    style()->polish(this);

    m_label->setText(text);
    setVisible(true);

    m_autoHideTimer.stop();
    if (autoHideMs > 0) {
        m_autoHideTimer.start(autoHideMs);
    }
}

void InlineBanner::clear()
{
    m_autoHideTimer.stop();
    m_label->clear();
    setVisible(false);
}
