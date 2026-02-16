#include "mainwindow.h"
#include "ui_mainwindow.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QLineEdit>
#include <QLabel>
#include <QCheckBox>
#include <QTabWidget>
#include <QScrollArea>
#include <QGroupBox>
#include <QSettings>
#include <QCoreApplication>
#include <QDir>
#include <QNetworkInterface>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QUrl>
#include <QListWidget>
#include <QTcpSocket>
#include "bridge.h"

// 使用说明（简版）：
// 1. 角色分配：
//    - 香港电脑：被控端（Server）。建议开启“Run at Startup”，在“Internet Connection (Relay)”里设置 Relay IP 和 My ID，勾选“Auto Connect”，点击“Register ID”。
//    - 深圳电脑：主控端（Client）。在“Target”输入直连 IP（同局域网）或在“OR ID”下拉选择目标 ID（跨网），点击“Connect”。
// 2. 常用操作：
//    - 局域网直连：被控端点击“Start Listening”；主控端在“Target”填被控端 IP，点击“Connect”。
//    - 互联网连接：被控端“Register ID”完成注册；主控端在“OR ID”选择被控端的 My ID，点击“Connect”。
//    - 断开连接：点击“Disconnect”。
//    - 文件传输：切到“File Transfer”页，服务端注册后，客户端选择目标 ID 或 IP 连接进行传输。

