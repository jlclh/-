#include "switchcontroller.h"

switchController::switchController(QObject *parent) : QObject(parent)
    , m_modbusClient(nullptr)
    , m_keepaliveTimer(nullptr)
    , m_devicePort(502)
    , m_isConnected(false)
    , m_currentOperationChannel(-1)
    , m_operationInProgress(false)
{
    // 创建Modbus TCP客户端实例
    m_modbusClient = new QModbusTcpClient(this);
    
    // 连接Modbus客户端的状态和错误信号到相应的处理槽函数
    connect(m_modbusClient, &QModbusClient::stateChanged,
            this, &switchController::onModbusStateChanged);
    connect(m_modbusClient, &QModbusClient::errorOccurred,
            this, &switchController::onModbusErrorOccurred);
    
    // 初始化心跳定时器
    m_keepaliveTimer = new QTimer(this);
    m_keepaliveTimer->setInterval(KEEPALIVE_INTERVAL);  // 20秒
    connect(m_keepaliveTimer, &QTimer::timeout, this, &switchController::onKeepaliveTimeout);
    
    qDebug() << "switchController初始化完成，心跳机制已启用，间隔:" << KEEPALIVE_INTERVAL / 1000 << "秒";
}

switchController::~switchController()
{
    // 停止心跳定时器
    if (m_keepaliveTimer && m_keepaliveTimer->isActive()) {
        m_keepaliveTimer->stop();
    }
    
    if (m_isConnected) {
        disconnectFromDevice();
        QThread::msleep(100);
    }
}

// 初始化Modbus连接
bool switchController::initializeModbus(const QString &ip, int port)
{
    // 保存连接参数
    m_deviceIP = ip;
    m_devicePort = port;
    
    // 如果已连接，先断开
    if (m_modbusClient->state() == QModbusDevice::ConnectedState) {
        m_modbusClient->disconnectDevice();
        QThread::msleep(100);
    }

    // 设置连接参数
    m_modbusClient->setConnectionParameter(QModbusDevice::NetworkAddressParameter, ip);
    m_modbusClient->setConnectionParameter(QModbusDevice::NetworkPortParameter, port);

    // 设置超时时间和重试次数
    m_modbusClient->setTimeout(1000);      // 1秒超时
    m_modbusClient->setNumberOfRetries(3); // 重试3次

    qDebug() << QString("正在连接到CN-8031适配器: %1:%2").arg(ip).arg(port);

    // 尝试连接设备
    return connectToDevice();
}

// 连接到设备
bool switchController::connectToDevice()
{
    if (!m_modbusClient) {
        qWarning() << "Modbus客户端未初始化";
        return false;
    }
    
    // 发起连接
    if (!m_modbusClient->connectDevice()) {
        qWarning() << "Modbus连接失败:" << m_modbusClient->errorString();
        emit modbusError(QString("连接失败: %1").arg(m_modbusClient->errorString()));
        return false;
    }

    return true;
}

// 断开设备连接
void switchController::disconnectFromDevice()
{
    // 停止心跳定时器
    if (m_keepaliveTimer && m_keepaliveTimer->isActive()) {
        m_keepaliveTimer->stop();
        qDebug() << "心跳定时器已停止";
    }
    
    // 检查客户端对象和连接状态
    if (m_modbusClient && m_isConnected) {
        m_modbusClient->disconnectDevice();
        qDebug() << "已断开与CN-8031适配器的连接";
    }
    
    // 重置状态标志
    m_isConnected = false;
    m_operationInProgress = false;
}

// 将通道号转换为Modbus地址
int switchController::channelToAddress(int channel)
{
    if (!isValidChannel(channel)) {
        return -1;
    }
    return DO_START_ADDRESS + (channel - 1);
}

// 验证通道号是否有效
bool switchController::isValidChannel(int channel)
{
    return (channel >= 1 && channel <= MAX_CHANNELS);
}

// 设置单个通道状态
bool switchController::setChannelState(int channel, bool state)
{
    if (!isValidChannel(channel)) {
        qWarning() << "无效的通道号:" << channel;
        emit modbusError(QString("无效的通道号: %1").arg(channel));
        return false;
    }

    if (!m_isConnected) {
        qWarning() << "未连接到CN-8031适配器";
        emit modbusError("未连接到适配器");
        return false;
    }

    return writeCoil(channel, state);
}

