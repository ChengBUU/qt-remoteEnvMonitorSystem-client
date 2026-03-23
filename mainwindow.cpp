#include "mainwindow.h"
#include "ui_mainwindow.h"
#include <QDateTime>
#include <QFile>
#include <QTextStream>
#include <QSysInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QFileDialog>
#include <QDir>
#include <QMessageBox>
#include <QBuffer>
#include <QPixmap>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , networkManager(nullptr)
    , videoManager(nullptr)
    , videoReply(nullptr)
    , isConnected(false)
    , videoStreaming(false)
{
    ui->setupUi(this);

    //初始化状态栏
    statusConnectionLabel = new QLabel(this);
    statusVideoLabel = new QLabel(this);
    statusTimeLabel = new QLabel(this);
    statusMemoryLabel = new QLabel(this);

    statusConnectionLabel->setText("树莓派：未连接");
    statusVideoLabel->setText("视频: 未连接");
    statusTimeLabel->setText("时间: HH:mm:ss");
    statusMemoryLabel->setText("内存: -- MB");

    ui->statusbar->addPermanentWidget(statusConnectionLabel);
    ui->statusbar->addPermanentWidget(statusVideoLabel);
    ui->statusbar->addPermanentWidget(statusTimeLabel);
    ui->statusbar->addPermanentWidget(statusMemoryLabel);

    statusConnectionLabel->setMargin(20);
    statusVideoLabel->setMargin(20);
    statusTimeLabel->setMargin(20);
    statusMemoryLabel->setMargin(20);

    //初始化网络
    initNetwork();

    //初始化图表
    initChart();

    //初始化信号槽连接
    initConnections();

    //初始化报警阈值
    initAlarmThresholds();

    //定时器实时更新时间
    timeTimer = new QTimer(this);
    connect(timeTimer, &QTimer::timeout, this, [=](){
        QString currentTime = QTime::currentTime().toString("HH:mm:ss");
        statusTimeLabel->setText(QString("时间：%1").arg(currentTime));
    });
    timeTimer->start(1000);
    QString currentTime = QTime::currentTime().toString("HH:mm:ss");
    statusTimeLabel->setText(QString("时间：%1").arg(currentTime));

    //启动内存信息更新定时器
    memoryTimer = new QTimer(this);
    connect(memoryTimer, &QTimer::timeout, this, &MainWindow::updateMemoryStatus);
    memoryTimer->start(3000); //3秒更新一次
    updateMemoryStatus(); //立即更新一次

    //启动模拟数据定时器（模拟用）
    simulateTimer = new QTimer(this);
    connect(simulateTimer, &QTimer::timeout, this, &MainWindow::generateSimulatedData);
    simulateTimer->start(2000); //2秒更新一次模拟数据

    //添加启动日志
    addLog("系统启动成功");
    addLog("当前处于模拟数据模式");
    addLog("等待连接树莓派...");
}

MainWindow::~MainWindow()
{
    if (networkManager)
    {
        networkManager->disconnectFromServer();
    }

    if (videoReply)
    {
        videoReply->abort();
        videoReply->deleteLater();
    }
    delete ui;
}

