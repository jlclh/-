#include "calibratorcontroller.h"

calibratorController::calibratorController(QObject *parent) : QObject(parent)
    , m_socket(new QTcpSocket(this))
    , m_devicePort(23)
    , m_connected(false)
    , m_currentResistance(0.0)
    , m_outputEnabled(false)
    , m_remoteControlEnabled(false)
    , m_charIndex(0)
    , m_charTimer(new QTimer(this))
    , m_keepAliveTimer(new QTimer(this))
    , m_syncEventLoop(nullptr)
    , m_syncSuccess(false)
    , m_syncTimeout(new QTimer(this))
{
    // 连接Socket信号
    connect(m_socket, &QTcpSocket::connected, this, &calibratorController::onM632Connected);
    connect(m_socket, &QTcpSocket::disconnected, this, &calibratorController::onM632Disconnected);
    connect(m_socket, &QTcpSocket::readyRead, this, &calibratorController::onM632ReadyRead);
//    connect(m_socket, QOverload<QAbstractSocket::SocketError>::of(&QAbstractSocket::errorOccurred),
//            this, &calibratorController::onM632Error);
    connect(m_socket, QOverload<QAbstractSocket::SocketError>::of(&QAbstractSocket::error),
            this, &calibratorController::onM632Error);

    // 配置字符发送定时器
    m_charTimer->setInterval(CHAR_SEND_INTERVAL_MS);
    m_charTimer->setSingleShot(true);
    connect(m_charTimer, &QTimer::timeout, this, &calibratorController::sendNextChar);

    // 配置心跳定时器
    m_keepAliveTimer->setInterval(KEEPALIVE_INTERVAL);
    connect(m_keepAliveTimer, &QTimer::timeout, this, &calibratorController::onKeepaliveTimeout);

    // 配置同步超时定时器
    m_syncTimeout->setSingleShot(true);
    connect(m_syncTimeout, &QTimer::timeout, this, &calibratorController::onSyncTimeout);
    
    qDebug() << "M632控制器已初始化";
}

calibratorController::~calibratorController()
{
    if (m_connected) {
        setOutputState(false);
        disconnectFromM632();
    }
    
    if (m_syncEventLoop) {
        if (m_syncEventLoop->isRunning()) {
            m_syncEventLoop->quit();
        }
        delete m_syncEventLoop;
    }
}

// ==================== 连接管理 ====================

bool calibratorController::connectToM632(const QString &ip, int port)
{
    if (m_connected) {
        qDebug() << "M632已连接";
        return true;
    }

    m_deviceIP = ip;
    m_devicePort = static_cast<quint16>(port);

    qDebug() << QString("正在连接M632: %1:%2").arg(ip).arg(port);
    
    m_socket->connectToHost(ip, static_cast<quint16>(port));
    
    bool connected = m_socket->waitForConnected(5000);
    
    if (!connected) {
        QString error = QString("M632连接失败: %1").arg(m_socket->errorString());
        qDebug() << error;
        emit errorOccurred(error);
        return false;
    }
    
    // 等待连接稳定和初始提示符
    QThread::msleep(500);
    
    return true;
}

void calibratorController::disconnectFromM632()
{
    if (!m_connected) return;

    qDebug() << "断开M632连接";
    
    m_charTimer->stop();
    m_keepAliveTimer->stop();
    m_syncTimeout->stop();
    m_commandQueue.clear();
    m_currentCommand = CommandInfo();

    if (m_socket->state() == QAbstractSocket::ConnectedState) {
        m_socket->disconnectFromHost();
        if (m_socket->state() != QAbstractSocket::UnconnectedState) {
            m_socket->waitForDisconnected(3000);
        }
    }

    m_connected = false;
}

// ==================== 设备初始化流程 ====================

bool calibratorController::verifyDevice(int timeoutMs)
{
    if (!m_connected) {
        emit errorOccurred("设备未连接");
        return false;
    }

    qDebug() << "验证M632设备通信...";
    
    bool success = sendCommandSync(CommandType::QueryIDN, QVariant(), timeoutMs);
    
    if (success) {
        qDebug() << "✓ 设备验证成功";
        emit deviceReadyAndVerified();
    } else {
        qDebug() << "✗ 设备验证失败";
        emit errorOccurred("设备验证失败");
    }
    
    return success;
}

