#ifndef REMOTESCREENWIDGET_H
#define REMOTESCREENWIDGET_H

#include <QLabel>
#include <QMouseEvent>
#include <QKeyEvent>

class RemoteScreenWidget : public QLabel
{
    Q_OBJECT
public:
    explicit RemoteScreenWidget(QWidget *parent = nullptr);

signals:
    void mouseEvent(QMouseEvent *event);
    void keyEvent(QKeyEvent *event);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
};

#endif // REMOTESCREENWIDGET_H