//初始化图表
void MainWindow::initChart()
{
    if (!ui->envChartView)
    {
        addLog("错误：图表视图未找到");
        return;
    }
    //图表对象
    chart = new QChart();
    chart->setAnimationOptions(QChart::SeriesAnimations);
    chart->setTheme(QChart::ChartThemeLight);

    //温度曲线（红色）
    tempSeries = new QLineSeries();
    tempSeries->setName("温度（℃）");
    tempSeries->setColor(QColor(255, 100, 100));

    //湿度曲线（蓝色）
    humiSeries = new QLineSeries();
    humiSeries->setName("湿度（%）");
    humiSeries->setColor(QColor(100, 100, 255));

    //X轴
    axisX = new QValueAxis();
    axisX->setTitleText("时间（秒）");
    axisX->setLabelFormat("%d");
    axisX->setRange(0, 60);
    axisX->setTickCount(7);

    //Y轴
    axisY = new QValueAxis();
    //axisY->setTitleText("数值");
    axisY->setRange(-20, 100);

    //将温湿度和坐标轴添加到图表
    chart->addSeries(tempSeries);
    chart->addSeries(humiSeries);
    chart->addAxis(axisX, Qt::AlignBottom);
    chart->addAxis(axisY, Qt::AlignLeft);

    //将温湿度绑定到坐标轴
    tempSeries->attachAxis(axisX);
    tempSeries->attachAxis(axisY);
    humiSeries->attachAxis(axisX);
    humiSeries->attachAxis(axisY);

    //设置图表视图
    ui->envChartView->setChart(chart);
    ui->envChartView->setRenderHint(QPainter::Antialiasing);

    //定义通用图表字体
    QFont chartFont;
    chartFont.setPointSize(7);
    axisX->setLabelsFont(chartFont);
    axisX->setTitleFont(chartFont);
    axisY->setLabelsFont(chartFont);
    QLegend *legend = chart->legend();
    legend->setFont(chartFont);

    addLog("图表初始化完成");
}

//初始化信号槽连接
void MainWindow::initConnections()
{
    //图表相关按钮
    connect(ui->clearChartButton, &QPushButton::clicked, this, &MainWindow::onClearChartButtonClicked);
    connect(ui->showTempCurveCheck, &QCheckBox::stateChanged, this, &MainWindow::onShowTempCurveChanged);
    connect(ui->showHumiCurveCheck, &QCheckBox::stateChanged, this, &MainWindow::onShowHumiCurveChanged);

    //网络相关按钮
    connect(ui->connectButton, &QPushButton::clicked, this, &MainWindow::onConnectButtonClicked);
    connect(ui->startVideoButton, &QPushButton::clicked, this, &MainWindow::onStartVideoButtonClicked);
    connect(ui->stopVideoButton, &QPushButton::clicked, this, &MainWindow::onStopVideoButtonClicked);

    //日志相关按钮
    connect(ui->clearLogButton, &QPushButton::clicked, this, [=](){
        ui->logTextBrowser->clear();
        addLog("日志已清空");
    });

    connect(ui->saveLogButton, &QPushButton::clicked, this, [=](){
        QString defaultFileName = QString("log_%1.txt").arg(QDateTime::currentDateTime().toString("yyyyMMdd_hhmmss"));
        QString defaultPath = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
        QString initialFile = QDir(defaultPath).filePath(defaultFileName);
        QString selectedFilePath = QFileDialog::getSaveFileName(this, "保存日志文件", initialFile, "文本文件 (*.txt);;所有文件 (*.*)");

        if (selectedFilePath.isEmpty()) return;
        QFile file(selectedFilePath);
        if (file.open(QIODevice::WriteOnly | QIODevice::Text))
        {
            QTextStream stream(&file);
            stream << ui->logTextBrowser->toPlainText();
            file.close();
            addLog(QString("日志已保存到: %1").arg(QDir::toNativeSeparators(selectedFilePath)));
        }
        else addLog(QString("错误: 无法保存日志文件"));
    });

    //报警相关按钮
    connect(ui->applyThresholdButton, &QPushButton::clicked, this, &MainWindow::onApplyThresholdButtonClicked);
    connect(ui->testAlarmButton, &QPushButton::clicked, this, &MainWindow::onTestAlarmButtonClicked);

    //分辨率下拉框变化时发送命令
    connect(ui->videoResolutionCombo, &QComboBox::currentTextChanged,
            this, &MainWindow::onResolutionChanged);
    connect(ui->exportDataButton, &QPushButton::clicked, this, &MainWindow::onExportDataButtonClicked);
}

