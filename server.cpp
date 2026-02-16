#include "server.h"
#include <QDebug>
#include <QGuiApplication>
#include <QScreen>
#include <QPixmap>
#include <QBuffer>
#include <QDataStream>
#include <QEvent>
#include <QPainter>
#include <QClipboard>
#include <QMimeData>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

Server::Server(QObject *parent) : QObject(parent), tcpServer(nullptr), clientSocket(nullptr), udpSocket(nullptr), clientUdpPort(0), timer(nullptr), reconnectTimer(nullptr), nextBlockSize(0), clipboard(nullptr), ignoreClipboardChange(false), jpegQuality(50), isRelayMode(false)
{
    tcpServer = new QTcpServer(this);
    connect(tcpServer, &QTcpServer::newConnection, this, &Server::onNewConnection);
    
    udpSocket = new QUdpSocket(this);
    
    timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &Server::sendScreenCapture);
    
    reconnectTimer = new QTimer(this);
    reconnectTimer->setInterval(3000); // Retry every 3 seconds
    connect(reconnectTimer, &QTimer::timeout, this, &Server::onReconnect);
    
    clipboard = QGuiApplication::clipboard();
    connect(clipboard, &QClipboard::dataChanged, this, &Server::onClipboardChanged);
}

void Server::startServer(int port)
{
    isRelayMode = false;
    reconnectTimer->stop();
    lastImage = QImage(); // Reset cache
    clientUdpPort = 0;
    
    if (tcpServer->listen(QHostAddress::Any, port)) {
        qDebug() << "Server started on port" << port;
    } else {
        qDebug() << "Server failed to start";
    }
}

void Server::startUdpServer(int port)
{
    // Server sends FROM this port (optional, but good for binding)
    // Actually we don't need to bind to a specific port for sending, 
    // but if we want to receive hole-punching packets, we should.
    // For now, let's just let the OS assign a port or bind to same as TCP
    // udpSocket->bind(QHostAddress::Any, port); 
}

void Server::setQuality(int quality)
{
    jpegQuality = quality;
}

void Server::connectToRelay(const QString &host, int port, const QString &myId)
{
    isRelayMode = true;
    relayId = myId;
    relayHost = host;
    relayPort = port;
    lastImage = QImage(); // Reset cache
    
    onReconnect(); // Start connection attempt
}

void Server::setPreferredLocalIp(const QString &ip)
{
    preferredLocalIp = ip;
}
void Server::onReconnect()
{
    if (!isRelayMode) return;
    if (clientSocket && clientSocket->state() == QAbstractSocket::ConnectedState) return;
    
    if (clientSocket) {
        clientSocket->disconnectFromHost();
        clientSocket->deleteLater();
    }
    
    clientSocket = new QTcpSocket(this);
    if (!preferredLocalIp.isEmpty()) {
        clientSocket->bind(QHostAddress(preferredLocalIp), 0);
    }
    connect(clientSocket, &QTcpSocket::connected, this, &Server::onRelayConnected);
    connect(clientSocket, &QTcpSocket::readyRead, this, &Server::onReadyRead);
    connect(clientSocket, &QTcpSocket::disconnected, [this](){
        qDebug() << "Relay/Client disconnected. Retrying in 3s...";
        timer->stop();
        if (isRelayMode) {
            reconnectTimer->start();
        }
    });
    
    clientSocket->connectToHost(relayHost, relayPort);
    qDebug() << "Connecting to Relay:" << relayHost;
}

void Server::onRelayConnected()
{
    qDebug() << "Connected to Relay. Registering ID:" << relayId;
    reconnectTimer->stop();
    
    // Register TCP
    QString cmd = "REGISTER " + relayId + "\n";
    clientSocket->write(cmd.toUtf8());
    
    // Register UDP (Send HELLO)
    if (!preferredLocalIp.isEmpty()) {
        udpSocket->bind(QHostAddress(preferredLocalIp), 0);
    }
    QByteArray packet;
    QDataStream out(&packet, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_5_0);
    out << (quint8)0x01; // UDP_HELLO
    out << relayId;
    udpSocket->writeDatagram(packet, QHostAddress(relayHost), relayPort);
}