MainWindow::MainWindow(QWidget *parent) :
    QMainWindow(parent),
    ui(new Ui::MainWindow),
    server(new Server(this)),
    client(new Client(this)),
    fileTransfer(new FileTransfer(this))
{
    ui->setupUi(this);
    
    // Start local Relay Bridge (For testing)
    Bridge *localBridge = new Bridge(this);
    localBridge->start(8888);
    
    // Setup Central Widget
    QWidget *central = new QWidget(this);
    setCentralWidget(central);
    QVBoxLayout *mainLayout = new QVBoxLayout(central);
    
    // Global Settings
    QHBoxLayout *settingsLayout = new QHBoxLayout();
    editRelayHost = new QLineEdit("", this);
    editRelayHost->setToolTip("中转服务器 IP（Relay Server IP），用于跨网连接与UDP加速");
    settingsLayout->addWidget(new QLabel("Relay Server IP:"));
    settingsLayout->addWidget(editRelayHost);
    
    chkAutoStart = new QCheckBox("Run at Startup", this);
    chkAutoStart->setToolTip("开机自启（被控端建议开启）");
    connect(chkAutoStart, &QCheckBox::stateChanged, this, &MainWindow::onAutoStartChanged);
    settingsLayout->addWidget(chkAutoStart);
    
    mainLayout->addLayout(settingsLayout);
    
    // Network Status
    QGroupBox *grpNet = new QGroupBox("Network Status", this);
    QHBoxLayout *netLayout = new QHBoxLayout(grpNet);
    editLocalIp = new QLineEdit(this);
    editLocalIp->setReadOnly(true);
    editLocalIp->setPlaceholderText("Local IP");
    editLocalIp->setToolTip("本机局域网IP（每3秒自动检测刷新）");
    editPublicIp = new QLineEdit(this);
    editPublicIp->setReadOnly(true);
    editPublicIp->setPlaceholderText("Public IP");
    editPublicIp->setToolTip("本机公网IP（每3秒自动检测刷新）");
    netLayout->addWidget(new QLabel("Local:"));
    netLayout->addWidget(editLocalIp);
    netLayout->addWidget(new QLabel("Public:"));
    netLayout->addWidget(editPublicIp);
    mainLayout->addWidget(grpNet);
    
    // Multi-interface list
    netList = new QListWidget(this);
    netList->setMinimumHeight(80);
    mainLayout->addWidget(netList);
    
    tabWidget = new QTabWidget(this);
    mainLayout->addWidget(tabWidget);
    
    // --- Server Tab ---
    QWidget *serverTab = new QWidget();
    QVBoxLayout *serverLayout = new QVBoxLayout(serverTab);
    
    // Direct Mode
    QGroupBox *grpDirect = new QGroupBox("Direct Connection (LAN)", serverTab);
    QVBoxLayout *layoutDirect = new QVBoxLayout(grpDirect);
    btnStartServer = new QPushButton("Start Listening (Port 12345)", grpDirect);
    btnStartServer->setToolTip("在局域网内开启被控端监听（端口12345）");
    connect(btnStartServer, &QPushButton::clicked, this, &MainWindow::onStartServer);
    layoutDirect->addWidget(btnStartServer);
    serverLayout->addWidget(grpDirect);
    
    // Relay Mode
    QGroupBox *grpRelay = new QGroupBox("Internet Connection (Relay)", serverTab);
    QHBoxLayout *layoutRelay = new QHBoxLayout(grpRelay);
    editMyId = new QLineEdit("HK-OFFICE", grpRelay);
    editMyId->setToolTip("我的设备ID（如：HK-OFFICE），用于在中转服务器进行标识与连接");
    btnConnectRelay = new QPushButton("Register ID", grpRelay);
    btnConnectRelay->setToolTip("注册到中转服务器（Relay），用于互联网远程连接");
    chkAutoConnectRelay = new QCheckBox("Auto Connect", grpRelay);
    chkAutoConnectRelay->setToolTip("启动时自动向中转服务器注册该ID");
    connect(btnConnectRelay, &QPushButton::clicked, this, &MainWindow::onConnectRelay);
    layoutRelay->addWidget(new QLabel("My ID:"));
    layoutRelay->addWidget(editMyId);
    layoutRelay->addWidget(chkAutoConnectRelay);
    layoutRelay->addWidget(btnConnectRelay);
    serverLayout->addWidget(grpRelay);
    
    serverLayout->addStretch();
    tabWidget->addTab(serverTab, "Share Screen (Server)");
    
    // --- Client Tab ---
    QWidget *clientTab = new QWidget();
    QVBoxLayout *clientLayout = new QVBoxLayout(clientTab);
    
    QHBoxLayout *connLayout = new QHBoxLayout();
    
    // IP Input
    editIp = new QLineEdit("", clientTab);
    editIp->setPlaceholderText("Direct IP");
    editIp->setToolTip("直连目标的IP地址（同局域网使用）");
    
    // ID Input
    comboTargetId = new QComboBox(clientTab);
    comboTargetId->setEditable(true);
    comboTargetId->lineEdit()->setPlaceholderText("Target ID");
    comboTargetId->setMinimumContentsLength(12);
    comboTargetId->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLength);
    comboTargetId->setToolTip("通过中转连接的目标设备ID（跨网使用）");
    
    btnConnect = new QPushButton("Connect", clientTab);
    btnConnect->setToolTip("发起远程连接（优先使用 OR ID；若为空则尝试直连IP）");
    btnDisconnect = new QPushButton("Disconnect", clientTab);
    btnDisconnect->setToolTip("断开当前远程会话，并停止重连");
    btnDisconnect->setEnabled(false);
    connect(btnConnect, &QPushButton::clicked, this, &MainWindow::onConnectToServer);
    connect(btnDisconnect, &QPushButton::clicked, this, &MainWindow::onDisconnect);
    
    connLayout->addWidget(new QLabel("Target:"));
    connLayout->addWidget(editIp);
    connLayout->addWidget(new QLabel("OR ID:"));
    connLayout->addWidget(comboTargetId);
    connLayout->addWidget(btnConnect);
    connLayout->addWidget(btnDisconnect);
    
    screenLabel = new RemoteScreenWidget(clientTab);
    screenLabel->setText("Remote Screen will appear here");
    screenLabel->setAlignment(Qt::AlignCenter);
    screenLabel->setMinimumSize(800, 600);
    screenLabel->setStyleSheet("border: 1px solid black; background: #eee;");
    screenLabel->setToolTip("远程屏幕显示区：显示被控端桌面画面，支持鼠标键盘控制");
    
    QScrollArea *scrollArea = new QScrollArea(clientTab);
    scrollArea->setWidget(screenLabel);
    scrollArea->setWidgetResizable(true);
    
    clientLayout->addLayout(connLayout);
    clientLayout->addWidget(scrollArea);
    
    tabWidget->addTab(clientTab, "Remote Control (Client)");
    
    // --- File Transfer Tab ---
    tabWidget->addTab(fileTransfer, "File Transfer");
    
    client->setDisplayLabel(screenLabel);
    
    // IP Refresh setup
    netMgr = new QNetworkAccessManager(this);
    ipRefreshTimer = new QTimer(this);
    ipRefreshTimer->setInterval(3000);
    connect(ipRefreshTimer, &QTimer::timeout, this, &MainWindow::onRefreshIp);
    connect(netMgr, &QNetworkAccessManager::finished, this, &MainWindow::onPublicIpReply);
    ipRefreshTimer->start();
    onRefreshIp();
    ipRequestStage = 0;
    
    // Check Auto Start Status
    QSettings settings("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    if (settings.contains("MyDesk")) {
        chkAutoStart->setChecked(true);
    }
    
    resize(1024, 768);
    
    loadSettings();
}