//初始化报警阈值
void MainWindow::initAlarmThresholds()
{
    //从UI控件读取初始值
    alarmThreshold.tempHigh = ui->tempHighThresholdSpin->value();
    alarmThreshold.tempLow = ui->tempLowThresholdSpin->value();
    alarmThreshold.humiHigh = ui->humiHighThresholdSpin->value();
    alarmThreshold.humiLow = ui->humiLowThresholdSpin->value();

    //初始化报警状态
    alarmStatus.tempHighAlarm = false;
    alarmStatus.tempLowAlarm = false;
    alarmStatus.humiHighAlarm = false;
    alarmStatus.humiLowAlarm = false;
    alarmStatus.isAlarming = false;

    //初始化报警UI
    ui->alarmStatusLabel->setText("正常");
    ui->alarmStatusLabel->setStyleSheet("color: green; font-weight: bold;");
}

void MainWindow::initNetwork()
{
    networkManager = new NetworkManager(this);

    connect(networkManager, &NetworkManager::dataReceived, this, &MainWindow::onNetworkDataReceived);
    connect(networkManager, &NetworkManager::alertReceived, this, &MainWindow::onNetworkAlertReceived);
    connect(networkManager, &NetworkManager::connectionChanged, this, &MainWindow::onNetworkConnectionChanged);
    connect(networkManager, &NetworkManager::errorOccurred, this, &MainWindow::onNetworkErrorOccurred);

    videoManager = new QNetworkAccessManager(this);
}

//图表更新数据
void MainWindow::updateChart(float temperature, float humidity)
{
    //温湿度数据点添加
    if (ui->showTempCurveCheck->isChecked()) tempSeries->append(timeCount, temperature);
    if (ui->showHumiCurveCheck->isChecked()) humiSeries->append(timeCount, humidity);

    //坐标轴自适应
    timeCount++;
    if (timeCount > 60) axisX->setRange(timeCount - 60, timeCount);
    else axisX->setRange(0, 60);
    if (temperature < axisY->min() || temperature > axisY->max())
    {
        double temp = static_cast<double>(temperature);
        double humi = static_cast<double>(humidity);
        double minVal = qMin(axisY->min(), qMin(temp, humi));
        double maxVal = qMax(axisY->max(), qMax(temp, humi));
        minVal -= 5;
        maxVal += 5;
        axisY->setRange(minVal, maxVal);
    }
}

//检查报警条件
void MainWindow::checkAlarm(float temperature, float humidity)
{
    if (isAlarmTesting) return;

    bool newTempHighAlarm = (temperature > alarmThreshold.tempHigh);
    bool newTempLowAlarm = (temperature < alarmThreshold.tempLow);
    bool newHumiHighAlarm = (humidity > alarmThreshold.humiHigh);
    bool newHumiLowAlarm = (humidity < alarmThreshold.humiLow);

    //检查报警状态是否有变化
    bool alarmChanged = false;
    QString alarmMessage;

    //当前温湿度与阈值对比检测
    if (newTempHighAlarm != alarmStatus.tempHighAlarm)
    {
        alarmStatus.tempHighAlarm = newTempHighAlarm;
        alarmChanged = true;
        if (newTempHighAlarm) alarmMessage = QString("高温报警：温度 %1°C 超过阈值 %2°C").arg(temperature, 0, 'f', 1).arg(alarmThreshold.tempHigh);
        else alarmMessage = "高温报警解除";
    }
    if (newTempLowAlarm != alarmStatus.tempLowAlarm)
    {
        alarmStatus.tempLowAlarm = newTempLowAlarm;
        alarmChanged = true;
        if (newTempLowAlarm) alarmMessage = QString("低温报警：温度 %1°C 低于阈值 %2°C").arg(temperature, 0, 'f', 1).arg(alarmThreshold.tempLow);
        else alarmMessage = "低温报警解除";
    }
    if (newHumiHighAlarm != alarmStatus.humiHighAlarm)
    {
        alarmStatus.humiHighAlarm = newHumiHighAlarm;
        alarmChanged = true;
        if (newHumiHighAlarm)alarmMessage = QString("高湿报警：湿度 %1% 超过阈值 %2%").arg(humidity, 0, 'f', 1).arg(alarmThreshold.humiHigh);
        else alarmMessage = "高湿报警解除";
    }
    if (newHumiLowAlarm != alarmStatus.humiLowAlarm)
    {
        alarmStatus.humiLowAlarm = newHumiLowAlarm;
        alarmChanged = true;
        if (newHumiLowAlarm) alarmMessage = QString("低湿报警：湿度 %1% 低于阈值 %2%").arg(humidity, 0, 'f', 1).arg(alarmThreshold.humiLow);
        else alarmMessage = "低湿报警解除";
    }

    //更新综合报警状态
    bool newIsAlarming = newTempHighAlarm || newTempLowAlarm || newHumiHighAlarm || newHumiLowAlarm;

    if (newIsAlarming != alarmStatus.isAlarming)
    {
        alarmStatus.isAlarming = newIsAlarming;
        if (newIsAlarming)
        {
            alarmStatus.alarmStartTime = QTime::currentTime();
            triggerAlarm(true, alarmMessage);
        }
        else
        {
            QString duration = QString::number(alarmStatus.alarmStartTime.secsTo(QTime::currentTime()));
            triggerAlarm(false, QString("所有报警已解除，持续时间 %1 秒").arg(duration));
        }
    }

    //更新报警UI显示
    updateAlarmUI();

    //如果有报警变化，记录日志
    if (alarmChanged && !alarmMessage.isEmpty())
    {
        addLog(alarmMessage);
    }
}