void Server::stopServer()
{
    isRelayMode = false;
    reconnectTimer->stop();
    
    if (tcpServer->isListening()) {
        tcpServer->close();
    }
    if (clientSocket) {
        clientSocket->disconnectFromHost();
    }
    timer->stop();
}

void Server::onNewConnection()
{
    // Direct Mode Only
    if (isRelayMode) return;
    
    if (clientSocket) {
        clientSocket->disconnectFromHost();
        clientSocket = nullptr;
    }
    
    clientSocket = tcpServer->nextPendingConnection();
    connect(clientSocket, &QTcpSocket::readyRead, this, &Server::onReadyRead);
    connect(clientSocket, &QTcpSocket::disconnected, [this](){
        qDebug() << "Client disconnected";
        timer->stop();
        clientSocket->deleteLater();
        clientSocket = nullptr;
        nextBlockSize = 0;
    });
    
    qDebug() << "Client connected (Direct)";
    lastImage = QImage(); // Reset
    timer->start(100); // 10 FPS
}

void Server::sendScreenCapture()
{
    if (!clientSocket || clientSocket->state() != QAbstractSocket::ConnectedState) return;

    QScreen *screen = QGuiApplication::primaryScreen();
    if (!screen) return;

    // Grab Window returns QPixmap, convert to QImage for pixel access
    QImage currentImage = screen->grabWindow(0).toImage().convertToFormat(QImage::Format_RGB888);
    
    QByteArray packetData;
    bool isFullFrame = false;

    if (lastImage.isNull() || lastImage.size() != currentImage.size()) {
        // First frame or size changed: Send Full Frame
        lastImage = currentImage;
        isFullFrame = true;
        
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        currentImage.save(&buffer, "JPG", jpegQuality);
        
        QByteArray package;
        QDataStream out(&package, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_5_0);
        
        if (clientUdpPort > 0 && !clientUdpAddress.isNull()) {
            // Prepare for UDP: Just raw image data prefixed with Type
            // We handle framing in sendUdpFrame
            out << (quint8)10; // Type 10: Full Screen
            out << bytes;
            packetData = package;
        } else {
            // TCP Package
            out << (quint32)0; // Placeholder for size
            out << (quint8)10; // Type 10: Full Screen
            out << bytes;
            out.device()->seek(0);
            out << (quint32)(package.size() - sizeof(quint32));
            clientSocket->write(package);
            return; 
        }
    } else {
        // Tile-based Diff
        // Grid Size: 100x100
        int gridSize = 100;
        int cols = (currentImage.width() + gridSize - 1) / gridSize;
        int rows = (currentImage.height() + gridSize - 1) / gridSize;
        
        QByteArray tilesData;
        QDataStream tilesOut(&tilesData, QIODevice::WriteOnly);
        tilesOut.setVersion(QDataStream::Qt_5_0);
        
        int changedTiles = 0;
        
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c) {
                int x = c * gridSize;
                int y = r * gridSize;
                int w = qMin(gridSize, currentImage.width() - x);
                int h = qMin(gridSize, currentImage.height() - y);
                
                // Compare Rect
                bool changed = false;
                
                const uchar *currBits = currentImage.constBits();
                const uchar *lastBits = lastImage.constBits();
                int bytesPerLine = currentImage.bytesPerLine();
                int depth = 3; // RGB888
                
                // Full byte comparison for the tile (most accurate)
                for (int ly = 0; ly < h; ly += 2) { // Skip every 2nd line for speed?
                    int offset = (y + ly) * bytesPerLine + x * depth;
                    if (memcmp(currBits + offset, lastBits + offset, w * depth) != 0) {
                        changed = true;
                        break;
                    }
                }
                
                if (changed) {
                    // Copy tile
                    QImage tile = currentImage.copy(x, y, w, h);
                    
                    QByteArray tileBytes;
                    QBuffer tileBuf(&tileBytes);
                    tileBuf.open(QIODevice::WriteOnly);
                    tile.save(&tileBuf, "JPG", jpegQuality); // Compress tile
                    
                    tilesOut << (quint16)x << (quint16)y << (quint16)w << (quint16)h << tileBytes;
                    changedTiles++;
                }
            }
        }
        
        // Update Reference
        lastImage = currentImage;
        
        if (changedTiles > 0) {
            QByteArray package;
            QDataStream out(&package, QIODevice::WriteOnly);
            out.setVersion(QDataStream::Qt_5_0);
            
            if (clientUdpPort > 0 && !clientUdpAddress.isNull()) {
                 out << (quint8)11; // Type 11: Partial Tiles
                 out << (quint32)changedTiles;
                 out.writeRawData(tilesData.constData(), tilesData.size());
                 packetData = package;
            } else {
                out << (quint32)0; // Placeholder
                out << (quint8)11; // Type 11: Partial Tiles
                out << (quint32)changedTiles;
                out.writeRawData(tilesData.constData(), tilesData.size());
                
                out.device()->seek(0);
                out << (quint32)(package.size() - sizeof(quint32));
                
                clientSocket->write(package);
                return;
            }
        }
    }
    
    // If we have UDP data to send
    if (!packetData.isEmpty() && clientUdpPort > 0) {
        sendUdpFrame(packetData);
    }
}

