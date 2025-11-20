#ifndef CALIBRATIONCONTROLLER_H
#define CALIBRATIONCONTROLLER_H

#include <QObject>
#include <QtConcurrent>
#include <QFutureWatcher>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QDateTime>
#include <QDebug>
#include <QThread>
#include <cmath>
#include "xmlmanager.h"
#include "switchcontroller.h"
#include "calibratorcontroller.h"
#include "hitrtddriver.h"

// 校准任务结构
struct CalibrationTask {
    rtdXml config;
    QVector<double> collectedData;
    double averageValue;
    bool completed;
};

// 通道校准数据
struct ChannelCalibrationData {
    int channelNum;
    QString sensorType;
    QVector<double> standardValues;
    QVector<double> measuredValues;
    double kCoeff;
    double bCoeff;
    double maxError;
    double standardDeviation;
    bool coefficientsCalculated;
};

/**
 * 校准控制器 - 协调M632、开关和RTD卡完成自动校准
 */
class calibrationController : public QObject
{
    Q_OBJECT
public:
    explicit calibrationController(QObject *parent = nullptr);
    ~calibrationController();

    /** 设备初始化 **/
    bool initializeDevices(const QString &m632IP, const QString &switchIP);
    bool initializeDatabase();
    bool initializeRTDCard(unsigned cardIndex = 0, const QString &cardType = "HIT_RTD_A1");

    /** 校准流程控制 **/
    void startAutoCalibration(const QList<rtdXml> &tasks);
    void stopCalibration();
    void pauseCalibration();
    void resumeCalibration();

signals:
    // 校准流程信号
    void calibrationStarted(int totalTasks);
    void calibrationProgress(int current, int total, const QString &status);
    void taskCompleted(int taskIndex, const CalibrationTask &task);
    void channelCompleted(int channelNum, const ChannelCalibrationData &channelData);
    void calibrationFinished();
    void calibrationError(const QString &error);
    void measurementDataReady(int channel, const QVector<double> &data, double average);

    // 设备状态信号
    void m632DeviceReady();
    void m632DeviceDisconnected();
    void switchDeviceConnected();
    void switchDeviceDisconnected();

private slots:
    void onCalibrationComplete();
    void onSwitchOperationCompleted(int channel, bool success);
    void onDeviceError(const QString &error);

private:
    // 设备控制器
    calibratorController *m_calibratorController;
    switchController *m_switchController;
    HitRtdDriver *m_rtdDriver;

    // 校准状态
    QList<CalibrationTask> m_calibrationTasks;
    QMap<int, ChannelCalibrationData> m_channelData;
    int m_currentTaskIndex;
    bool m_isCalibrating;
    bool m_isPaused;
    bool m_shouldStop;
    bool m_rtdCardInitialized;

    // 线程管理
    QFutureWatcher<void> *m_calibrationWatcher;

    // 数据库
    QSqlDatabase m_database;

    HIT_RTD_CHANNEL m_rtdConfig;
    QString m_cardName;
    uint m_cardSN;
    unsigned m_currentSlot;           // 当前槽位号
    char m_frameBuffer[1024*1024];    // 数据接收缓冲区

    /** 校准流程 **/
    void executeCalibrationSequence();
    bool executeCalibrationTask(CalibrationTask &task);
    QVector<double> collectMeasurementData(const rtdXml &config);
    void processTaskData(CalibrationTask &task);
    void processChannelCompletion(int channelNum);

    /** 数据分析 **/
    void calculateChannelCoefficients(ChannelCalibrationData &channelData);
    void performLinearRegression(const QVector<double> &x, const QVector<double> &y,
                                double &slope, double &intercept);

    /** 数据库操作 **/
    bool createTables();
    bool insertRawDataRecord(const CalibrationTask &task);
    bool insertCoefficientRecord(const ChannelCalibrationData &channelData);

    /** 辅助方法 **/
    void groupTasksByChannel();
    bool isChannelCompleted(int channelNum);
    bool initializeDeviceState();
    void cleanupDeviceState();

    /** RTD卡操作方法 **/
    // 配置RTD卡通道
    bool configureRTDChannel(int channelNum, const QString &rtdType);

    // 从RTD卡采集数据
    QVector<double> collectRTDData(int channelNum, int sampleCount, const QString &rtdType);

    // 解析RTD数据帧
    double parseRTDFrame(char *buffer, int rtdType);

    // 将校准系数写入RTD卡
    bool writeCoefficientsToCard(int channelNum, double k, double b, const QString &rtdType);
};

#endif // CALIBRATIONCONTROLLER_H