//更新报警UI显示
void MainWindow::updateAlarmUI()
{
    //更新报警状态标签
    if (alarmStatus.isAlarming)
    {
        //报警状态文本
        QStringList alarms;
        if (alarmStatus.tempHighAlarm) alarms << "高温";
        if (alarmStatus.tempLowAlarm) alarms << "低温";
        if (alarmStatus.humiHighAlarm) alarms << "高湿";
        if (alarmStatus.humiLowAlarm) alarms << "低湿";

        QString statusText = alarms.join("+") + "报警";
        ui->alarmStatusLabel->setText(statusText);
        ui->alarmStatusLabel->setStyleSheet("color: red; font-weight: bold;");

        //更新温湿度颜色
        if (alarmStatus.tempHighAlarm || alarmStatus.tempLowAlarm) ui->tempValueLabel->setStyleSheet("font-size: 8pt; color: red;");
        else ui->tempValueLabel->setStyleSheet("font-size: 8pt;");
        if (alarmStatus.humiHighAlarm || alarmStatus.humiLowAlarm) ui->humiValueLabel->setStyleSheet("font-size: 8pt; color: red;");
        else ui->humiValueLabel->setStyleSheet("font-size: 8pt;");
    }
    else
    {
        //恢复正常颜色
        ui->alarmStatusLabel->setText("正常");
        ui->alarmStatusLabel->setStyleSheet("color: green; font-weight: bold;");
        ui->tempValueLabel->setStyleSheet("font-size: 8pt;");
        ui->humiValueLabel->setStyleSheet("font-size: 8pt;");
    }
}

//清空图表按钮点击事件
void MainWindow::onClearChartButtonClicked()
{
    tempSeries->clear();
    humiSeries->clear();
    timeCount = 0;
    axisX->setRange(0, 60);
    axisY->setRange(-20, 100);
    addLog("图表已清空");
    dataTimestamps.clear();
    dataTemperatures.clear();
    dataHumidities.clear();
    addLog("历史数据已清空");
}