// 切换到指定通道（先关闭所有，再打开目标通道）
bool switchController::switchToChannel(int channel)
{
    if (!m_isConnected) {
        emit modbusError("设备未连接");
        return false;
    }
    
    // 检查通道号范围
    if (!isValidChannel(channel)) {
        emit modbusError(QString("无效通道号: %1").arg(channel));
        return false;
    }

    if (m_operationInProgress) {
        emit modbusError("操作正在进行中");
        return false;
    }
    
    // 记录当前操作状态
    m_currentOperationChannel = channel;
    m_operationInProgress = true;

    // 先关闭所有通道
    QVector<bool> allOff(MAX_CHANNELS, false);  // 所有通道设为false（低电平，断开）
    if (!writeMultipleCoils(1, MAX_CHANNELS, allOff)) {
        m_operationInProgress = false;
        return false;
    }

    // 延时后打开目标通道
    QTimer::singleShot(100, [this, channel]() {
        writeCoil(channel, true); // 设置为true（高电平，导通）
        m_operationInProgress = false;
    });

    return true;
}

// 断开指定通道
bool switchController::disconnectChannel(int channel)
{
    if (!m_isConnected) {
        emit modbusError("设备未连接");
        return false;
    }

    if (!isValidChannel(channel)) {
        emit modbusError(QString("无效通道号: %1").arg(channel));
        return false;
    }
    
    // 发送断开命令：写入false（低电平，继电器断开）
    return writeCoil(channel, false);
}

// 批量切换多个通道
bool switchController::switchMultipleChannels(const QList<int> &channels, bool state)
{
    if (!m_isConnected) {
        emit modbusError("设备未连接");
        return false;
    }

    bool allSuccess = true;
    for (int channel : channels) {
        if (!isValidChannel(channel)) {
            continue;
        }

        if (!writeCoil(channel, state)) {
            allSuccess = false;
        }
        QThread::msleep(50); // 短暂延时，避免命令冲突
    }
    
    return allSuccess;
}

// 关闭所有通道
bool switchController::disconnectAllChannels()
{
    if (!m_isConnected) {
        return false;
    }

    QVector<bool> allOff(MAX_CHANNELS, false);
    return writeMultipleCoils(1, MAX_CHANNELS, allOff);
}

// 获取单个通道状态
bool switchController::getChannelStatus(int channel)
{
    // 检查连接状态
    if (!m_isConnected) {
        emit modbusError("设备未连接");
        return false;
    }
    
    // 验证通道号范围
    if (!isValidChannel(channel)) {
        emit modbusError(QString("无效通道号: %1").arg(channel));
        return false;
    }
    
    // 发起单个线圈读取请求
    return readCoils(channel, 1);
}

// 获取所有通道状态
QList<bool> switchController::getAllChannelStatus()
{
    QList<bool> statusList;
    
    // 检查连接状态
    if (!m_isConnected) {
        emit modbusError("设备未连接");
        return statusList;
    }

    // 读取所有通道状态
    readCoils(1, MAX_CHANNELS);

    return statusList; // 实际状态通过信号异步返回
}

// 写入单个线圈状态
bool switchController::writeCoil(int channel, bool state)
{
    if (!m_modbusClient) {
        return false;
    }
    
    int address = channelToAddress(channel);
    if (address < 0) {
        return false;
    }
    
    qDebug() << QString("写入线圈 - 通道: %1, 地址: %2, 状态: %3")
                .arg(channel)
                .arg(address)
                .arg(state ? "高电平(1)/导通" : "低电平(0)/断开");

    // 构建写入数据单元
    QModbusDataUnit writeUnit(QModbusDataUnit::Coils, address, 1);
    writeUnit.setValue(0, state ? 1 : 0); // 设置线圈值

    // 发送写入请求到从站地址1
    QModbusReply *reply = m_modbusClient->sendWriteRequest(writeUnit, MODBUS_SLAVE_ID);

    if (!reply) {
        emit modbusError("发送写请求失败");
        return false;
    }
    
    // 连接写入完成信号并保存通道号
    connect(reply, &QModbusReply::finished, this, &switchController::onWriteFinished);
    reply->setProperty("channel", channel);    // 保存通道号
    reply->setProperty("state", state);        // 保存状态
    reply->setProperty("isMultiple", false);   // 标记为单个写入

    return true;
}

