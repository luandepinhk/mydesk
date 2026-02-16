#include "bridge.h"
#include <QDebug>
#include <QRegularExpression>
#include <QDateTime>
#include <QDataStream>

Bridge::Bridge(QObject *parent) : QObject(parent), udpSocket(new QUdpSocket(this))
{
    server = new QTcpServer(this);
    connect(server, &QTcpServer::newConnection, this, &Bridge::onNewConnection);
    connect(udpSocket, &QUdpSocket::readyRead, this, &Bridge::onUdpReadyRead);
}

void Bridge::start(int port)
{
    if (server->listen(QHostAddress::Any, port)) {
        qDebug() << "Relay Bridge (TCP) started on port" << port;
    } else {
        qDebug() << "Failed to start Relay Bridge (TCP)";
    }
    
    if (udpSocket->bind(QHostAddress::Any, port)) {
        qDebug() << "Relay Bridge (UDP) started on port" << port;
    } else {
        qDebug() << "Failed to start Relay Bridge (UDP)";
    }
}

void Bridge::onUdpReadyRead()
{
    while (udpSocket->hasPendingDatagrams()) {
        QByteArray datagram;
        datagram.resize(udpSocket->pendingDatagramSize());
        QHostAddress sender;
        quint16 senderPort;
        
        udpSocket->readDatagram(datagram.data(), datagram.size(), &sender, &senderPort);
        processUdpPacket(datagram, sender, senderPort);
    }
}

void Bridge::processUdpPacket(const QByteArray &data, const QHostAddress &senderAddr, quint16 senderPort)
{
    QString key = udpKey(senderAddr, senderPort);
    
    // 1. Check if this is an active session (Fast Path)
    if (activeUdpBridges.contains(key)) {
        UdpPeer target = activeUdpBridges[key];
        udpSocket->writeDatagram(data, target.address, target.port);
        // Refresh timeout? Not needed for simple relay, but good for cleanup
        return; 
    }
    
    // 2. Control Packet Handling
    QDataStream in(data);
    in.setVersion(QDataStream::Qt_5_0);
    
    quint8 type;
    in >> type;
    
    if (type == 0x01) { // UDP_HELLO
        QString id;
        in >> id;
        UdpPeer peer = {senderAddr, senderPort, QDateTime::currentMSecsSinceEpoch()};
        registeredUdpPeers[id] = peer;
        qDebug() << "UDP HELLO from" << id << "@" << key;
        
        // Ack? Not strictly needed if we assume reliable TCP handles logic, 
        // but maybe reply "OK"?
    }
    else if (type == 0x02) { // UDP_CONNECT
        QString targetId;
        in >> targetId;
        
        if (registeredUdpPeers.contains(targetId)) {
            UdpPeer target = registeredUdpPeers[targetId];
            
            // Establish Bidirectional Bridge
            UdpPeer source = {senderAddr, senderPort, QDateTime::currentMSecsSinceEpoch()};
            
            // Source -> Target
            activeUdpBridges[key] = target;
            
            // Target -> Source (So target can reply/send back if needed, or if Target is Server)
            QString targetKey = udpKey(target.address, target.port);
            activeUdpBridges[targetKey] = source;
            
            qDebug() << "UDP CONNECT:" << key << "<->" << targetKey;
        } else {
            qDebug() << "UDP CONNECT Failed: Target" << targetId << "not found";
        }
    }
}

void Bridge::onNewConnection()
{
    QTcpSocket *socket = server->nextPendingConnection();
    connect(socket, &QTcpSocket::readyRead, this, &Bridge::onReadyRead);
    connect(socket, &QTcpSocket::disconnected, this, &Bridge::onDisconnected);
    qDebug() << "New connection from" << socket->peerAddress().toString();
}

void Bridge::onReadyRead()
{
    QTcpSocket *clientSocket = qobject_cast<QTcpSocket*>(sender());
    if (!clientSocket) return;

    // If this socket is already bridged, forward data
    if (bridges.contains(clientSocket)) {
        QTcpSocket *target = bridges[clientSocket];
        if (target && target->state() == QAbstractSocket::ConnectedState) {
            QByteArray data = clientSocket->readAll();
            target->write(data);
            target->flush(); // Ensure data is sent
        }
        return;
    }

    // Otherwise, handle handshake command
    if (clientSocket->canReadLine()) {
        handleHandshake(clientSocket);
    }
}

void Bridge::handleHandshake(QTcpSocket *socket)
{
    QByteArray line = socket->readLine().trimmed();
    QString cmd = QString::fromUtf8(line);
    qDebug() << "Command:" << cmd;

    QStringList parts = cmd.split(' ');
    if (parts.isEmpty()) return;

    QString action = parts[0];

    if (action == "REGISTER" && parts.size() >= 2) {
        QString id = parts[1];
        waitingPeers[id] = socket;
        qDebug() << "ID Registered:" << id;
        socket->write("OK REGISTERED\n");
    } 
    else if (action == "CONNECT" && parts.size() >= 2) {
        QString targetId = parts[1];
        if (waitingPeers.contains(targetId)) {
            QTcpSocket *target = waitingPeers[targetId];
            
            // Create Bridge
            bridges[socket] = target;
            bridges[target] = socket;
            
            // Remove from waiting list
            waitingPeers.remove(targetId);
            
            qDebug() << "Bridged:" << targetId << "to new client";
            
            // Notify both parties
            socket->write("OK CONNECTED\n");
            target->write("OK CONNECTED\n");
            
            // Flush to ensure messages go out before raw data
            socket->flush();
            target->flush();
        } else {
            socket->write("ERROR ID_NOT_FOUND\n");
            socket->disconnectFromHost();
        }
    }
}

void Bridge::onDisconnected()
{
    QTcpSocket *clientSocket = qobject_cast<QTcpSocket*>(sender());
    if (!clientSocket) return;

    // Cleanup bridges
    if (bridges.contains(clientSocket)) {
        QTcpSocket *target = bridges[clientSocket];
        bridges.remove(clientSocket);
        bridges.remove(target);
        if (target) target->disconnectFromHost();
    }
    
    // Cleanup waiting list
    QString idToRemove;
    QHashIterator<QString, QTcpSocket*> i(waitingPeers);
    while (i.hasNext()) {
        i.next();
        if (i.value() == clientSocket) {
            idToRemove = i.key();
            break;
        }
    }
    if (!idToRemove.isEmpty()) {
        waitingPeers.remove(idToRemove);
        qDebug() << "ID Unregistered:" << idToRemove;
    }
    
    clientSocket->deleteLater();
}