MainWindow::~MainWindow()
{
    saveSettings();
    delete ui;
}

void MainWindow::onStartServer()
{
    server->startServer(); // 12345
    server->startUdpServer(12345); // Start UDP for Screen Sharing
    fileTransfer->startServer(); // 12346
    btnStartServer->setText("Sharing (Direct Mode)...");
    btnStartServer->setEnabled(false);
}

void MainWindow::onConnectRelay()
{
    QString host = editRelayHost->text();
    QString myId = editMyId->text();
    server->connectToRelay(host, 8888, myId);
    fileTransfer->connectToRelay(host, 8888, myId, true); // Register as File Server
    btnConnectRelay->setText("Registered (Auto-Reconnect ON)");
    btnConnectRelay->setEnabled(false);
}

void MainWindow::onConnectToServer()
{
    QString host = editRelayHost->text();
    QString targetIp = editIp->text();
    QString targetId = comboTargetId->currentText();
    
    // Add to History
    if (!targetId.isEmpty() && comboTargetId->findText(targetId) == -1) {
        comboTargetId->addItem(targetId);
    }
    
    // Prefer Relay Mode when ID is provided
    if (!targetId.isEmpty()) {
        client->connectToRelay(host, 8888, targetId);
        fileTransfer->connectToRelay(host, 8888, targetId, false); // Connect as File Client
    } else if (!targetIp.isEmpty()) {
        client->connectToServer(targetIp);
        fileTransfer->connectToServer(targetIp);
    } else {
        btnConnect->setText("Connect");
        btnDisconnect->setEnabled(false);
        return;
    }
    
    btnConnect->setText("Connecting...");
    btnConnect->setEnabled(false);
    btnDisconnect->setEnabled(true);
}