//应用阈值按钮点击事件
void MainWindow::onApplyThresholdButtonClicked()
{
    //获取阈值
    double newTempHigh = ui->tempHighThresholdSpin->value();
    double newTempLow = ui->tempLowThresholdSpin->value();
    int newHumiHigh = ui->humiHighThresholdSpin->value();
    int newHumiLow = ui->humiLowThresholdSpin->value();

    //验证合理性
    if (newTempHigh <= newTempLow)
    {
        QMessageBox::warning(this, "阈值设置错误", "高温阈值必须大于低温阈值！");
        return;
    }
    if (newHumiHigh <= newHumiLow)
    {
        QMessageBox::warning(this, "阈值设置错误", "高湿阈值必须大于低湿阈值！");
        return;
    }

    //更新报警阈值
    alarmThreshold.tempHigh = newTempHigh;
    alarmThreshold.tempLow = newTempLow;
    alarmThreshold.humiHigh = newHumiHigh;
    alarmThreshold.humiLow = newHumiLow;

    // 记录日志
    addLog(QString("报警阈值已更新: 温度[%1°C ~ %2°C], 湿度[%3% ~ %4%]")
                .arg(alarmThreshold.tempLow)
                .arg(alarmThreshold.tempHigh)
                .arg(alarmThreshold.humiLow)
                .arg(alarmThreshold.humiHigh));

    //立即检测
    if (temperatureHistory.size() > 0 && humidityHistory.size() > 0)
    {
        float lastTemp = temperatureHistory.last();
        float lastHumi = humidityHistory.last();
        checkAlarm(lastTemp, lastHumi);
    }
}

// 测试报警按钮点击事件
void MainWindow::onTestAlarmButtonClicked()
{
    isAlarmTesting = true;
    AlarmStatus originalAlarmStatus = alarmStatus;

    addLog("开始报警测试...");
    triggerAlarm(true, "报警测试：测试成功");
    ui->alarmStatusLabel->setText("测试报警");
    ui->alarmStatusLabel->setStyleSheet("color: red; font-weight: bold; ");

    QTimer::singleShot(3000, this, [=](){
        isAlarmTesting = false;
        alarmStatus = originalAlarmStatus;
        triggerAlarm(false, "报警测试结束");
        updateAlarmUI();
    });
}

void MainWindow::onConnectButtonClicked()
{
    if (isConnected)
    {
        networkManager->disconnectFromServer();
        addLog("正在断开连接...");
    }
    else
    {
        QString ip = ui->serverIpEdit->text().trimmed();
        QString portStr = ui->serverPortEdit->text().trimmed();

        if (ip.isEmpty() || portStr.isEmpty())
        {
            QMessageBox::warning(this, "连接错误", "请输入服务器IP和端口");
            return;
        }
        bool ok;
        quint16 port = portStr.toUShort(&ok);
        if (!ok || port == 0)
        {
            QMessageBox::warning(this, "连接错误", "端口号无效");
            return;
        }
        addLog(QString("正在连接服务器 %1:%2...").arg(ip).arg(port));
        networkManager->connectToServer(ip, port);
    }
}

void MainWindow::onStartVideoButtonClicked()
{
    if (!isConnected)
    {
        QMessageBox::warning(this, "操作失败", "请先链接服务器");
        return;
    }

    networkManager->sendControlCommand(CMD_START_VIDEO);
    addLog("已发送开始视频流命令");

    startVideoStream();
}

void MainWindow::onStopVideoButtonClicked()
{
    if (!isConnected)
    {
        QMessageBox::warning(this, "操作失败", "请先连接服务器");
        return;
    }

    networkManager->sendControlCommand(CMD_STOP_VIDEO);
    addLog("已发送停止视频流命令");

    stopVideoStream();
}

void MainWindow::onNetworkDataReceived(float temperature, float humidity)
{
    if (simulateTimer && simulateTimer->isActive())
    {
        simulateTimer->stop();
        addLog("切换到真实数据模式");
    }

    ui->tempValueLabel->setText(QString("%1 °C").arg(temperature, 0, 'f', 1));
    ui->humiValueLabel->setText(QString("%1 %").arg(humidity, 0, 'f', 1));

    ui->tempProgressBar->setValue(temperature);
    ui->humiProgressBar->setValue(humidity);

    updateChart(temperature, humidity);
    checkAlarm(temperature, humidity);

    temperatureHistory.append(temperature);
    humidityHistory.append(humidity);

    if (temperatureHistory.size() > historySize) temperatureHistory.removeFirst();
    if (humidityHistory.size() > historySize) humidityHistory.removeFirst();

    //记录历史数据
    dataTimestamps.append(QDateTime::currentDateTime());
    dataTemperatures.append(temperature);
    dataHumidities.append(humidity);

    //限制历史数据大小，防止内存无限增长（保留最近10000条）
    const int MAX_HISTORY = 10000;
    if (dataTimestamps.size() > MAX_HISTORY) {
        dataTimestamps.removeFirst();
        dataTemperatures.removeFirst();
        dataHumidities.removeFirst();
    }
}

