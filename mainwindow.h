#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QtCharts>
#include <QLabel>
#include <QTimer>
#include <QTime>
#include <QFont>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include "networkmanager.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

// 使用命名空间
QT_CHARTS_USE_NAMESPACE

enum VideoCommand
{
    CMD_START_VIDEO = 1,
    CMD_STOP_VIDEO = 2,
    CMD_SET_RESOLUTION = 3
};

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    //图表相关槽函数
    void onClearChartButtonClicked();
    void onShowTempCurveChanged(int state);
    void onShowHumiCurveChanged(int state);

    //报警相关槽函数
    void onApplyThresholdButtonClicked();
    void onTestAlarmButtonClicked();

    //网络相关槽函数
    void onConnectButtonClicked();
    void onStartVideoButtonClicked();
    void onStopVideoButtonClicked();

    //网络管理器信号槽
    void onNetworkDataReceived(float temperature, float humidity);
    void onNetworkConnectionChanged(bool connected, const QString &message);
    void onNetworkErrorOccurred(const QString &error);
    void onNetworkAlertReceived(const QString &message);


    //更新状态栏内存信息
    void updateMemoryStatus();

    //模拟数据生成
    void generateSimulatedData();   //模拟用

    //其他槽函数
    void onResolutionChanged(const QString &resolution);
    void onExportDataButtonClicked();

private:
    Ui::MainWindow *ui;

    //状态栏lable
    QLabel* statusConnectionLabel;
    QLabel* statusVideoLabel;
    QLabel* statusTimeLabel;
    QLabel* statusMemoryLabel;

    //定时器
    QTimer* timeTimer;
    QTimer* memoryTimer;
    QTimer* simulateTimer;  //模拟用

    //网络管理
    NetworkManager* networkManager;
    QNetworkAccessManager* videoManager;
    QNetworkReply* videoReply;
    bool isConnected;
    bool videoStreaming;

    //图表变量
    QChart* chart;
    QLineSeries* tempSeries;
    QLineSeries* humiSeries;
    QValueAxis* axisX;
    QValueAxis* axisY;
    int timeCount = 0;  //x轴时间计数

    //报警变量
    struct AlarmThreshold {
        double tempHigh = 30.0;
        double tempLow = 10.0;
        int humiHigh = 80;
        int humiLow = 30;
    } alarmThreshold;
    struct AlarmStatus {
        bool tempHighAlarm = false;
        bool tempLowAlarm = false;
        bool humiHighAlarm = false;
        bool humiLowAlarm = false;
        bool isAlarming = false;
        QTime alarmStartTime;
    } alarmStatus;

    bool isAlarmTesting = false; //报警测试模式标记

    QVector<float> temperatureHistory;
    QVector<float> humidityHistory;
    const int historySize = 10;

    QVector<QDateTime> dataTimestamps;
    QVector<float> dataTemperatures;
    QVector<float> dataHumidities;

    //添加日志
    void addLog(const QString &message);
    void showAlarmMessageBox(const QString &title, const QString &message);

    //初始化
    void initChart();
    void initConnections();
    void initAlarmThresholds();
    void initNetwork();

    //更新图表数据
    void updateChart(float temperature, float humidity);

    //报警相关函数
    void checkAlarm(float temperature, float humidity);  // 检查报警条件
    void updateAlarmUI();         // 更新报警UI显示
    void triggerAlarm(bool state, const QString &message); // 触发/解除报警

    //网络相关函数
    void updateConnectionUI(bool connected);
    void startVideoStream();
    void stopVideoStream();
    void onVideoStreamReadyRead();
};

#endif // MAINWINDOW_H