void MainWindow::onAutoStartChanged(int state)
{
    QSettings settings("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    QString appPath = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    
    if (state == Qt::Checked) {
        settings.setValue("MyDesk", appPath);
    } else {
        settings.remove("MyDesk");
    }
}

void MainWindow::onRefreshIp()
{
    QString localIp;
    netList->clear();
    socketRow.clear();
    socketStage.clear();
    
    // Enumerate interfaces and their IPv4 addresses
    const auto ifaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface &iface : ifaces) {
        if (!(iface.flags() & QNetworkInterface::IsUp) ||
            !(iface.flags() & QNetworkInterface::IsRunning))
            continue;
        for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
            QHostAddress addr = entry.ip();
            if (addr.protocol() != QAbstractSocket::IPv4Protocol) continue;
            if (addr == QHostAddress::LocalHost) continue;
            QString s = addr.toString();
            if (s.startsWith("169.254.")) continue;
            if (localIp.isEmpty()) localIp = s;
            
            // Add row
            int row = netList->count();
            netList->addItem(QString("%1: %2 -> querying...").arg(iface.humanReadableName(), s));
            
            // Per-interface public IP test via HTTP GET using bound socket
            QTcpSocket *sock = new QTcpSocket(this);
            socketRow[sock] = row;
            socketStage[sock] = 0;
            socketBuf[sock].clear();
            sock->bind(addr, 0);
            connect(sock, &QTcpSocket::connected, [this, sock](){
                int stage = socketStage.value(sock, 0);
                if (stage == 0) {
                    QByteArray req = "GET /?format=text HTTP/1.1\r\nHost: api.ipify.org\r\nConnection: close\r\n\r\n";
                    sock->write(req);
                } else if (stage == 1) {
                    QByteArray req = "GET / HTTP/1.1\r\nHost: ipv4.icanhazip.com\r\nConnection: close\r\n\r\n";
                    sock->write(req);
                } else if (stage == 2) {
                    QByteArray req = "GET /ip HTTP/1.1\r\nHost: ifconfig.me\r\nConnection: close\r\n\r\n";
                    sock->write(req);
                }
            });
            connect(sock, &QTcpSocket::readyRead, [this, sock](){
                socketBuf[sock].append(sock->readAll());
                QString body = QString::fromUtf8(socketBuf.value(sock));
                int idx = body.lastIndexOf("\r\n\r\n");
                QString payload = idx >= 0 ? body.mid(idx+4).trimmed() : QString();
                if (!payload.isEmpty() && payload.size() < 64) {
                    int row = socketRow.value(sock, -1);
                    if (row >= 0) {
                        QListWidgetItem *item = netList->item(row);
                        QString prev = item->text();
                        int arrow = prev.indexOf("->");
                        if (arrow > 0) {
                            item->setText(prev.left(arrow+2) + " " + payload);
                        }
                    }
                    socketStage[sock] = -1;
                    sock->disconnectFromHost();
                }
            });
            connect(sock, QOverload<QAbstractSocket::SocketError>::of(&QTcpSocket::error), [this, sock](QAbstractSocket::SocketError){
                // Fallback endpoints
                int stage = socketStage.value(sock, 0) + 1;
                socketStage[sock] = stage;
                if (stage == 1) {
                    socketBuf[sock].clear();
                    sock->abort();
                    sock->connectToHost("ipv4.icanhazip.com", 80);
                } else if (stage == 2) {
                    socketBuf[sock].clear();
                    sock->abort();
                    sock->connectToHost("ifconfig.me", 80);
                } else {
                    int row = socketRow.value(sock, -1);
                    if (row >= 0) {
                        QListWidgetItem *item = netList->item(row);
                        item->setText(item->text().replace("querying...", "unavailable"));
                    }
                    sock->deleteLater();
                }
            });
            connect(sock, &QTcpSocket::disconnected, [this, sock](){
                int stage = socketStage.value(sock, 0);
                if (stage < 0) { // success path cleanup
                    socketBuf.remove(sock);
                    socketRow.remove(sock);
                    socketStage.remove(sock);
                    sock->deleteLater();
                    return;
                }
                QString body = QString::fromUtf8(socketBuf.value(sock));
                int idx = body.lastIndexOf("\r\n\r\n");
                QString payload = idx >= 0 ? body.mid(idx+4).trimmed() : body.trimmed();
                if (!payload.isEmpty() && payload.size() < 64) {
                    int row = socketRow.value(sock, -1);
                    if (row >= 0) {
                        QListWidgetItem *item = netList->item(row);
                        QString prev = item->text();
                        int arrow = prev.indexOf("->");
                        if (arrow > 0) {
                            item->setText(prev.left(arrow+2) + " " + payload);
                        }
                    }
                    socketStage[sock] = -1;
                    socketBuf.remove(sock);
                    sock->deleteLater();
                    return;
                }
                // fallback on disconnect when no payload parsed
                int nextStage = stage + 1;
                socketStage[sock] = nextStage;
                if (nextStage == 1) {
                    socketBuf[sock].clear();
                    sock->abort();
                    sock->connectToHost("ipv4.icanhazip.com", 80);
                } else if (nextStage == 2) {
                    socketBuf[sock].clear();
                    sock->abort();
                    sock->connectToHost("ifconfig.me", 80);
                } else {
                    int row = socketRow.value(sock, -1);
                    if (row >= 0) {
                        QListWidgetItem *item = netList->item(row);
                        item->setText(item->text().replace("querying...", "unavailable"));
                    }
                    socketBuf.remove(sock);
                    socketRow.remove(sock);
                    socketStage.remove(sock);
                    sock->deleteLater();
                }
            });
            sock->connectToHost("api.ipify.org", 80);
        }
    }
    editLocalIp->setText(localIp);
    if (editIp->text().isEmpty() && !localIp.isEmpty())
        editIp->setText(localIp);
    
    ipRequestStage = 0;
    QNetworkRequest req(QUrl("http://api.ipify.org?format=text"));
    req.setAttribute(QNetworkRequest::FollowRedirectsAttribute, true);
    netMgr->get(req);
}