void MainWindow::onNetworkConnectionChanged(bool connected, const QString &message)
{
    this->isConnected = connected;
    updateConnectionUI(connected);
    ui->startVideoButton->setEnabled(connected);
    ui->stopVideoButton->setEnabled(false);

    if (connected)
    {
        statusConnectionLabel->setText(QString("树莓派：已连接"));
        statusConnectionLabel->setStyleSheet("color: green;");
        if (simulateTimer && simulateTimer->isActive())
        {
            simulateTimer->stop();
            addLog("切换到真实数据模式");
        }
    }
    else
    {
        statusConnectionLabel->setText("树莓派：未连接");
        statusConnectionLabel->setStyleSheet("color: red;");

        if (simulateTimer && !simulateTimer->isActive())
        {
            simulateTimer->start(2000);
            addLog("切换到模拟数据模式");
        }
        stopVideoStream();
    }
    addLog(message);
}

void MainWindow::onNetworkErrorOccurred(const QString &error)
{
    addLog(QString("网络错误：%1").arg(error));
    QMessageBox::warning(this, "网络错误", error);
    updateConnectionUI(false);
}

void MainWindow::onNetworkAlertReceived(const QString &message)
{
    addLog(QString("服务器报警：%1").arg(message));
    showAlarmMessageBox("服务器报警", message);
}

//触发/解除报警
void MainWindow::triggerAlarm(bool state, const QString &message)
{
    if (state)
    {
        // 触发报警
        showAlarmMessageBox("环境报警", message);

        // 这里可以添加声音报警、闪烁等效果
        // 当报警解除时停止闪烁
    }
    else
    {
        // 解除报警
        addLog(message);
        // 这里可以停止声音报警、停止闪烁等
    }
}

void MainWindow::updateConnectionUI(bool connected)
{
    if (connected)
    {
        ui->connectButton->setText("断开连接");
        ui->connectButton->setStyleSheet("background-color: #FF6B6B; color: white;");
        ui->serverIpEdit->setEnabled(false);
        ui->serverPortEdit->setEnabled(false);
        ui->videoPortEdit->setEnabled(false);
    }
    else
    {
        ui->connectButton->setText("连接服务器");
        ui->connectButton->setStyleSheet("");
        ui->serverIpEdit->setEnabled(true);
        ui->serverPortEdit->setEnabled(true);
        ui->videoPortEdit->setEnabled(true);
        ui->startVideoButton->setEnabled(false);
        ui->stopVideoButton->setEnabled(false);
    }
}

void MainWindow::startVideoStream()
{
    if (videoStreaming) return;

    QString ip = ui->serverIpEdit->text().trimmed();
    QString videoPortStr = ui->videoPortEdit->text().trimmed();
    QString resolution = ui->videoResolutionCombo->currentText();

    if (ip.isEmpty() || videoPortStr.isEmpty())
    {
        QMessageBox::warning(this, "视频错误", "请输入视频服务器IP和端口");
        return;
    }

    QString videoUrl = QString("http://%1:%2/?action=stream").arg(ip).arg(videoPortStr);
    addLog(QString("开始获取视频流: %1").arg(videoUrl));

    QNetworkRequest request;
    request.setUrl(QUrl(videoUrl));
    request.setRawHeader("User-Agent", "EnvMonitorClient/1.0");

    if (videoReply)
    {
        videoReply->abort();
        videoReply->deleteLater();
    }
    videoReply = videoManager->get(request);
    connect(videoReply, &QNetworkReply::readyRead, this, &MainWindow::onVideoStreamReadyRead);
    connect(videoReply, QOverload<QNetworkReply::NetworkError>::of(&QNetworkReply::error), this, [=](QNetworkReply::NetworkError error){
        Q_UNUSED(error);
        addLog(QString("视频流错误: %1").arg(videoReply->errorString()));
        stopVideoStream();
    });

    videoStreaming = true;
    ui->videoFrameLabel->setText("正在连接视频流...");
    ui->startVideoButton->setEnabled(false);
    ui->stopVideoButton->setEnabled(true);
    statusVideoLabel->setText("视频: 连接中...");
}

