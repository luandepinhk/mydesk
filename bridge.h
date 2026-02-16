#ifndef BRIDGE_H
#define BRIDGE_H

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUdpSocket>
#include <QHash>
#include <QPair>
#include <QHostAddress>

// The Bridge (Relay) Server
// Protocol:
// TCP:
// 1. REGISTER <ID>  -> Registers a waiting socket
// 2. CONNECT <ID>   -> Connects to a waiting socket
// 3. After handshake, server bridges traffic blindly.
// UDP:
// 1. UDP_HELLO <ID> (Msg Type 0x01) -> Registers UDP address
// 2. UDP_CONNECT <TargetID> (Msg Type 0x02) -> Links sender to Target's UDP
// 3. Forwarding -> Raw packets mapped by sender IP:Port

struct UdpPeer {
    QHostAddress address;
    quint16 port;
    qint64 lastActive;
};

// Key for QHash must be hashable. QPair<QHostAddress, quint16> might not be by default.
// Use a string key "IP:Port" for simplicity.
inline QString udpKey(const QHostAddress &addr, quint16 port) {
    return addr.toString() + ":" + QString::number(port);
}

class Bridge : public QObject
{
    Q_OBJECT
public:
    explicit Bridge(QObject *parent = nullptr);
    void start(int port = 8888);

private slots:
    void onNewConnection();
    void onReadyRead();
    void onDisconnected();
    void onUdpReadyRead(); // New UDP handler

private:
    QTcpServer *server;
    QUdpSocket *udpSocket; // New UDP Socket
    
    // TCP Maps
    QHash<QString, QTcpSocket*> waitingPeers;
    QHash<QTcpSocket*, QTcpSocket*> bridges;
    
    // UDP Maps
    QHash<QString, UdpPeer> registeredUdpPeers; // ID -> IP:Port
    QHash<QString, UdpPeer> activeUdpBridges;   // SenderKey(IP:Port) -> Target(IP:Port)
    
    void handleHandshake(QTcpSocket *socket);
    void processUdpPacket(const QByteArray &data, const QHostAddress &senderAddr, quint16 senderPort);
};

#endif // BRIDGE_H
