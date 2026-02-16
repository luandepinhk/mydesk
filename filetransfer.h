#ifndef FILETRANSFER_H
#define FILETRANSFER_H

#include <QWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QListWidget>

class FileTransfer : public QWidget
{
    Q_OBJECT
public:
    explicit FileTransfer(QWidget *parent = nullptr);
    void startServer(int port = 12346);
    void connectToServer(const QString &ip, int port = 12346);
    void connectToRelay(const QString &host, int port, const QString &id, bool isServerMode); // New

private slots:
    // Server Side
    void onNewConnection();
    void onServerReadyRead();
    
    // Relay Support
    void onRelayConnected(); // New

    // Client Side
    void onConnected();
    void onClientReadyRead();
    void onRequestList();
    void onDownloadFile(QListWidgetItem *item);

private:
    // Server
    QTcpServer *server;
    QTcpSocket *serverConnection; // Simple 1:1 for demo
    
    // Client
    QTcpSocket *clientSocket;
    quint32 nextBlockSize;
    
    // Relay State
    bool isRelayMode;
    QString relayId;
    bool isRelayServer; // True if acting as file host in relay mode
    
    // UI
    QListWidget *fileListWidget;
    QString currentDownloadPath;
    
    void sendFileList();
    void sendFile(const QString &fileName);
    void processPacket(QTcpSocket *socket, QDataStream &in);
};

#endif // FILETRANSFER_H