void MainWindow::stopVideoStream()
{
    if (!videoStreaming) return;

    if (videoReply)
    {
        videoReply->abort();
        videoReply->deleteLater();
        videoReply = nullptr;
    }

    videoStreaming = false;
    ui->videoFrameLabel->setText("视频流已停止");
    ui->startVideoButton->setEnabled(true);
    ui->stopVideoButton->setEnabled(false);
    statusVideoLabel->setText("视频: 未连接");

    addLog("视频流已停止");
}

void MainWindow::onResolutionChanged(const QString &resolution)
{
    qDebug() << "onResolutionChanged called with resolution:" << resolution;
    if (!isConnected) {
        addLog("未连接服务器，分辨率设置将在下次视频启动时生效");
        return;
    }
    networkManager->sendControlCommand(CMD_SET_RESOLUTION, resolution);
    addLog(QString("已发送分辨率切换命令: %1").arg(resolution));
}

void MainWindow::onVideoStreamReadyRead()
{
    static QByteArray buffer;

    buffer.append(videoReply->readAll());

    // 简化版：查找JPEG图像的起始和结束标记
    int startIdx = buffer.indexOf("\xff\xd8");  // JPEG起始标记
    int endIdx = buffer.indexOf("\xff\xd9");    // JPEG结束标记

    while (startIdx != -1 && endIdx != -1 && endIdx > startIdx)
    {
        // 提取一帧JPEG图像
        QByteArray jpegData = buffer.mid(startIdx, endIdx - startIdx + 2);

        // 转换为QPixmap并显示
        QPixmap pixmap;
        if (pixmap.loadFromData(jpegData, "JPEG"))
        {
            // 缩放以适应标签大小
            QPixmap scaledPixmap = pixmap.scaled(ui->videoFrameLabel->size(),
                                                 Qt::KeepAspectRatio,
                                                 Qt::SmoothTransformation);
            ui->videoFrameLabel->setPixmap(scaledPixmap);
            statusVideoLabel->setText("视频: 正在播放");
        }

        // 移除已处理的帧
        buffer = buffer.mid(endIdx + 2);

        // 查找下一帧
        startIdx = buffer.indexOf("\xff\xd8");
        endIdx = buffer.indexOf("\xff\xd9");
    }
}

void MainWindow::onExportDataButtonClicked()
{
    if (dataTimestamps.isEmpty()) {
        QMessageBox::information(this, "导出数据", "没有历史数据可导出");
        return;
    }

    // 获取保存路径
    QString defaultFileName = QString("env_data_%1.csv").arg(QDateTime::currentDateTime().toString("yyyyMMdd_hhmmss"));
    QString defaultPath = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    QString initialFile = QDir(defaultPath).filePath(defaultFileName);
    QString selectedFilePath = QFileDialog::getSaveFileName(this, "保存CSV文件", initialFile, "CSV文件 (*.csv);;所有文件 (*.*)");

    if (selectedFilePath.isEmpty()) return;

    QFile file(selectedFilePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "错误", "无法创建文件");
        return;
    }

    QTextStream stream(&file);
    // 写入CSV头
    stream << "时间,温度(°C),湿度(%)\n";

    // 写入数据
    for (int i = 0; i < dataTimestamps.size(); ++i) {
        QString timeStr = dataTimestamps[i].toString("yyyy-MM-dd hh:mm:ss");
        stream << timeStr << ","
               << QString::number(dataTemperatures[i], 'f', 1) << ","
               << QString::number(dataHumidities[i], 'f', 1) << "\n";
    }

    file.close();
    addLog(QString("数据已导出到: %1").arg(QDir::toNativeSeparators(selectedFilePath)));
}

