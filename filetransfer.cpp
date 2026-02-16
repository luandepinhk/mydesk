#include "filetransfer.h"
#include <QVBoxLayout>
#include <QPushButton>
#include <QDir>
#include <QDataStream>
#include <QMessageBox>
#include <QFileDialog>
#include <QLabel>

FileTransfer::FileTransfer(QWidget *parent) : QWidget(parent), server(nullptr), serverConnection(nullptr), clientSocket(nullptr), nextBlockSize(0), isRelayMode(false), isRelayServer(false)
{
    QVBoxLayout *layout = new QVBoxLayout(this);
    
    layout->addWidget(new QLabel("Remote Files:"));
    fileListWidget = new QListWidget(this);
    layout->addWidget(fileListWidget);
    
    QPushButton *btnRefresh = new QPushButton("Refresh List", this);
    layout->addWidget(btnRefresh);
    
    connect(btnRefresh, &QPushButton::clicked, this, &FileTransfer::onRequestList);
    connect(fileListWidget, &QListWidget::itemDoubleClicked, this, &FileTransfer::onDownloadFile);
    
    // Server Init
    server = new QTcpServer(this);
    connect(server, &QTcpServer::newConnection, this, &FileTransfer::onNewConnection);
    
    // Client Init (also used for Relay Server connection)
    clientSocket = new QTcpSocket(this);
    connect(clientSocket, &QTcpSocket::connected, this, &FileTransfer::onConnected);
    connect(clientSocket, &QTcpSocket::readyRead, this, &FileTransfer::onClientReadyRead);
}

void FileTransfer::startServer(int port)
{
    isRelayMode = false;
    if (server->listen(QHostAddress::Any, port)) {
        // Server started
    }
}

void FileTransfer::connectToServer(const QString &ip, int port)
{
    isRelayMode = false;
    clientSocket->connectToHost(ip, port);
}

void FileTransfer::connectToRelay(const QString &host, int port, const QString &id, bool serverMode)
{
    isRelayMode = true;
    relayId = id;
    isRelayServer = serverMode;
    
    // For relay, we always use clientSocket to talk to Bridge
    // Even if we are the "File Server", we are a TCP Client to the Bridge.
    
    // Disconnect old connections
    clientSocket->abort();
    
    // If we are server, we need to handle readyRead differently? 
    // Actually, in Relay Mode, we use clientSocket for EVERYTHING.
    // So we need to route traffic based on isRelayServer.
    
    clientSocket->connectToHost(host, port);
}

void FileTransfer::onConnected()
{
    if (isRelayMode) {
        onRelayConnected();
    } else {
        onRequestList();
    }
}

void FileTransfer::onRelayConnected()
{
    QString cmd;
    if (isRelayServer) {
        // Register as File Server
        cmd = "REGISTER " + relayId + "-FILE\n";
    } else {
        // Connect to File Server
        cmd = "CONNECT " + relayId + "-FILE\n";
    }
    clientSocket->write(cmd.toUtf8());
}

// --- Server Logic (Direct Mode) ---

void FileTransfer::onNewConnection()
{
    if (serverConnection) serverConnection->deleteLater();
    serverConnection = server->nextPendingConnection();
    connect(serverConnection, &QTcpSocket::readyRead, this, &FileTransfer::onServerReadyRead);
}

void FileTransfer::processPacket(QTcpSocket *socket, QDataStream &in)
{
    quint8 type;
    in >> type;
    
    if (type == 1) { // List Request
        // Send List
        QDir dir(QDir::currentPath());
        QStringList files = dir.entryList(QDir::Files);
        
        QByteArray block;
        QDataStream out(&block, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_5_0);
        
        out << (quint32)0;
        out << (quint8)2; // List Response
        out << files;
        out.device()->seek(0);
        out << (quint32)(block.size() - sizeof(quint32));
        
        socket->write(block);
        
    } else if (type == 3) { // Download Request
        QString fileName;
        in >> fileName;
        
        QFile file(fileName);
        if (file.open(QIODevice::ReadOnly)) {
            QByteArray data = file.readAll();
            
            QByteArray block;
            QDataStream out(&block, QIODevice::WriteOnly);
            out.setVersion(QDataStream::Qt_5_0);
            
            out << (quint32)0;
            out << (quint8)4; // File Data
            out << fileName;
            out << data;
            out.device()->seek(0);
            out << (quint32)(block.size() - sizeof(quint32));
            
            socket->write(block);
        }
    }
}