void Server::sendUdpFrame(const QByteArray &data)
{
    // Max UDP payload size (safe MTU)
    const int CHUNK_SIZE = 1400; 
    int totalSize = data.size();
    int totalChunks = (totalSize + CHUNK_SIZE - 1) / CHUNK_SIZE;
    
    // Simple Frame ID (Timestamp based to distinguish frames)
    static quint32 frameId = 0;
    frameId++;
    
    for (int i = 0; i < totalChunks; ++i) {
        int offset = i * CHUNK_SIZE;
        int size = qMin(CHUNK_SIZE, totalSize - offset);
        
        QByteArray chunk = data.mid(offset, size);
        QByteArray packet;
        QDataStream out(&packet, QIODevice::WriteOnly);
        
        // Header: [FrameId:4][TotalChunks:2][ChunkIndex:2]
        out << (quint32)frameId;
        out << (quint16)totalChunks;
        out << (quint16)i;
        out.writeRawData(chunk.constData(), chunk.size());
        
        if (isRelayMode) {
             udpSocket->writeDatagram(packet, QHostAddress(relayHost), relayPort);
        } else {
             udpSocket->writeDatagram(packet, clientUdpAddress, clientUdpPort);
        }
    }
}

void Server::onReadyRead()
{
    while (clientSocket->bytesAvailable() > 0) {
        
        // Handshake Check (Only at start)
        if (isRelayMode && !timer->isActive()) { 
            QByteArray peek = clientSocket->peek(20);
            if (peek.startsWith("OK REGISTERED")) {
                 clientSocket->readLine(); // Consume
                 qDebug() << "Relay Registration Success. Waiting for peer...";
                 return;
            }
            if (peek.startsWith("OK CONNECTED")) {
                 clientSocket->readLine(); // Consume
                 qDebug() << "Peer Connected via Relay!";
                 timer->start(100); // Start streaming
                 return;
            }
        }
        
        // Standard Data Processing
        QDataStream in(clientSocket);
        in.setVersion(QDataStream::Qt_5_0);

        if (nextBlockSize == 0) {
            if (clientSocket->bytesAvailable() < sizeof(quint32))
                return;
            in >> nextBlockSize;
        }

        if (clientSocket->bytesAvailable() < nextBlockSize)
            return;
            
        QByteArray data = clientSocket->read(nextBlockSize);
        QDataStream packet(data);
        packet.setVersion(QDataStream::Qt_5_0);
        
        processCommand(packet);

        nextBlockSize = 0;
    }
}

