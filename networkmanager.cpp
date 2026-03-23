#include "networkmanager.h"
#include <QTime>
#include <QDebug>

NetworkManager::NetworkManager(QObject *parent)
  : QObject(parent)
  , socket(nullptr)
  , heartbeatTimer(nullptr)
  , serverPort(0)
  , connected(false)
{
    socket = new QTcpSocket(this);

    connect(socket, &QTcpSocket::readyRead, this, &NetworkManager::onReadyRead);
    connect(socket, &QTcpSocket::stateChanged, this, &NetworkManager::onSocketStateChanged);
    connect(socket, QOverload<QAbstractSocket::SocketError>::of(&QTcpSocket::error), this, &NetworkManager::onSocketError);

    heartbeatTimer = new QTimer(this);
    heartbeatTimer->setInterval(10000);
    connect(heartbeatTimer, &QTimer::timeout, this, &NetworkManager::sendHeartbeat);
}

NetworkManager::~NetworkManager()
{
    disconnectFromServer();
}

void NetworkManager::connectToServer(const QString &ip, qint16 port)
{
    if (socket->state() != QAbstractSocket::UnconnectedState) socket->abort();
    serverIp = ip;
    serverPort = port;
    socket->connectToHost(ip, port);
}

void NetworkManager::disconnectFromServer()
{
    if (heartbeatTimer && heartbeatTimer->isActive()) heartbeatTimer->stop();
    if (socket && socket->state() != QAbstractSocket::UnconnectedState) socket->disconnectFromHost();
    connected = false;
}

void NetworkManager::sendControlCommand(int cmd, const QVariant &value)
{
    if (!connected)
    {
        //emit errorOccurred("未连接到服务器");
        return;
    }

    QJsonObject json;
    json["type"] = "control";
    json["command"] = cmd;

    if (value.isValid())
    {
        if (value.type() == QVariant::Int) json["value"] = value.toInt();
        else if (value.type() == QVariant::Double) json["value"] = value.toDouble();
        else if (value.type() == QVariant::String) json["value"] = value.toString();
        else if (value.type() == QVariant::Bool) json["value"] = value.toBool();
    }
    QJsonDocument doc(json);
    QString data = doc.toJson(QJsonDocument::Compact) + "\n";
    qDebug() << "发送控制命令：" << data;
    socket->write(data.toUtf8());
}

void NetworkManager::sendHeartbeat()
{
    if (!connected) return;
    QJsonObject json;
    json["type"] = "heartbeat";
    json["timestamp"] = QTime::currentTime().toString("hh:mm:ss");
    QJsonDocument doc(json);
    QString data = doc.toJson(QJsonDocument::Compact) + "\n";
    socket->write(data.toUtf8());
}

void NetworkManager::onSocketStateChanged(QAbstractSocket::SocketState state)
{
    QString stateStr;
    switch (state)
    {
    case QAbstractSocket::UnconnectedState:
        stateStr = "未连接";
        connected = false;
        if (heartbeatTimer->isActive()) heartbeatTimer->stop();
        emit connectionChanged(false, "已断开连接");
        break;

    case QAbstractSocket::ConnectedState:
        stateStr = "已连接";
        connected = true;
        heartbeatTimer->start();
        emit connectionChanged(true, "成功连接到服务器");
        break;

    case QAbstractSocket::HostLookupState:
        stateStr = "正在查找主机...";
        break;

    case QAbstractSocket::ConnectingState:
        stateStr = "正在连接...";
        break;

    case QAbstractSocket::ClosingState:
        stateStr = "正在关闭连接...";
        break;

    default:
        stateStr = "未知状态";
        break;
    }
    qDebug() << "Socket状态改变：" << stateStr;
}

void NetworkManager::onSocketError(QAbstractSocket::SocketError error)
{
    Q_UNUSED(error);

    QString errorStr = socket->errorString();
    qDebug() << "Socket错误：" << errorStr;
    emit errorOccurred(errorStr);
}

void NetworkManager::onReadyRead()
{
    while (socket->canReadLine())
    {
        QByteArray line = socket->readLine().trimmed();
        if (line.isEmpty()) continue;
        qDebug() << "收到数据:" << line;
        parseData(line);
    }
}

bool NetworkManager::parseData(const QByteArray &data)
{
    QJsonParseError error;
    QJsonDocument doc = QJsonDocument::fromJson(data, &error);

    if (error.error != QJsonParseError::NoError)
    {
        qDebug() << "JSON解析错误：" << error.errorString();
        return false;
    }
    if (!doc.isObject())
    {
        qDebug() << "数据格式错误：不是JSON对象";
        return false;
    }

    QJsonObject obj = doc.object();
    if (!obj.contains("type"))
    {
        qDebug() << "数据格式错误：缺少type字段";
        return false;
    }

    QString type = obj["type"].toString();
    if (type == "data")
    {
        if (obj.contains("temperature") && obj.contains("humidity"))
        {
            float temperature = obj["temperature"].toDouble();
            float humidity = obj["humidity"].toDouble();
            emit dataReceived(temperature, humidity);
            return true;
        }
    }
    else if (type == "alert")
    {
        if (obj.contains("message"))
        {
            QString message = obj["message"].toString();
            emit alertReceived(message);
            return true;
        }
    }
    else if (type == "response")
    {
            if (obj.contains("status") && obj.contains("message"))
            {
                QString status = obj["status"].toString();
                QString message = obj["message"].toString();

                qDebug() << "服务器响应:" << status << "-" << message;
                return true;
            }
    }
    return false;
}


