#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QComboBox>
#include "server.h"
#include "client.h"
#include "filetransfer.h"
#include "remotescreenwidget.h"

namespace Ui {
class MainWindow;
}

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabWidget;
class QTimer;
class QNetworkAccessManager;
class QNetworkReply;
class QListWidget;
class QTcpSocket;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    // 操作：服务器端（被控端/香港电脑）点击“Start Listening”以局域网分享；
    // 或在“Internet Connection (Relay)”中填入 Relay IP、设置 My ID，勾选 Auto Connect，再点击“Register ID”进行公网注册。
    void onStartServer();
    // 操作：客户端（主控端/深圳电脑）在“Target”填写直连 IP，或在“OR ID”下拉框选择目标 ID，点击“Connect”发起连接。
    void onConnectToServer();
    // 操作：服务器端注册到中转（Bridge），用于跨网连接。
    void onConnectRelay();
    // 操作：勾选/取消“Run at Startup”，实现开机自启。
    void onAutoStartChanged(int state);
    // 设置：保存当前界面配置（Relay IP、My ID、目标 ID 历史、是否自动连接）。
    void saveSettings();
    // 设置：加载配置，首次运行会在“OR ID”预置 SZ-PC1、SZ-PC2、HK-OFFICE 示例。
    void loadSettings();
    // 操作：客户端断开当前远程会话，停止重连并恢复按钮状态。
    void onDisconnect();
    void onRefreshIp();
    void onPublicIpReply(QNetworkReply *reply);

private:
    Ui::MainWindow *ui;
    
    Server *server;
    Client *client;
    FileTransfer *fileTransfer;
    
    // UI Elements
    QTabWidget *tabWidget;
    
    // Server Tab
    QPushButton *btnStartServer;
    QLineEdit *editMyId;
    QPushButton *btnConnectRelay;
    
    // Client Tab
    QLineEdit *editIp;
    QComboBox *comboTargetId;
    QPushButton *btnConnect;
    QPushButton *btnDisconnect;
    
    RemoteScreenWidget *screenLabel;

    // Settings
    QLineEdit *editRelayHost;
    QCheckBox *chkAutoStart;
    QCheckBox *chkAutoConnectRelay;
    
    // Network Status
    QLineEdit *editLocalIp;
    QLineEdit *editPublicIp;
    QTimer *ipRefreshTimer;
    QNetworkAccessManager *netMgr;
    int ipRequestStage;
    
    // Multi-interface public IP detection
    QListWidget *netList;
    QMap<QTcpSocket*, int> socketRow;
    QMap<QTcpSocket*, int> socketStage;
    QMap<QTcpSocket*, QByteArray> socketBuf;
};

#endif // MAINWINDOW_H
