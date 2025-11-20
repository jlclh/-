#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QLabel>
#include <QString>
#include <QHeaderView>
#include <QProgressBar>
#include <QStatusBar>
#include <QTimer>
#include <QSettings>
#include <QMessageBox>
#include <QInputDialog>
#include <QProgressDialog>
#include <QApplication>
#include "xmlmanager.h"
#include "calibrationcontroller.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE


class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);

    void setLED(QLabel* label, int color, int size);
    ~MainWindow();

private slots:
    void on_pushButton_clicked();        // 打开配置
    void on_pushButton_2_clicked();      // 保存配置
    void on_pushButton_3_clicked();      // 插入任务
    void on_pushButton_4_clicked();      // 开始校准
    void on_pushButton_5_clicked();      // 停止校准
    void on_pushButton_6_clicked();      // 查看数据库
    void on_pushButton_7_clicked();      // 删除任务

    /** XML管理器消息处理 **/
    // 文件操作完成处理
    void onFileOperationFinished(const QString &message);
    // 文件解析进度处理
    void onParseProgress(const QString &message);

    /** 校准控制器信号处理 **/
    // 校准开始处理
    void onCalibrationStarted(int totalTasks);
    // 校准进度更新处理
    void onCalibrationProgress(int current, int total, const QString &status);
    // 单个任务完成处理
    void onTaskCompleted(int taskIndex, const CalibrationTask &task);
    // 通道校准完成处理
    void onChannelCompleted(int channelNum, const ChannelCalibrationData &channelData);
    // 校准流程完成处理
    void onCalibrationFinished();
    // 校准错误处理
    void onCalibrationError(const QString &error);
    // 测量数据就绪处理
    void onMeasurementDataReady(int channel, const QVector<double> &data, double average);

    /** 设备状态处理（新增） **/
    // M632设备连接并验证成功处理
    void onM632DeviceReady();
    // M632设备断开处理
    void onM632DeviceDisconnected();
    // 多路开关设备连接成功处理
    void onSwitchDeviceConnected();
    // 多路开关设备断开处理
    void onSwitchDeviceDisconnected();

    // UI更新定时器
    void updateUI();

private:
    Ui::MainWindow *ui;
    xmlManager *m_xmlManager;                           // XML文件管理器
    calibrationController *m_calibrationController;     // 校准控制器

    // UI状态管理
    QProgressBar *m_progressBar;                        // 进度条控件
    QLabel *m_statusLabel;                              // 状态标签
    QLabel *m_deviceStatusLabel;                        // 设备状态标签
    QTimer *m_uiUpdateTimer;                            // UI更新定时器

    // 校准状态
    bool m_isCalibrating;                               // 校准进行中标志
    bool m_devicesInitialized;                          // 设备初始化完成标志
    int m_totalTasks;                                   // 总任务数
    int m_completedTasks;                               // 已完成任务数

    // 配置管理
    QSettings *m_settings;                              // 设置存储对象
    QString m_m632IP;                                   // M632设备IP地址
    QString m_switchIP;                                 // 多路开关IP地址

    // 辅助方法
    // 设置表格视图属性
    void setupTableView();
    // 控制界面控件的启用状态
    void enableControls(bool enabled);
    // 设置状态栏
    void setupStatusBar();
    // 设置进度条
    void setupProgressBar();
    // 加载应用设置
    void loadSettings();
    // 保存应用设置
    void saveSettings();
    // 连接校准控制器信号
    void connectCalibrationSignals();
    // 更新测量数据图表
    void updatePlot(int channel, const QVector<double> &data, double average);
    // 更新校准信息
    void updateCalibrationInfo(int channel, double average, double standardValue);
    // 初始化测试设备
    bool initializeDevices();
    // 显示设备配置对话框
    void showDeviceConfigDialog();
};
#endif // MAINWINDOW_H