bool calibratorController::enableRemoteControl(int timeoutMs)
{
    if (!m_connected) {
        emit errorOccurred("设备未连接");
        return false;
    }

    qDebug() << "启用远程控制...";
    
    bool success = sendCommandSync(CommandType::SetRemote, QVariant(), timeoutMs);
    
    if (success) {
        m_remoteControlEnabled = true;
        qDebug() << "✓ 远程控制已启用";
    } else {
        qDebug() << "✗ 远程控制启用失败";
        emit errorOccurred("远程控制启用失败");
    }
    
    return success;
}

// ==================== 设备控制 ====================

bool calibratorController::setResistance(double resistance, int timeoutMs)
{
    if (!m_connected) {
        emit errorOccurred("设备未连接");
        return false;
    }

    qDebug() << QString("设置电阻: %1Ω").arg(resistance, 0, 'f', 3);

    // 步骤1: 发送设置命令
    if (!sendCommandSync(CommandType::SetResistance, resistance, timeoutMs)) {
        qDebug() << "✗ 电阻设置命令发送失败";
        emit errorOccurred("电阻设置失败");
        return false;
    }

    QThread::msleep(200);  // 等待设备稳定

    // 步骤2: 查询验证
    if (!sendCommandSync(CommandType::QueryResistance, resistance, timeoutMs)) {
        qDebug() << "✗ 电阻值验证失败";
        
        // 查询错误码
        sendCommandSync(CommandType::QueryError, QVariant(), 2000);
        
        emit errorOccurred("电阻值验证失败");
        return false;
    }

    m_currentResistance = resistance;
    qDebug() << QString("✓ 电阻设置成功: %1Ω").arg(resistance, 0, 'f', 3);
    emit resistanceSetCompleted(resistance, true);
    
    return true;
}

bool calibratorController::setOutputState(bool enabled, int timeoutMs)
{
    if (!m_connected) {
        emit errorOccurred("设备未连接");
        return false;
    }

    qDebug() << QString("设置输出: %1").arg(enabled ? "ON" : "OFF");

    // 发送设置命令
    if (!sendCommandSync(CommandType::SetOutput, enabled, timeoutMs)) {
        qDebug() << "✗ 输出设置失败";
        emit errorOccurred("输出设置失败");
        return false;
    }

    m_outputEnabled = enabled;
    qDebug() << QString("✓ 输出设置成功: %1").arg(enabled ? "ON" : "OFF");
    emit outputStateChanged(enabled);
    
    return true;
}

// ==================== 命令构建 ====================

QString calibratorController::buildCommand(CommandType type, const QVariant &value)
{
    QString cmd;
    
    switch (type) {
        case CommandType::QueryIDN:
            cmd = "*IDN?";
            break;
        case CommandType::SetRemote:
            cmd = "SYST:REM";
            break;
        case CommandType::SetResistance:
            cmd = QString("RES %1").arg(value.toDouble(), 0, 'f', 6);
            break;
        case CommandType::QueryResistance:
            cmd = "RES?";
            break;
        case CommandType::SetOutput:
            cmd = QString("OUTP %1").arg(value.toBool() ? "ON" : "OFF");
            break;
        case CommandType::QueryOutput:
            cmd = "OUTP?";
            break;
        case CommandType::QueryError:
            cmd = "SYST:ERR?";
            break;
        default:
            return QString();
    }
    
    // 添加回车符
    if (!cmd.isEmpty() && !cmd.endsWith('\r')) {
        cmd += "\r";
    }
    
    return cmd;
}

// ==================== 命令发送（同步） ====================

bool calibratorController::sendCommandSync(CommandType type, const QVariant &value, int timeoutMs)
{
    if (!m_connected) {
        return false;
    }

    // 构建命令
    QString cmd = buildCommand(type, value);
    if (cmd.isEmpty()) {
        qDebug() << "命令构建失败";
        return false;
    }

    // 准备命令信息
    m_currentCommand.type = type;
    m_currentCommand.command = cmd;
    m_currentCommand.expectedValue = value;
    m_currentCommand.timestamp = QDateTime::currentMSecsSinceEpoch();

    // 初始化同步机制
    m_syncSuccess = false;
    m_syncResponse.clear();
    
    if (!m_syncEventLoop) {
        m_syncEventLoop = new QEventLoop(this);
    }

    qDebug() << "发送命令:" << cmd.trimmed();

    // 逐字节发送命令
    m_charIndex = 0;
    sendNextChar();

    // 启动超时定时器
    m_syncTimeout->start(timeoutMs);
    
    // 阻塞等待响应
    m_syncEventLoop->exec();
    
    // 停止超时定时器
    m_syncTimeout->stop();

    return m_syncSuccess;
}