void MainWindow::onPublicIpReply(QNetworkReply *reply)
{
    if (reply->error() == QNetworkReply::NoError) {
        QString text = QString::fromUtf8(reply->readAll()).trimmed();
        if (!text.isEmpty()) {
            editPublicIp->setText(text);
            reply->deleteLater();
            return;
        }
    }
    // Fallback endpoints (HTTP only to避免SSL依赖)
    ipRequestStage++;
    QUrl next;
    if (ipRequestStage == 1) next = QUrl("http://ipv4.icanhazip.com");
    else if (ipRequestStage == 2) next = QUrl("http://ifconfig.me/ip");
    else {
        reply->deleteLater();
        return;
    }
    QNetworkRequest req(next);
    req.setAttribute(QNetworkRequest::FollowRedirectsAttribute, true);
    netMgr->get(req);
    reply->deleteLater();
}
void MainWindow::onDisconnect()
{
    client->disconnectFromRemote();
    btnConnect->setText("Connect");
    btnConnect->setEnabled(true);
    btnDisconnect->setEnabled(false);
    if (screenLabel) {
        screenLabel->setText("Remote Screen will appear here");
        screenLabel->setPixmap(QPixmap());
    }
}

void MainWindow::saveSettings()
{
    QSettings settings("MyDesk", "Config");
    settings.setValue("RelayHost", editRelayHost->text());
    settings.setValue("MyId", editMyId->text());
    settings.setValue("TargetId", comboTargetId->currentText());
    settings.setValue("AutoConnectRelay", chkAutoConnectRelay->isChecked());
    
    // Save Target ID History
    QStringList history;
    for (int i = 0; i < comboTargetId->count(); ++i) {
        history << comboTargetId->itemText(i);
    }
    settings.setValue("TargetIdHistory", history);
}

void MainWindow::loadSettings()
{
    QSettings settings("MyDesk", "Config");
    editRelayHost->setText(settings.value("RelayHost", "127.0.0.1").toString());
    editMyId->setText(settings.value("MyId", "HK-OFFICE").toString());
    
    // Load Target ID History
    QStringList history = settings.value("TargetIdHistory").toStringList();
    comboTargetId->addItems(history);
    comboTargetId->setEditText(settings.value("TargetId", "").toString());
    
    chkAutoConnectRelay->setChecked(settings.value("AutoConnectRelay", false).toBool());
    
    if (chkAutoConnectRelay->isChecked()) {
        onConnectRelay();
    }
    
    if (comboTargetId->count() == 0) {
        comboTargetId->addItem("SZ-PC1");
        comboTargetId->addItem("SZ-PC2");
        comboTargetId->addItem("HK-OFFICE");
    }
    
    // Initialize direct IP field with detected local IP if available
    if (!editLocalIp->text().isEmpty())
        editIp->setText(editLocalIp->text());
}
