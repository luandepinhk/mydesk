#ifndef SERVER_H
#define SERVER_H

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QScreen>
#include <QGuiApplication>
#include <QBuffer>
#include <QCursor>
#include <QClipboard>
#include <QImage>
#include <QUdpSocket>

class Server : public QObject
{
    Q_OBJECT
public:
    explicit Server(QObject *parent = nullptr);
    void startServer(int port = 12345);
    void startUdpServer(int port = 12345); // New
    void connectToRelay(const QString &host, int port, const QString &myId);
    void stopServer();
    void setQuality(int quality);
    void setPreferredLocalIp(const QString &ip);

private slots:
    void onNewConnection();
    void onReadyRead();
    void sendScreenCapture();
    void onRelayConnected();
    void onReconnect();
    void onClipboardChanged();

private:
    QTcpServer *tcpServer;
    QTcpSocket *clientSocket;
    QUdpSocket *udpSocket; // New
    QHostAddress clientUdpAddress; // New
    quint16 clientUdpPort; // New
    
    QTimer *timer;
    QTimer *reconnectTimer;
    quint32 nextBlockSize;
    
    // Clipboard
    QClipboard *clipboard;
    bool ignoreClipboardChange;

    // Screen Capture
    QImage lastImage;
    int jpegQuality;
    
    // Relay State
    bool isRelayMode;
    QString relayId;
    QString relayHost;
    int relayPort;
    QString preferredLocalIp;
    
    void processCommand(QDataStream &in);
    void simulateMouse(double x, double y, int type, int button);
    void simulateKey(int key, int type);
    void sendUdpFrame(const QByteArray &data); // New
};

#endif // SERVER_H
