#include "client.h"
#include <QBuffer>
#include <QDataStream>
#include <QPixmap>
#include <QDebug>
#include <QTimer>
#include <QPainter>
#include <QGuiApplication>
#include <QDateTime> // Fix missing include

Client::Client(QObject *parent) : QObject(parent), tcpSocket(new QTcpSocket(this)), udpSocket(new QUdpSocket(this)), displayLabel(nullptr), nextBlockSize(0), reconnectTimer(nullptr), isRelayMode(false), clipboard(QGuiApplication::clipboard()), ignoreClipboardChange(false)
{
    connect(tcpSocket, &QTcpSocket::readyRead, this, &Client::onReadyRead);
    connect(tcpSocket, &QTcpSocket::connected, this, &Client::onConnected);
    connect(tcpSocket, &QTcpSocket::disconnected, [this](){
        qDebug() << "Disconnected from Server/Relay";
        if (isRelayMode) {
             reconnectTimer->start();
        }
    });
    
    // Setup UDP
    udpSocket->bind((quint16)0); // Bind to random port
    connect(udpSocket, &QUdpSocket::readyRead, this, &Client::onUdpReadyRead);
    
    reconnectTimer = new QTimer(this);
    reconnectTimer->setInterval(3000); // Retry every 3s
    connect(reconnectTimer, &QTimer::timeout, this, &Client::onReconnect);

    // Clipboard
    connect(clipboard, &QClipboard::dataChanged, this, &Client::onClipboardChanged);
}

void Client::setDisplayLabel(RemoteScreenWidget *label)
{
    displayLabel = label;
    // Connect input signals from widget
    connect(displayLabel, &RemoteScreenWidget::mouseEvent, this, &Client::onMouseEvent);
    connect(displayLabel, &RemoteScreenWidget::keyEvent, this, &Client::onKeyEvent);
}

void Client::connectToServer(const QString &ip, int port)
{
    isRelayMode = false;
    reconnectTimer->stop();
    tcpSocket->connectToHost(ip, port);
}

void Client::connectToRelay(const QString &host, int port, const QString &targetId)
{
    isRelayMode = true;
    this->targetId = targetId;
    relayHost = host;
    relayPort = port;
    
    onReconnect();
}

void Client::disconnectFromRemote()
{
    reconnectTimer->stop();
    isRelayMode = false;
    pendingFrames.clear();
    tcpSocket->abort();
    tcpSocket->disconnectFromHost();
}

void Client::onReconnect()
{
    if (tcpSocket->state() == QAbstractSocket::ConnectedState) return;
    
    qDebug() << "Client Reconnecting to Relay:" << relayHost;
    tcpSocket->abort();
    tcpSocket->connectToHost(relayHost, relayPort);
}

void Client::onConnected()
{
    qDebug() << "Client Connected!";
    reconnectTimer->stop();
    
    if (isRelayMode) {
        QString cmd = "CONNECT " + targetId + "\n";
        tcpSocket->write(cmd.toUtf8());
        
        // UDP Relay Setup
        // 1. Send HELLO (Msg Type 0x01)
        QString myClientId = "Client_" + QString::number(QDateTime::currentMSecsSinceEpoch());
        QByteArray packet1;
        QDataStream out1(&packet1, QIODevice::WriteOnly);
        out1.setVersion(QDataStream::Qt_5_0);
        out1 << (quint8)0x01; 
        out1 << myClientId;
        udpSocket->writeDatagram(packet1, QHostAddress(relayHost), relayPort);
        
        // 2. Send CONNECT (Msg Type 0x02) to Target
        QByteArray packet2;
        QDataStream out2(&packet2, QIODevice::WriteOnly);
        out2.setVersion(QDataStream::Qt_5_0);
        out2 << (quint8)0x02; 
        out2 << targetId; 
        udpSocket->writeDatagram(packet2, QHostAddress(relayHost), relayPort);
    }
    
    // Send UDP Port Info (Needed for Server to know we are ready)
    // In Relay Mode, Server ignores the actual port value but enables UDP flag.
    QByteArray package;
    QDataStream out(&package, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_5_0);
    out << (quint32)0;
    out << (quint8)4; // Type 4: UDP_INIT
    out << (quint16)udpSocket->localPort();
    
    out.device()->seek(0);
    out << (quint32)(package.size() - sizeof(quint32));
    tcpSocket->write(package);
    qDebug() << "Sent UDP Port info:" << udpSocket->localPort();
}

void Client::onUdpReadyRead()
{
    while (udpSocket->hasPendingDatagrams()) {
        QByteArray datagram;
        datagram.resize(udpSocket->pendingDatagramSize());
        udpSocket->readDatagram(datagram.data(), datagram.size());
        
        QDataStream in(datagram);
        quint32 frameId;
        quint16 totalChunks, chunkIndex;
        
        in >> frameId >> totalChunks >> chunkIndex;
        
        QByteArray chunkData;
        int headerSize = sizeof(quint32) + sizeof(quint16) + sizeof(quint16);
        chunkData = datagram.mid(headerSize);
        
        UdpFrame &frame = pendingFrames[frameId];
        frame.totalChunks = totalChunks;
        frame.chunks[chunkIndex] = chunkData;
        frame.receivedChunks = frame.chunks.size();
        frame.lastUpdateTime = QDateTime::currentMSecsSinceEpoch();
        
        if (frame.receivedChunks == frame.totalChunks) {
            // Reassemble
            QByteArray fullData;
            for (quint16 i = 0; i < frame.totalChunks; ++i) {
                fullData.append(frame.chunks[i]);
            }
            
            processScreenData(fullData);
            pendingFrames.remove(frameId);
        }
        
        // Cleanup old frames (older than 2 seconds)
        qint64 now = QDateTime::currentMSecsSinceEpoch();
        QMutableMapIterator<quint32, UdpFrame> i(pendingFrames);
        while (i.hasNext()) {
            i.next();
            if (now - i.value().lastUpdateTime > 2000) {
                i.remove();
            }
        }
    }
}