void Server::processCommand(QDataStream &in)
{
    quint8 type;
    in >> type;
    
    if (type == 1) { // Mouse
        quint8 eventType;
        quint8 button;
        double x, y;
        in >> eventType >> button >> x >> y;
        simulateMouse(x, y, eventType, button);
    } else if (type == 2) { // Key
        quint8 eventType;
        quint32 key;
        in >> eventType >> key;
        simulateKey(key, eventType);
    } else if (type == 3) { // Clipboard
        QString text;
        in >> text;
        ignoreClipboardChange = true;
        clipboard->setText(text);
        ignoreClipboardChange = false;
        qDebug() << "Received Clipboard:" << text;
    } else if (type == 4) { // UDP Init
        quint16 port;
        in >> port;
        clientUdpPort = port;
        clientUdpAddress = clientSocket->peerAddress();
        // If client is localhost (e.g. testing), peerAddress might be IPv6 ::1, convert if needed
        if (clientUdpAddress.protocol() == QAbstractSocket::IPv6Protocol) {
             // Handle IPv4 mapping if necessary
             bool ok;
             QHostAddress ipv4 = QHostAddress(clientUdpAddress.toIPv4Address(&ok));
             if (ok) clientUdpAddress = ipv4;
        }
        qDebug() << "Client UDP Port:" << clientUdpPort << "Address:" << clientUdpAddress;
    }
}

void Server::onClipboardChanged()
{
    if (ignoreClipboardChange) return;
    if (!clientSocket || clientSocket->state() != QAbstractSocket::ConnectedState) return;
    
    QString text = clipboard->text();
    if (text.isEmpty()) return;
    
    QByteArray package;
    QDataStream out(&package, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_5_0);
    out << (quint32)0;
    out << (quint8)3; // Type 3: Clipboard
    out << text;
    out.device()->seek(0);
    out << (quint32)(package.size() - sizeof(quint32));
    
    clientSocket->write(package);
}

void Server::simulateMouse(double x, double y, int type, int button)
{
#ifdef Q_OS_WIN
    // Get Screen Resolution
    int width = GetSystemMetrics(SM_CXSCREEN);
    int height = GetSystemMetrics(SM_CYSCREEN);
    
    int absX = (int)(x * width);
    int absY = (int)(y * height);
    
    SetCursorPos(absX, absY);
    
    DWORD flags = 0;
    
    // Qt::MouseButton: Left=1, Right=2, Mid=4
    // Windows: LEFTDOWN/UP, RIGHT...
    
    if (type == QEvent::MouseButtonPress) {
        if (button == 1) flags |= MOUSEEVENTF_LEFTDOWN;
        if (button == 2) flags |= MOUSEEVENTF_RIGHTDOWN;
        if (button == 4) flags |= MOUSEEVENTF_MIDDLEDOWN;
    } else if (type == QEvent::MouseButtonRelease) {
        if (button == 1) flags |= MOUSEEVENTF_LEFTUP;
        if (button == 2) flags |= MOUSEEVENTF_RIGHTUP;
        if (button == 4) flags |= MOUSEEVENTF_MIDDLEUP;
    }
    
    if (flags != 0) {
        mouse_event(flags, absX, absY, 0, 0);
    }
#endif
}

void Server::simulateKey(int key, int type)
{
#ifdef Q_OS_WIN
    // Basic mapping for demo
    // Qt Key to Virtual Key
    // This is incomplete. A real implementation would need a full map.
    
    WORD vk = 0;
    if (key >= Qt::Key_A && key <= Qt::Key_Z) {
        vk = 'A' + (key - Qt::Key_A);
    } else if (key >= Qt::Key_0 && key <= Qt::Key_9) {
        vk = '0' + (key - Qt::Key_0);
    } else if (key == Qt::Key_Space) vk = VK_SPACE;
    else if (key == Qt::Key_Backspace) vk = VK_BACK;
    else if (key == Qt::Key_Return) vk = VK_RETURN;
    else if (key == Qt::Key_Escape) vk = VK_ESCAPE;
    else if (key == Qt::Key_Shift) vk = VK_SHIFT;
    else if (key == Qt::Key_Control) vk = VK_CONTROL;
    
    if (vk == 0) return;
    
    DWORD flags = 0;
    if (type == QEvent::KeyRelease) {
        flags = KEYEVENTF_KEYUP;
    }
    
    keybd_event((BYTE)vk, 0, flags, 0);
#endif
}