//显示温度曲线复选框状态改变
void MainWindow::onShowTempCurveChanged(int state)
{
    tempSeries->setVisible(state == Qt::Checked);
    addLog(state == Qt::Checked ? "温度曲线显示已开启" : "温度曲线显示已关闭");
}

//显示湿度曲线复选框状态改变
void MainWindow::onShowHumiCurveChanged(int state)
{
    humiSeries->setVisible(state == Qt::Checked);
    addLog(state == Qt::Checked ? "湿度曲线显示已开启" : "湿度曲线显示已关闭");
}

//更新内存状态
void MainWindow::updateMemoryStatus()
{
#ifdef Q_OS_WIN
    //Windows系统获取内存信息
    MEMORYSTATUSEX memoryStatus;
    memoryStatus.dwLength = sizeof(memoryStatus);
    GlobalMemoryStatusEx(&memoryStatus);

    DWORDLONG usedMemory = memoryStatus.ullTotalPhys - memoryStatus.ullAvailPhys;
    double usedMemoryMB = usedMemory / (1024.0 * 1024.0);
    double totalMemoryMB = memoryStatus.ullTotalPhys / (1024.0 * 1024.0);

    statusMemoryLabel->setText(QString("内存: %1/%2 MB").arg((int)usedMemoryMB).arg((int)totalMemoryMB));
#else
    //其他系统简单显示
    statusMemoryLabel->setText("内存: -- MB");
#endif
}

//添加日志
void MainWindow::addLog(const QString &message)
{
    QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss");
    ui->logTextBrowser->append(QString("[%1] %2").arg(timestamp, message));

    //自动滚动到底部
    QTextCursor cursor = ui->logTextBrowser->textCursor();
    cursor.movePosition(QTextCursor::End);
    ui->logTextBrowser->setTextCursor(cursor);
}

// 显示报警消息框
void MainWindow::showAlarmMessageBox(const QString &title, const QString &message)
{
    // 使用非模态对话框，避免阻塞主界面
    QMessageBox *msgBox = new QMessageBox(this);
    msgBox->setAttribute(Qt::WA_DeleteOnClose);
    msgBox->setWindowTitle(title);
    msgBox->setText(message);
    msgBox->setIcon(QMessageBox::Warning);
    msgBox->setStandardButtons(QMessageBox::Ok);
    msgBox->show();

    // 确保对话框在最前面
    msgBox->raise();
    msgBox->activateWindow();
}

//生成模拟数据
void MainWindow::generateSimulatedData()
{
    static float temperature = 25.0f;
    static float humidity = 60.0f;

    //生成随机变化（模拟真实数据波动）
    temperature += (qrand() % 200 - 100) / 100.0f;  // -1.0 ~ +1.0
    humidity += (qrand() % 200 - 100) / 100.0f;     // -1.0 ~ +1.0

    //限制数值范围
    temperature = qBound(-20.0f, temperature, 50.0f);
    humidity = qBound(0.0f, humidity, 100.0f);

    //更新数据显示
    ui->tempValueLabel->setText(QString("%1 °C").arg(temperature, 0, 'f', 1));
    ui->humiValueLabel->setText(QString("%1 %").arg(humidity, 0, 'f', 1));

    //更新进度条
    ui->tempProgressBar->setValue(temperature);
    ui->humiProgressBar->setValue(humidity);

    //更新图表
    updateChart(temperature, humidity);

    //检查报警条件（使用实时数据）
    checkAlarm(temperature, humidity);

    //更新状态栏连接状态（模拟）
    static int counter = 0;
    counter++;
    if (counter % 10 == 0) {
        //每10次更新一次状态栏，避免过于频繁
        QString status = QString("模拟数据 - 温度: %1°C, 湿度: %2%").arg(temperature, 0, 'f', 1).arg(humidity, 0, 'f', 1);
        addLog(status);
    }
}
