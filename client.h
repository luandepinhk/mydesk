#ifndef CLIENT_H
#define CLIENT_H

#include <QObject>
#include <QTcpSocket>
#include <QPixmap>
#include <QClipboard>
#include "remotescreenwidget.h"

#include <QUdpSocket>

class Client : public QObject
{
    Q_OBJECT
public:
    explicit Client(QObject *parent = nullptr);
    void connectToServer(const QString &ip, int port = 12345);
    void connectToRelay(const QString &host, int port, const QString &targetId);
    void setDisplayLabel(RemoteScreenWidget *label);
    void disconnectFromRemote();
    void setPreferredLocalIp(const QString &ip);

private slots:
    void onConnected();
    void onReadyRead();
    void onMouseEvent(QMouseEvent *event);
    void onKeyEvent(QKeyEvent *event);
    void onReconnect();
    void onClipboardChanged();
    void onUdpReadyRead(); // New

private:
    QTcpSocket *tcpSocket;
    QUdpSocket *udpSocket; // New
    RemoteScreenWidget *displayLabel;
    quint32 nextBlockSize;
    QTimer *reconnectTimer;
    
    // Relay State
    bool isRelayMode;
    QString targetId;
    QString relayHost;
    int relayPort;
    QString preferredLocalIp;

    // Clipboard
    QClipboard *clipboard;
    bool ignoreClipboardChange;
    
    // UDP Frame Reassembly
    struct UdpFrame {
        quint16 totalChunks;
        quint16 receivedChunks;
        QMap<quint16, QByteArray> chunks;
        qint64 lastUpdateTime;
    };
    QMap<quint32, UdpFrame> pendingFrames;
    void processScreenData(const QByteArray &data);
};

#endif // CLIENT_H
