#ifndef SWITCHCONTROLLER_H
#define SWITCHCONTROLLER_H

#include <QObject>
#include <QModbusTcpClient>
#include <QModbusReply>
#include <QTimer>
#include <QModbusDataUnit>
#include <QDebug>
#include "xmlmanager.h"

/**
 * 开关控制器类
 * 用于通过CN-8031适配器控制CT-222H数字输出模块
 * 
 * 地址映射（根据CN-8031实际配置）：
 * - DO起始地址：0（从0开始计数）
 * - 支持最多96通道（3个模块 × 32通道）
 * - 模块1（通道1-32）：地址 0-31
 * - 模块2（通道33-64）：地址 32-63
 * - 模块3（通道65-96）：地址 64-95
 *
 * 支持的Modbus功能码：
 * - 01: 读线圈（Read Coils）
 * - 05: 写单个线圈（Write Single Coil）
 * - 15: 写多个线圈（Write Multiple Coils）
 *
 * 心跳机制：
 * - CN-8031适配器设置了30秒看门狗
 * - 程序每20秒自动发送一次读取请求保持连接
 * - 防止因超时而导致TCP连接断开
 */
class switchController : public QObject
{
    Q_OBJECT

public:
    explicit switchController(QObject *parent = nullptr);
    ~switchController();

    /** 设备连接管理 **/

    // 初始化Modbus连接到CN-8031
    bool initializeModbus(const QString &ip, int port = 502);

    // 连接到设备，成功返回true
    bool connectToDevice();

    // 断开设备连接
    void disconnectFromDevice();
    
    // 检查是否已连接
    bool isConnected() const { return m_isConnected; }

    /** 开关控制 **/

    // 切换到指定通道
    // 先关闭所有通道，再打开目标通道，确保同时只有一个通道激活
    bool switchToChannel(int channel);

    // 断开指定通道，成功返回true
    bool disconnectChannel(int channel);

    // 批量切换多个通道
    bool switchMultipleChannels(const QList<int> &channels, bool state);
    
    // 关闭所有通道
    bool disconnectAllChannels();
    
    // 设置单个通道状态（通道号1-96，状态：true=高电平/闭合，false=低电平/断开）
    bool setChannelState(int channel, bool state);

    /** 状态查询 **/

    // 获取单个通道状态
    bool getChannelStatus(int channel);

    // 获取所有通道状态，返回状态列表
    QList<bool> getAllChannelStatus();

private slots:
    // 连接状态变化处理
    void onModbusStateChanged(QModbusDevice::State state);
    // Modbus错误处理
    void onModbusErrorOccurred(QModbusDevice::Error error);
    // 读取操作完成处理
    void onReadReady();
    // 写入操作完成处理
    void onWriteFinished();
    // 心跳超时处理
    void onKeepaliveTimeout();

private:
    // Modbus配置常量
    static const int MAX_CHANNELS = 96;             // 最大通道数（支持3个模块）
    static const int CHANNELS_PER_MODULE = 32;      // 每个模块的通道数
    static const int MODULE_COUNT = 3;              // 模块数量
    static const int MODBUS_SLAVE_ID = 1;           // Modbus从站地址
    static const int DO_START_ADDRESS = 0;          // DO起始地址（从0开始）
    static const int KEEPALIVE_INTERVAL = 20000;    // 心跳间隔（毫秒）20秒

    QModbusTcpClient *m_modbusClient;               // Modbus TCP客户端对象
    QString m_deviceIP;                             // 设备IP地址
    int m_devicePort;                               // 设备端口号(默认502)
    bool m_isConnected;                             // 连接状态标志
    QTimer *m_keepaliveTimer;                       // 心跳定时器

    // 当前操作状态
    int m_currentOperationChannel;                  // 当前操作的通道号
    bool m_operationInProgress;                     // 操作进行中标志，防止并发操作

    /** 内部方法 **/

    // 写入单个线圈状态（通道号1-96，状态：true=高电平导通，false=低电平断开）
    bool writeCoil(int channel, bool state);

    // 批量写入多个线圈状态
    bool writeMultipleCoils(int startChannel, int count, const QVector<bool> &states);

    // 读取多个线圈状态（起始通道号，数量）
    bool readCoils(int startChannel, int count);

    // 处理Modbus响应数据
    void processModbusResponse(QModbusReply *reply);
    
    // 将通道号（1-96）转换为Modbus地址
    int channelToAddress(int channel);
    
    // 验证通道号是否有效
    bool isValidChannel(int channel);

signals:
    // 设备连接成功信号
    void deviceConnected();
    // 设备断开连接信号
    void deviceDisconnected();
    // 开关操作完成信号
    void switchOperationCompleted(int channel, bool success);
    // 通道状态变化信号
    void channelStatusChanged(int channel, bool status);
    // Modbus错误信号
    void modbusError(const QString &error);
};

#endif // SWITCHCONTROLLER_H