void calibratorController::sendNextChar()
{
    if (m_currentCommand.command.isEmpty() || 
        m_charIndex >= m_currentCommand.command.length()) {
        return;
    }

    // 发送一个字符
    QChar ch = m_currentCommand.command.at(m_charIndex);
    m_socket->write(QString(ch).toLatin1());
    m_socket->flush();

    m_charIndex++;

    // 如果还有字符，启动定时器发送下一个字符
    if (m_charIndex < m_currentCommand.command.length()) {
        m_charTimer->start();
    }
}

// ==================== Telnet数据处理 ====================

void calibratorController::processTelnetData(const QByteArray &data)
{
    m_rawBuffer.append(data);

    int i = 0;
    while (i < m_rawBuffer.size()) {
        unsigned char byte = static_cast<unsigned char>(m_rawBuffer[i]);

        // 处理Telnet协议命令
        if (byte == IAC && i + 2 < m_rawBuffer.size()) {
            unsigned char cmd = static_cast<unsigned char>(m_rawBuffer[i + 1]);
            unsigned char option = static_cast<unsigned char>(m_rawBuffer[i + 2]);

            if (cmd == WILL || cmd == WONT || cmd == DO || cmd == DONT) {
                handleTelnetCommand(cmd, option);
                m_rawBuffer.remove(i, 3);
                continue;
            }
        }

        // 普通字符加入接收缓冲
        if (byte != IAC) {
            m_receiveBuffer += QChar(byte);
        }
        
        i++;
    }

    if (i > 0) {
        m_rawBuffer.remove(0, i);
    }

    // 处理完整行
    while (m_receiveBuffer.contains('\n')) {
        int pos = m_receiveBuffer.indexOf('\n');
        QString line = m_receiveBuffer.left(pos);
        m_receiveBuffer = m_receiveBuffer.mid(pos + 1);

        // 清理行内容
        line = line.replace('\r', "").trimmed();

        if (!line.isEmpty()) {
            qDebug() << "接收:" << line;
            processResponse(line);
        }
    }
}

void calibratorController::handleTelnetCommand(unsigned char cmd, unsigned char option)
{
    unsigned char response = WONT;

    if (cmd == DO) {
        response = (option == TELOPT_ECHO || option == TELOPT_SUPPRESS_GO_AHEAD) ? WILL : WONT;
    } else if (cmd == DONT) {
        response = WONT;
    } else if (cmd == WILL) {
        response = (option == TELOPT_ECHO || option == TELOPT_SUPPRESS_GO_AHEAD) ? DO : DONT;
    } else if (cmd == WONT) {
        response = DONT;
    }

    sendTelnetCommand(response, option);
}

void calibratorController::sendTelnetCommand(unsigned char cmd, unsigned char option)
{
    QByteArray data;
    data.append(static_cast<char>(IAC));
    data.append(static_cast<char>(cmd));
    data.append(static_cast<char>(option));
    m_socket->write(data);
    m_socket->flush();
}

// ==================== 响应处理（核心优化） ====================

void calibratorController::processResponse(const QString &response)
{
    if (m_currentCommand.command.isEmpty()) {
        // 没有待处理命令，可能是初始提示符或心跳响应
        return;
    }

    // 1. 错误响应（-开头）
    if (isErrorResponse(response)) {
        QString errorMsg = parseErrorResponse(response);
        qDebug() << "❌ 错误:" << errorMsg;
        emit errorOccurred(errorMsg);
        finishCurrentCommand(false, response);
        return;
    }

    // 2. 成功响应（+开头或空）
    if (isSuccessResponse(response)) {
        qDebug() << "✓ 命令执行成功";
        
        // 对于设置命令，成功响应即可
        if (m_currentCommand.type == CommandType::SetResistance ||
            m_currentCommand.type == CommandType::SetOutput ||
            m_currentCommand.type == CommandType::SetRemote) {
            finishCurrentCommand(true, response);
        }
        return;
    }

    // 3. IDN响应
    if (isIDNResponse(response)) {
        qDebug() << "✓ 设备验证成功:" << response;
        finishCurrentCommand(true, response);
        return;
    }

    // 4. 查询响应（RES?返回的电阻值）
    if (m_currentCommand.type == CommandType::QueryResistance) {
        bool verified = verifyResistanceValue(response, m_currentCommand.expectedValue.toDouble());
        if (verified) {
            qDebug() << "✓ 电阻值验证成功:" << response;
        } else {
            qDebug() << "✗ 电阻值不匹配:" << response;
        }
        finishCurrentCommand(verified, response);
        return;
    }

    // 5. 其他查询响应
    qDebug() << "收到响应:" << response;
    finishCurrentCommand(true, response);
}

