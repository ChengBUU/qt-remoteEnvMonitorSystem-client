#ifndef NETWORKMANAGER_H
#define NETWORKMANAGER_H

#include <QObject>
#include <QTcpSocket>
#include <QTimer>
#include <QHostAddress>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonParseError>

class NetworkManager : public QObject
{
    Q_OBJECT

public:
    explicit NetworkManager(QObject *parent = nullptr);
    ~NetworkManager();

    void connectToServer(const QString &ip, qint16 port);
    void disconnectFromServer();
    void sendControlCommand(int cmd, const QVariant &value = QVariant());

signals:
    void dataReceived(float temperature, float humidity);
    void alertReceived(const QString &message);
    void connectionChanged(bool connected, const QString &message);
    void errorOccurred(const QString &error);

public slots:
    void sendHeartbeat();

private slots:
    void onSocketStateChanged(QAbstractSocket::SocketState state);
    void onSocketError(QAbstractSocket::SocketError error);
    void onReadyRead();

private:
    QTcpSocket *socket;
    QTimer *heartbeatTimer;
    QString serverIp;
    qint16 serverPort;
    bool connected;

    bool parseData(const QByteArray &data);
};

#endif // NETWORKMANAGER_H
