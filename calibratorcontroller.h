#ifndef CALIBRATORCONTROLLER_H
#define CALIBRATORCONTROLLER_H

#include <QObject>
#include <QTcpSocket>
#include <QTimer>
#include <QQueue>
#include <QDebug>
#include <QThread>
#include <QDateTime>
#include <QEventLoop>

// 命令类型枚举
enum class CommandType {
    QueryIDN,          // *IDN? - 设备识别验证
    SetRemote,         // SYST:REM - 切换远程控制
    SetResistance,     // RES <value> - 设置电阻值
    QueryResistance,   // RES? - 查询电阻值
    SetOutput,         // OUTP ON/OFF - 设置输出状态
    QueryOutput,       // OUTP? - 查询输出状态  
    QueryError         // SYST:ERR? - 查询错误码
};

// 命令信息结构
struct CommandInfo {
    CommandType type;
    QString command;
    QVariant expectedValue;
    qint64 timestamp;
    
    CommandInfo() : type(CommandType::QueryIDN), timestamp(0) {}
};

/**
 * M632程控电阻箱控制器
 * 通过Telnet协议控制M632设备
 */
class calibratorController : public QObject
{
    Q_OBJECT
public:
    explicit calibratorController(QObject *parent = nullptr);
    ~calibratorController();

    // Telnet协议常量
    static const unsigned char IAC = 255;
    static const unsigned char WILL = 251;
    static const unsigned char WONT = 252;
    static const unsigned char DO = 253;
    static const unsigned char DONT = 254;
    static const unsigned char TELOPT_ECHO = 1;
    static const unsigned char TELOPT_SUPPRESS_GO_AHEAD = 3;

    /** 同步控制接口 **/
    
    // 连接M632设备
    bool connectToM632(const QString &ip, int port = 23);
    
    // 断开连接
    void disconnectFromM632();
    
    // 验证设备通信（发送*IDN?）
    bool verifyDevice(int timeoutMs = 3000);
    
    // 启用远程控制
    bool enableRemoteControl(int timeoutMs = 3000);
    
    // 设置电阻值并验证
    bool setResistance(double resistance, int timeoutMs = 5000);
    
    // 设置输出状态
    bool setOutputState(bool enabled, int timeoutMs = 3000);
    
    /** 状态查询 **/
    bool isConnected() const { return m_connected; }
    double getCurrentResistance() const { return m_currentResistance; }
    bool isOutputEnabled() const { return m_outputEnabled; }

signals:
    void deviceConnected();
    void deviceReadyAndVerified();
    void deviceDisconnected();
    void resistanceSetCompleted(double resistance, bool success);
    void outputStateChanged(bool enabled);
    void errorOccurred(const QString &error);
    void logMessage(const QString &message);

private slots:
    void onM632Connected();
    void onM632Disconnected();
    void onM632ReadyRead();
    void onM632Error(QAbstractSocket::SocketError error);
    void sendNextChar();
    void onKeepaliveTimeout();
    void onSyncTimeout();

private:
    // 网络连接
    QTcpSocket *m_socket;
    QString m_deviceIP;
    quint16 m_devicePort;
    bool m_connected;
    
    // 设备状态
    double m_currentResistance;
    bool m_outputEnabled;
    bool m_remoteControlEnabled;
    
    // 命令队列管理
    QQueue<CommandInfo> m_commandQueue;
    CommandInfo m_currentCommand;
    int m_charIndex;
    QTimer *m_charTimer;
    
    // 心跳保活
    QTimer *m_keepAliveTimer;
    static const int KEEPALIVE_INTERVAL = 300000;
    
    // 接收缓冲
    QString m_receiveBuffer;
    QByteArray m_rawBuffer;
    
    // 同步等待机制
    QEventLoop *m_syncEventLoop;
    QTimer *m_syncTimeout;
    bool m_syncSuccess;
    QString m_syncResponse;
    
    // 配置常量
    static const int CHAR_SEND_INTERVAL_MS = 10;
    
    /** 核心方法 **/
    
    // 构建SCPI命令
    QString buildCommand(CommandType type, const QVariant &value = QVariant());
    
    // 发送命令（同步等待响应）
    bool sendCommandSync(CommandType type, const QVariant &value, int timeoutMs);
    
    // 处理命令队列
    void processCommandQueue();
    
    // Telnet数据处理
    void processTelnetData(const QByteArray &data);
    void handleTelnetCommand(unsigned char cmd, unsigned char option);
    void sendTelnetCommand(unsigned char cmd, unsigned char option);
    
    // 响应处理
    void processResponse(const QString &response);
    bool isErrorResponse(const QString &response);
    bool isSuccessResponse(const QString &response);
    bool isIDNResponse(const QString &response);
    bool verifyResistanceValue(const QString &response, double expected);
    
    // 解析错误码
    QString parseErrorResponse(const QString &response);
    
    // 完成当前命令
    void finishCurrentCommand(bool success, const QString &response = QString());
};

#endif // CALIBRATORCONTROLLER_H