// 批量写入多个线圈状态
bool switchController::writeMultipleCoils(int startChannel, int count, const QVector<bool> &states)
{
    if (!m_modbusClient || states.size() != count) {
        return false;
    }
    
    if (!isValidChannel(startChannel) || !isValidChannel(startChannel + count - 1)) {
        return false;
    }
    
    int startAddress = channelToAddress(startChannel);
    if (startAddress < 0) {
        return false;
    }
    
    qDebug() << QString("批量写入线圈 - 起始通道: %1, 起始地址: %2, 数量: %3")
                .arg(startChannel).arg(startAddress).arg(count);

    // 构建写入数据单元
    QModbusDataUnit writeUnit(QModbusDataUnit::Coils, startAddress, count);
    
    for (int i = 0; i < count; ++i) {
        writeUnit.setValue(i, states[i] ? 1 : 0);
    }

    // 发送写入请求
    QModbusReply *reply = m_modbusClient->sendWriteRequest(writeUnit, MODBUS_SLAVE_ID);
    
    if (!reply) {
        emit modbusError("批量写入失败");
        return false;
    }
    
    // 连接写入完成信号
    connect(reply, &QModbusReply::finished, this, &switchController::onWriteFinished);
    reply->setProperty("channel", startChannel);
    reply->setProperty("isMultiple", true);
    
    return true;
}

// 读取线圈状态
bool switchController::readCoils(int startChannel, int count)
{
    // 检查连接状态
    if (!m_modbusClient || !m_isConnected) {
        return false;
    }

    if (!isValidChannel(startChannel)) {
        return false;
    }
    
    int startAddress = channelToAddress(startChannel);
    if (startAddress < 0) {
        return false;
    }
    
    // 限制读取数量不超过最大通道数
    count = qMin(count, MAX_CHANNELS - startChannel + 1);
    
    qDebug() << QString("读取线圈 - 起始通道: %1, 起始地址: %2, 数量: %3")
                .arg(startChannel).arg(startAddress).arg(count);

    // 构建读取数据单元
    QModbusDataUnit readUnit(QModbusDataUnit::Coils, startAddress, count);

    // 发送读取请求
    QModbusReply *reply = m_modbusClient->sendReadRequest(readUnit, MODBUS_SLAVE_ID);
    
    if (!reply) {
        emit modbusError("发送读请求失败");
        return false;
    }

    connect(reply, &QModbusReply::finished, this, &switchController::onReadReady);
    reply->setProperty("startChannel", startChannel);
    reply->setProperty("count", count);

    return true;
}

// 处理Modbus响应
void switchController::processModbusResponse(QModbusReply *reply)
{
    if (!reply) return;

    // 从响应对象中提取请求参数
    int startChannel = reply->property("startChannel").toInt();
    int count = reply->property("count").toInt();

    // 检查响应是否有错误
    if (reply->error() == QModbusDevice::NoError) {
        QModbusDataUnit unit = reply->result();

        // 处理读取的数据
        for (int i = 0; i < unit.valueCount(); i++) {
            int channel = startChannel + i;
            bool status = unit.value(i) != 0;   // 非0表示高电平，继电器导通
            // 发出状态变化信号
            emit channelStatusChanged(channel, status);
        }
    } else {
        // 发出错误信号
        emit modbusError(QString("Modbus操作失败: %1").arg(reply->errorString()));
    }
    
    // 清理响应对象（内存）
    reply->deleteLater();
}

// 读取操作完成处理
void switchController::onReadReady()
{
    // 获取发送信号的响应对象
    QModbusReply *reply = qobject_cast<QModbusReply*>(sender());
    if (reply) {
        processModbusResponse(reply);
    }
}

