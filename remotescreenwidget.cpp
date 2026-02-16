#include "remotescreenwidget.h"
#include <QDebug>

RemoteScreenWidget::RemoteScreenWidget(QWidget *parent) : QLabel(parent)
{
    setMouseTracking(true); // Enable mouse move events even without button press
    setFocusPolicy(Qt::StrongFocus); // Accept keyboard focus
}

void RemoteScreenWidget::mousePressEvent(QMouseEvent *event)
{
    emit mouseEvent(event);
    QLabel::mousePressEvent(event);
}

void RemoteScreenWidget::mouseReleaseEvent(QMouseEvent *event)
{
    emit mouseEvent(event);
    QLabel::mouseReleaseEvent(event);
}

void RemoteScreenWidget::mouseMoveEvent(QMouseEvent *event)
{
    emit mouseEvent(event);
    QLabel::mouseMoveEvent(event);
}

void RemoteScreenWidget::keyPressEvent(QKeyEvent *event)
{
    emit keyEvent(event);
    QLabel::keyPressEvent(event);
}

void RemoteScreenWidget::keyReleaseEvent(QKeyEvent *event)
{
    emit keyEvent(event);
    QLabel::keyReleaseEvent(event);
}