void Client::processScreenData(const QByteArray &data)
{
    QDataStream packet(data);
    packet.setVersion(QDataStream::Qt_5_0);
    
    quint8 type;
    packet >> type;
    
    if (type == 10) { // Full Screen (JPG)
        QByteArray imgData;
        packet >> imgData;
        
        QPixmap pixmap;
        pixmap.loadFromData(imgData, "JPG");
        
        if (displayLabel) {
            displayLabel->setPixmap(pixmap);
        }
    } else if (type == 11) { // Partial Tiles
        quint32 count;
        packet >> count;
        
        if (displayLabel && !displayLabel->pixmap()->isNull()) {
            QPixmap currentPix = *displayLabel->pixmap();
            QPainter painter(&currentPix);
            
            for (quint32 i = 0; i < count; ++i) {
                quint16 x, y, w, h;
                QByteArray tileBytes;
                packet >> x >> y >> w >> h >> tileBytes;
                
                QPixmap tile;
                tile.loadFromData(tileBytes, "JPG");
                painter.drawPixmap(x, y, tile);
            }
            painter.end();
            displayLabel->setPixmap(currentPix);
        }
    } else if (type == 3) { // Clipboard
        QString text;
        packet >> text;
        ignoreClipboardChange = true;
        clipboard->setText(text);
        ignoreClipboardChange = false;
    }
}

void Client::onReadyRead()
{
    // Relay Handshake Check
    if (isRelayMode && nextBlockSize == 0) {
        QByteArray peek = tcpSocket->peek(20);
        if (peek.startsWith("OK CONNECTED")) {
             tcpSocket->readLine(); // Consume
             qDebug() << "Relay Bridge Established!";
             return;
        }
        if (peek.startsWith("ERROR")) {
             qDebug() << "Relay Error:" << tcpSocket->readLine();
             return;
        }
    }

    QDataStream in(tcpSocket);
    in.setVersion(QDataStream::Qt_5_0);

    while (true) {
        if (nextBlockSize == 0) {
            if (tcpSocket->bytesAvailable() < sizeof(quint32))
                return;
            in >> nextBlockSize;
        }

        if (tcpSocket->bytesAvailable() < nextBlockSize)
            return;

        QByteArray data = tcpSocket->read(nextBlockSize);
        processScreenData(data); // Reused

        nextBlockSize = 0;
    }
}

void Client::onMouseEvent(QMouseEvent *event)
{
    if (tcpSocket->state() != QAbstractSocket::ConnectedState) return;
    
    // Protocol: Type(1) | EventType(1) | Button(1) | X(8) | Y(8)
    QByteArray packet;
    QDataStream out(&packet, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_5_0);
    
    quint8 type = 1; // Mouse
    quint8 evtType = event->type();
    quint8 btn = event->button();
    
    // Normalize coordinates (0.0 - 1.0)
    double x = (double)event->x() / displayLabel->width();
    double y = (double)event->y() / displayLabel->height();
    
    out << type << evtType << btn << x << y;
    
    // Send as block
    QByteArray block;
    QDataStream blockOut(&block, QIODevice::WriteOnly);
    blockOut.setVersion(QDataStream::Qt_5_0);
    blockOut << (quint32)packet.size();
    block.append(packet);
    
    tcpSocket->write(block);
}

void Client::onClipboardChanged()
{
    if (ignoreClipboardChange) return;
    if (tcpSocket->state() != QAbstractSocket::ConnectedState) return;
    
    QString text = clipboard->text();
    QByteArray package;
    QDataStream out(&package, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_5_0);
    
    out << (quint32)0;
    out << (quint8)3; // Type 3: Clipboard
    out << text;
    
    out.device()->seek(0);
    out << (quint32)(package.size() - sizeof(quint32));
    
    tcpSocket->write(package);
}

void Client::onKeyEvent(QKeyEvent *event)
{
    if (tcpSocket->state() != QAbstractSocket::ConnectedState) return;
    
    // Protocol: Type(1) | EventType(1) | Key(4)
    QByteArray packet;
    QDataStream out(&packet, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_5_0);
    
    quint8 type = 2; // Key
    quint8 evtType = event->type();
    quint32 key = event->key();
    
    out << type << evtType << key;
    
    // Send as block
    QByteArray block;
    QDataStream blockOut(&block, QIODevice::WriteOnly);
    blockOut.setVersion(QDataStream::Qt_5_0);
    blockOut << (quint32)packet.size();
    block.append(packet);
    
    tcpSocket->write(block);
}