// 写入完成处理槽函数
void switchController::onWriteFinished()
{
    // 获取响应对象和通道号
    QModbusReply *reply = qobject_cast<QModbusReply*>(sender());
    if (!reply) return;

    int channel = reply->property("channel").toInt();
    bool isMultiple = reply->property("isMultiple").toBool();
    bool state = reply->property("state").toBool();
    bool success = (reply->error() == QModbusDevice::NoError);
    
    // 记录写入结果
    if (!success) {
        QString errorMsg = QString("通道%1写操作失败: %2")
                          .arg(channel)
                          .arg(reply->errorString());
        qDebug() << errorMsg;
        emit modbusError(errorMsg);
    } else {
        if (!isMultiple) {
            QString stateStr = state ? "导通(高电平)" : "断开(低电平)";
            qDebug() << QString("通道%1已%2").arg(channel).arg(stateStr);
        } else {
            qDebug() << "批量写入操作完成";
        }
    }

    // 重置操作状态
    m_operationInProgress = false;

    // 发送操作完成信号
    emit switchOperationCompleted(channel, success);

    // 清理响应对象
    reply->deleteLater();
}

// Modbus状态变化处理
void switchController::onModbusStateChanged(QModbusDevice::State state)
{
    switch (state) {
    case QModbusDevice::ConnectedState:
        m_isConnected = true;
        qDebug() << "CN-8031连接成功:" << m_deviceIP;
        // 启动心跳定时器
        if (m_keepaliveTimer && !m_keepaliveTimer->isActive()) {
            m_keepaliveTimer->start();
            qDebug() << "心跳定时器已启动，间隔:" << KEEPALIVE_INTERVAL / 1000 << "秒";
        }
        emit deviceConnected();
        break;
        
    case QModbusDevice::UnconnectedState:
        m_isConnected = false;
        qDebug() << "CN-8031断开连接";
        // 停止心跳定时器
        if (m_keepaliveTimer && m_keepaliveTimer->isActive()) {
            m_keepaliveTimer->stop();
            qDebug() << "心跳定时器已停止";
        }
        emit deviceDisconnected();
        break;
        
    case QModbusDevice::ConnectingState:
        qDebug() << "正在连接CN-8031...";
        break;
        
    case QModbusDevice::ClosingState:
        qDebug() << "正在关闭连接...";
        break;
    }
}

// Modbus错误处理
void switchController::onModbusErrorOccurred(QModbusDevice::Error error)
{
    QString errorString;
    
    switch (error) {
    case QModbusDevice::NoError:
        return;
    case QModbusDevice::ReadError:
        errorString = "读取错误";
        break;
    case QModbusDevice::WriteError:
        errorString = "写入错误";
        break;
    case QModbusDevice::ConnectionError:
        errorString = "连接错误";
        break;
    case QModbusDevice::ConfigurationError:
        errorString = "配置错误";
        break;
    case QModbusDevice::TimeoutError:
        errorString = "超时错误";
        break;
    case QModbusDevice::ProtocolError:
        errorString = "协议错误";
        break;
    case QModbusDevice::ReplyAbortedError:
        errorString = "应答中止错误";
        break;
    default:
        errorString = "未知错误";
        break;
    }

    QString fullError = QString("CN-8031 Modbus错误: %1 - %2")
                       .arg(errorString)
                       .arg(m_modbusClient->errorString());
    qDebug() << fullError;
    
    // 发送错误信号
    emit modbusError(fullError);
}

// 心跳超时处理
void switchController::onKeepaliveTimeout()
{
    if (!m_isConnected || !m_modbusClient) {
        return;
    }

    // 发送心跳包：读取第一个通道的状态
    // 这个操作不会触发channelStatusChanged信号，仅用于保持连接
    qDebug() << "发送心跳包（读取通道1状态）";

    int address = channelToAddress(1);
    QModbusDataUnit readUnit(QModbusDataUnit::Coils, address, 1);

    if (auto *reply = m_modbusClient->sendReadRequest(readUnit, MODBUS_SLAVE_ID)) {
        if (!reply->isFinished()) {
            // 心跳请求的应答处理（静默处理，不触发信号）
            connect(reply, &QModbusReply::finished, this, [this, reply]() {
                if (reply->error() == QModbusDevice::NoError) {
                    qDebug() << "心跳包应答正常";
                } else {
                    qWarning() << "心跳包应答错误:" << reply->errorString();
                }
                reply->deleteLater();
            });
        } else {
            delete reply;
        }
    } else {
        qWarning() << "发送心跳包失败:" << m_modbusClient->errorString();
    }
}