void FileTransfer::onServerReadyRead()
{
    QDataStream in(serverConnection);
    in.setVersion(QDataStream::Qt_5_0);
    
    static quint32 serverBlockSize = 0;
    
    while (true) {
        if (serverBlockSize == 0) {
            if (serverConnection->bytesAvailable() < sizeof(quint32)) return;
            in >> serverBlockSize;
        }
        if (serverConnection->bytesAvailable() < serverBlockSize) return;
        
        QByteArray data = serverConnection->read(serverBlockSize);
        QDataStream packet(data);
        packet.setVersion(QDataStream::Qt_5_0);
        
        processPacket(serverConnection, packet);
        
        serverBlockSize = 0;
    }
}

void FileTransfer::sendFileList()
{
    // Moved to processPacket for reusability
}

void FileTransfer::sendFile(const QString &fileName)
{
     // Moved to processPacket for reusability
}

// --- Client Logic ---

void FileTransfer::onRequestList()
{
    if (clientSocket->state() != QAbstractSocket::ConnectedState) return;
    
    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_5_0);
    
    out << (quint32)0;
    out << (quint8)1; // List Request
    out.device()->seek(0);
    out << (quint32)(block.size() - sizeof(quint32));
    
    clientSocket->write(block);
}

void FileTransfer::onDownloadFile(QListWidgetItem *item)
{
    if (clientSocket->state() != QAbstractSocket::ConnectedState) return;
    
    QString fileName = item->text();
    
    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_5_0);
    
    out << (quint32)0;
    out << (quint8)3; // Download Request
    out << fileName;
    out.device()->seek(0);
    out << (quint32)(block.size() - sizeof(quint32));
    
    clientSocket->write(block);
}

void FileTransfer::onClientReadyRead()
{
    // Relay Handshake Check
    if (isRelayMode && nextBlockSize == 0) {
        QByteArray peek = clientSocket->peek(20);
        if (peek.startsWith("OK CONNECTED") || peek.startsWith("OK REGISTERED")) {
             clientSocket->readLine(); // Consume
             
             if (isRelayServer) {
                 // If we are server, we just wait for commands
             } else {
                 // If we are client, we request list
                 onRequestList();
             }
             return;
        }
        if (peek.startsWith("ERROR")) {
             // Handle error
             clientSocket->readLine();
             return;
        }
    }

    QDataStream in(clientSocket);
    in.setVersion(QDataStream::Qt_5_0);
    
    while (true) {
        if (nextBlockSize == 0) {
            if (clientSocket->bytesAvailable() < sizeof(quint32)) return;
            in >> nextBlockSize;
        }
        if (clientSocket->bytesAvailable() < nextBlockSize) return;
        
        QByteArray data = clientSocket->read(nextBlockSize);
        QDataStream packet(data);
        packet.setVersion(QDataStream::Qt_5_0);
        
        // If we are Relay Server, we process requests here
        if (isRelayMode && isRelayServer) {
             processPacket(clientSocket, packet);
        } else {
            // We are Client (Direct or Relay)
            quint8 type;
            packet >> type;
            
            if (type == 2) { // List Response
                QStringList files;
                packet >> files;
                fileListWidget->clear();
                fileListWidget->addItems(files);
            } else if (type == 4) { // File Data
                QString fileName;
                QByteArray fileData;
                packet >> fileName >> fileData;
                
                QString savePath = QFileDialog::getSaveFileName(this, "Save File", fileName);
                if (!savePath.isEmpty()) {
                    QFile file(savePath);
                    if (file.open(QIODevice::WriteOnly)) {
                        file.write(fileData);
                        QMessageBox::information(this, "Success", "File saved!");
                    }
                }
            }
        }
        
        nextBlockSize = 0;
    }
}