bool calibratorController::isErrorResponse(const QString &response)
{
    return response.startsWith('-');
}

bool calibratorController::isSuccessResponse(const QString &response)
{
    // +开头或空字符串都表示成功
    return response.startsWith('+') || response.isEmpty();
}

bool calibratorController::isIDNResponse(const QString &response)
{
    // 检查是否是MEATEST,M632开头
    return response.startsWith("MEATEST,M632");
}

bool calibratorController::verifyResistanceValue(const QString &response, double expected)
{
    // 响应格式：2.000000E+01 OHM
    // 提取数值部分
    QString valueStr = response;
    
    // 移除"OHM"后缀
    int ohmPos = valueStr.indexOf("OHM", Qt::CaseInsensitive);
    if (ohmPos > 0) {
        valueStr = valueStr.left(ohmPos).trimmed();
    }
    
    // 转换为double
    bool ok;
    double actual = valueStr.toDouble(&ok);
    
    if (!ok) {
        qDebug() << "无法解析电阻值:" << response;
        return false;
    }
    
    // 计算相对误差
    double error = qAbs(actual - expected);
    double relativeError = (expected != 0.0) ? (error / expected) : error;
    
    qDebug() << QString("期望: %1Ω, 实际: %2Ω, 误差: %3%")
                .arg(expected, 0, 'f', 3)
                .arg(actual, 0, 'f', 3)
                .arg(relativeError * 100, 0, 'f', 2);
    
    // 容差0.1%
    return relativeError <= 0.001;
}

QString calibratorController::parseErrorResponse(const QString &response)
{
    // 响应格式：-222,"Data out of range"
    // 提取错误码和描述
    
    int commaPos = response.indexOf(',');
    if (commaPos < 0) {
        return response;  // 无逗号，返回原始响应
    }
    
    QString errorCode = response.left(commaPos).trimmed();
    QString errorDesc = response.mid(commaPos + 1).trimmed();
    
    // 移除引号
    errorDesc = errorDesc.remove('"');
    
    return QString("错误 %1: %2").arg(errorCode).arg(errorDesc);
}

void calibratorController::finishCurrentCommand(bool success, const QString &response)
{
    // 更新同步状态
    m_syncSuccess = success;
    m_syncResponse = response;
    
    // 退出事件循环
    if (m_syncEventLoop && m_syncEventLoop->isRunning()) {
        m_syncEventLoop->quit();
    }
    
    // 清空当前命令
    m_currentCommand = CommandInfo();
}

// ==================== Socket事件处理 ====================

void calibratorController::onM632Connected()
{
    m_connected = true;
    qDebug() << "✓ M632连接成功:" << m_deviceIP;

    m_receiveBuffer.clear();
    m_rawBuffer.clear();
    m_keepAliveTimer->start();

    emit deviceConnected();
}

void calibratorController::onM632Disconnected()
{
    m_connected = false;
    m_remoteControlEnabled = false;
    
    qDebug() << "M632断开连接";

    m_keepAliveTimer->stop();
    m_commandQueue.clear();
    m_currentCommand = CommandInfo();
    m_charTimer->stop();
    m_syncTimeout->stop();

    if (m_syncEventLoop && m_syncEventLoop->isRunning()) {
        m_syncSuccess = false;
        m_syncEventLoop->quit();
    }

    emit deviceDisconnected();
}

void calibratorController::onM632ReadyRead()
{
    processTelnetData(m_socket->readAll());
}

void calibratorController::onM632Error(QAbstractSocket::SocketError error)
{
    QString errorMsg = QString("M632错误: %1").arg(m_socket->errorString());
    qDebug() << errorMsg;
    
    m_connected = false;
    emit errorOccurred(errorMsg);
}

void calibratorController::onKeepaliveTimeout()
{
    if (m_connected) {
        // 发送NOP心跳包
        QByteArray nop;
        nop.append(static_cast<char>(IAC));
        nop.append(static_cast<char>(0xF1));  // NOP
        m_socket->write(nop);
        m_socket->flush();
        qDebug() << "发送心跳包";
    }
}

void calibratorController::onSyncTimeout()
{
    if (m_syncEventLoop && m_syncEventLoop->isRunning()) {
        qWarning() << "命令超时:" << m_currentCommand.command.trimmed();
        finishCurrentCommand(false, "Timeout");
        emit errorOccurred("命令执行超时");
    }
}

void calibratorController::processCommandQueue()
{
    // 此方法保留用于未来可能的异步命令队列实现
}
