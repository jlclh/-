#include "calibrationcontroller.h"

calibrationController::calibrationController(QObject *parent) : QObject(parent)
  , m_calibratorController(nullptr)
  , m_switchController(nullptr)
  , m_rtdDriver(nullptr)
  , m_currentTaskIndex(0)
  , m_isCalibrating(false)
  , m_isPaused(false)
  , m_shouldStop(false)
  , m_rtdCardInitialized(false)
  , m_cardSN(0)
  , m_currentSlot(0)
{
    m_calibratorController = new calibratorController(this);
    m_switchController = new switchController(this);
    m_rtdDriver = new HitRtdDriver(this);

    connect(m_calibratorController, &calibratorController::deviceReadyAndVerified,
            this, &calibrationController::m632DeviceReady);
    connect(m_calibratorController, &calibratorController::deviceDisconnected,
            this, &calibrationController::m632DeviceDisconnected);
    connect(m_calibratorController, &calibratorController::errorOccurred,
            this, &calibrationController::onDeviceError);

    connect(m_switchController, &switchController::deviceConnected,
            this, &calibrationController::switchDeviceConnected);
    connect(m_switchController, &switchController::deviceDisconnected,
            this, &calibrationController::switchDeviceDisconnected);
    connect(m_switchController, &switchController::switchOperationCompleted,
            this, &calibrationController::onSwitchOperationCompleted);

    m_calibrationWatcher = new QFutureWatcher<void>(this);
    connect(m_calibrationWatcher, &QFutureWatcher<void>::finished,
            this, &calibrationController::onCalibrationComplete);

    // 初始化RTD配置
    memset(&m_rtdConfig, 0, sizeof(HIT_RTD_CHANNEL));
    // 初始化数据缓冲区
    memset(m_frameBuffer, 0, sizeof(m_frameBuffer));

    qDebug() << "校准控制器已初始化";
}

calibrationController::~calibrationController()
{
    if(m_isCalibrating) {
        stopCalibration();
        cleanupDeviceState();
    }
    
    if(m_database.isOpen()) {
        m_database.close();
    }
}

bool calibrationController::initializeDevices(const QString &m632IP, const QString &switchIP)
{
    qDebug() << "开始初始化设备...";

    if(!m_calibratorController->connectToM632(m632IP)) {
        emit calibrationError("M632连接失败");
        return false;
    }

    if(!m_calibratorController->verifyDevice()) {
        emit calibrationError("M632设备验证失败");
        return false;
    }

    if(!m_calibratorController->enableRemoteControl()) {
        emit calibrationError("M632远程控制启用失败");
        return false;
    }

    if(!m_switchController->initializeModbus(switchIP)) {
        emit calibrationError("多路开关连接失败");
        return false;
    }

//    char cardName[] = "HIT_RTD_A1";
//    if(!m_rtdDriver->openCard(0, cardName)){
//        emit calibrationError("RTD卡打开失败");
//        return false;
//    }
//    m_rtdDriver->resetCard();

    QThread::msleep(500);

    if(!initializeDeviceState()) {
        emit calibrationError("设备状态初始化失败");
        return false;
    }

    qDebug() << "✓ 所有设备初始化成功";
    return true;
}

bool calibrationController::initializeRTDCard(unsigned cardIndex, const QString &cardType)
{
    if(m_rtdCardInitialized) {
        qDebug() << "RTD卡已经初始化";
        return true;
    }

    qDebug() << QString("初始化RTD卡 - 槽位: %1, 类型: %2").arg(cardIndex).arg(cardType);

    // 将QString转换为char*
    QByteArray cardTypeBytes = cardType.toLatin1();
    char* cardTypeName = cardTypeBytes.data();

    // 调用驱动的openCard方法
    if(!m_rtdDriver->openCard(cardIndex, cardTypeName)) {
        emit calibrationError(QString("RTD卡初始化失败 - 槽位: %1").arg(cardIndex));
        return false;
    }

    // 复位卡
    m_rtdDriver->resetCard();

    // 保存当前槽位号
    m_currentSlot = cardIndex;

    // 获取卡的序列号
    m_cardSN = m_rtdDriver->getSN();
    qDebug() << QString("RTD卡序列号: 0x%1").arg(m_cardSN, 0, 16);

    m_rtdCardInitialized = true;
    qDebug() << "✓ RTD卡初始化成功";
    return true;
}

bool calibrationController::initializeDatabase()
{
    m_database = QSqlDatabase::addDatabase("QSQLITE");
    m_database.setDatabaseName("rtd_calibration.db");
    
    if(!m_database.open()) {
        emit calibrationError("数据库打开失败: " + m_database.lastError().text());
        return false;
    }
    
    return createTables();
}

bool calibrationController::createTables()
{
    QSqlQuery query(m_database);

    QString createRawDataTable = R"(
        CREATE TABLE IF NOT EXISTS rtd_raw_data (
            data_id INTEGER PRIMARY KEY AUTOINCREMENT,
            card_name VARCHAR NOT NULL,
            card_sn VARCHAR NOT NULL,
            channel_num INTEGER NOT NULL CHECK(channel_num BETWEEN 1 AND 16),
            sensor_type VARCHAR NOT NULL,
            calibration_point INTEGER NOT NULL CHECK(calibration_point BETWEEN 1 AND 9),
            standard_resistance REAL NOT NULL,
            measured_resistance REAL NOT NULL,
            resistance_error REAL NOT NULL,
            error_percent REAL NOT NULL,
            sample_count INTEGER DEFAULT 10,
            measurement_time TIMESTAMP NOT NULL,
            outside_temperature REAL NOT NULL,
            switch_position INTEGER
        )
    )";



    if(!query.exec(createRawDataTable)) {
        qDebug() << "创建原始数据表失败:" << query.lastError().text();
        return false;
    }

    QString createCoeffTable = R"(
        CREATE TABLE IF NOT EXISTS rtd_coefficients (
            coeff_id INTEGER PRIMARY KEY AUTOINCREMENT,
            card_name VARCHAR NOT NULL,
            card_sn VARCHAR NOT NULL,
            channel_num INTEGER NOT NULL CHECK(channel_num BETWEEN 1 AND 16),
            sensor_type VARCHAR NOT NULL,
            k_coeff REAL NOT NULL,
            b_coeff REAL NOT NULL,
            standard_deviation REAL NOT NULL,
            max_error_before REAL NOT NULL,
            max_error_after REAL NOT NULL,
            points_used INTEGER DEFAULT 9,
            fitting_type VARCHAR DEFAULT 'LSQ',
            calculation_time TIMESTAMP NOT NULL,
            applied_to_board BOOLEAN DEFAULT 0,
            apply_time TIMESTAMP
        )
    )";

    if(!query.exec(createCoeffTable)) {
        qDebug() << "创建系数表失败:" << query.lastError().text();
        return false;
    }

    return true;
}
// 入口
void calibrationController::startAutoCalibration(const QList<rtdXml> &tasks)
{
    if(m_isCalibrating) {
        emit calibrationError("校准正在进行中");
        return;
    }

    if(tasks.isEmpty()) {
        emit calibrationError("没有校准任务");
        return;
    }

    m_calibrationTasks.clear();
    m_channelData.clear();
    
    for(const rtdXml &config : tasks) {
        CalibrationTask task;
        task.config = config;
        task.completed = false;
        m_calibrationTasks.append(task);
    }

    groupTasksByChannel();
    
    m_currentTaskIndex = 0;
    m_isCalibrating = true;
    m_shouldStop = false;
    
    emit calibrationStarted(m_calibrationTasks.size());

    QFuture<void> future = QtConcurrent::run([this]() {
        executeCalibrationSequence();
    });

    m_calibrationWatcher->setFuture(future);
}

void calibrationController::stopCalibration()
{
    if(!m_isCalibrating) return;
    
    m_shouldStop = true;
    m_isCalibrating = false;
    
    if(m_calibrationWatcher && m_calibrationWatcher->isRunning()) {
        m_calibrationWatcher->cancel();
        m_calibrationWatcher->waitForFinished();
    }
    
    cleanupDeviceState();
    emit calibrationFinished();
}

void calibrationController::executeCalibrationSequence()
{
    qDebug() << "=== 开始校准序列 ===";

    if(!initializeDeviceState()) {
        QMetaObject::invokeMethod(this, [this]() {
            emit calibrationError("设备状态初始化失败");
        }, Qt::QueuedConnection);
        m_isCalibrating = false;
        return;
    }

    // 从第一个任务获取槽位号并初始化RTD卡
    if(!m_calibrationTasks.isEmpty()) {
        unsigned slotNum = m_calibrationTasks.first().config.slotNum.toUInt();
        QString cardType = "HIT_RTD_A1"; // 可以根据需要从配置中获取

        if(!initializeRTDCard(slotNum, cardType)) {
            QMetaObject::invokeMethod(this, [this]() {
                emit calibrationError("RTD卡初始化失败");
            }, Qt::QueuedConnection);
            m_isCalibrating = false;
            return;
        }
    }

    for(int i = 0; i < m_calibrationTasks.size() && !m_shouldStop; i++) {
        m_currentTaskIndex = i;
        CalibrationTask &task = m_calibrationTasks[i];

        // 检查是否需要切换槽位
        unsigned taskSlotNum = task.config.slotNum.toUInt();
        if(taskSlotNum != m_currentSlot) {
            m_rtdCardInitialized = false;
            if(!initializeRTDCard(taskSlotNum, "HIT_RTD_A1")) {
                QMetaObject::invokeMethod(this, [this]() {
                    emit calibrationError("RTD卡槽位切换失败");
                }, Qt::QueuedConnection);
                continue;
            }
        }
        
        QString status = QString("正在校准通道%1，校准点%2Ω")
                        .arg(task.config.channelNum)
                        .arg(task.config.calibrationPoint);
        
        QMetaObject::invokeMethod(this, [this, i, status]() {
            emit calibrationProgress(i + 1, m_calibrationTasks.size(), status);
        }, Qt::QueuedConnection);
        
        if(executeCalibrationTask(task)) {
            task.completed = true;
            processTaskData(task);
            
            QMetaObject::invokeMethod(this, [this, i, task]() {
                emit taskCompleted(i, task);
            }, Qt::QueuedConnection);
            
            int channelNum = task.config.channelNum.toInt();
            if(isChannelCompleted(channelNum)) {
                processChannelCompletion(channelNum);
            }
        } else {
            QString error = QString("任务%1执行失败").arg(i + 1);
            QMetaObject::invokeMethod(this, [this, error]() {
                emit calibrationError(error);
            }, Qt::QueuedConnection);
        }
        
        QThread::msleep(500);
    }
    
    cleanupDeviceState();
    m_isCalibrating = false;
    
    QMetaObject::invokeMethod(this, [this]() {
        emit calibrationFinished();
    }, Qt::QueuedConnection);
    
    qDebug() << "=== 校准序列完成 ===";
}
// 校准流程控制
bool calibrationController::executeCalibrationTask(CalibrationTask &task)
{
    try {
        int sourceChannel = task.config.sourceChannelNum.toInt();
        double targetResistance = task.config.calibrationPoint.toDouble();

        qDebug() << QString("\n>>> 执行任务：通道%1，电阻%2Ω <<<")
                    .arg(sourceChannel).arg(targetResistance);

        if(!m_calibratorController->isConnected()) {
            qDebug() << "M632未连接";
            emit calibrationError("M632连接丢失");
            return false;
        }

        qDebug() << "[1/5] 设置电阻值...";
        if(!m_calibratorController->setResistance(targetResistance)) {
            qDebug() << "✗ 电阻值设置失败";
            return false;
        }
        qDebug() << "✓ 电阻值设置成功";

        qDebug() << "[2/5] 打开M632输出...";
        if(!m_calibratorController->setOutputState(true)) {
            qDebug() << "✗ 打开输出失败";
            return false;
        }
        qDebug() << "✓ 输出已打开";
        
        QThread::msleep(500);

        qDebug() << QString("[3/5] 切换到多路开关通道%1...").arg(sourceChannel);
        if(!m_switchController->switchToChannel(sourceChannel)) {
            qDebug() << "✗ 多路开关切换失败";
            m_calibratorController->setOutputState(false);
            return false;
        }
        qDebug() << "✓ 多路开关切换成功";
        
        QThread::msleep(500);

        qDebug() << "[4/5] 开始采集数据...";
        task.collectedData = collectMeasurementData(task.config);

        if(task.collectedData.isEmpty()) {
            qDebug() << "✗ 数据采集失败";
            m_switchController->disconnectChannel(sourceChannel);
            QThread::msleep(200);
            m_calibratorController->setOutputState(false);
            return false;
        }

        double sum = 0.0;
        for(double value : task.collectedData) {
            sum += value;
        }
        task.averageValue = sum / task.collectedData.size();

        qDebug() << QString("✓ 数据采集完成，平均值: %1Ω").arg(task.averageValue, 0, 'f', 3);

        qDebug() << "[5/5] 保存数据...";
        if(!insertRawDataRecord(task)) {
            qDebug() << "⚠ 数据库保存失败";
        }

        qDebug() << "断开多路开关...";
        if(!m_switchController->disconnectChannel(sourceChannel)) {
            qDebug() << "⚠ 断开开关失败";
        }
        
        QThread::msleep(300);

        qDebug() << "关闭M632输出...";
        if(!m_calibratorController->setOutputState(false)) {
            qDebug() << "⚠ 关闭输出失败";
        }
        
        QThread::msleep(200);

        QMetaObject::invokeMethod(this, [this, task]() {
            emit measurementDataReady(task.config.channelNum.toInt(),
                                    task.collectedData, task.averageValue);
        }, Qt::QueuedConnection);

        qDebug() << ">>> 任务执行成功 <<<\n";
        return true;

    } catch(const std::exception &e) {
        qDebug() << "执行任务异常:" << e.what();
        try {
            int sourceChannel = task.config.sourceChannelNum.toInt();
            m_switchController->disconnectChannel(sourceChannel);
            m_calibratorController->setOutputState(false);
        } catch(...) {}
        return false;
    }
}

bool calibrationController::configureRTDChannel(int channelNum, const QString &rtdType)
{
    if(!m_rtdCardInitialized) {
        qDebug() << "RTD卡未初始化";
        return false;
    }

    qDebug() << QString("配置RTD通道 %1, 类型: %2").arg(channelNum).arg(rtdType);

    // 初始化配置结构
    memset(&m_rtdConfig, 0, sizeof(HIT_RTD_CHANNEL));

    // 确定传感器类型：0=PT100, 1=PT1000
    int sensorType = (rtdType.toUpper() == "PT1000") ? 1 : 0;

    // 配置所有通道
    for(int i = 0; i < CARD_RTD_CHANNEL_AMOUNT; i++) {
        if(i == (channelNum - 1)) {  // 通道号从1开始，数组索引从0开始
            m_rtdConfig.rxEnable[i] = true;           // 使能当前通道
            m_rtdConfig.movingAverage[i] = 128;       // 滑动平均窗口
            m_rtdConfig.rtdType[i] = sensorType;      // 传感器类型
            m_rtdConfig.minTemperature[i] = -100;     // 温度下限
            m_rtdConfig.maxTemperature[i] = 300;      // 温度上限
            m_rtdConfig.alphaCoefficient[i] = 0;      // Alpha系数
            m_rtdConfig.sampleRate[i] = 32;           // 采样率
        } else {
            m_rtdConfig.rxEnable[i] = false;
            m_rtdConfig.movingAverage[i] = 1;
            m_rtdConfig.rtdType[i] = sensorType;
            m_rtdConfig.sampleRate[i] = 2;
        }
    }

    // 下发配置到RTD卡
    m_rtdDriver->getConfigFromPC(&m_rtdConfig);
    m_rtdDriver->configEEPROM();
    m_rtdDriver->loadEEPROMtoCard();

    qDebug() << "✓ RTD通道配置完成";
    return true;
}

QVector<double> calibrationController::collectMeasurementData(const rtdXml &config)
{
    QVector<double> data;

    int channelNum = config.channelNum.toInt();
    int sampleCount = config.cycleNum.toInt();
    QString rtdType = config.rtdType;

    // 确定传感器类型
    int sensorType = (rtdType.toUpper() == "PT1000") ? 1 : 0;

    qDebug() << QString("开始采集数据 - 通道%1, 采样次数%2").arg(channelNum).arg(sampleCount);

    // 配置RTD通道
    if(!configureRTDChannel(channelNum, rtdType)) {
        qDebug() << "RTD通道配置失败";
        return data;
    }

    // 等待配置稳定
    QThread::msleep(500);

    // 采集数据
    for(int i = 0; i < sampleCount && !m_shouldStop; i++) {
        // 从RTD卡读取数据
        int bytesRead = m_rtdDriver->receiveData(m_frameBuffer, 1);

        if(bytesRead > 0) {
            // 解析数据帧获取电阻值
            double resistance = parseRTDFrame(m_frameBuffer, sensorType);
            data.append(resistance);

            qDebug() << QString("采样 %1/%2: %3Ω")
                        .arg(i + 1).arg(sampleCount).arg(resistance, 0, 'f', 3);
        } else {
            qDebug() << QString("采样 %1 失败，读取字节数: %2").arg(i + 1).arg(bytesRead);
        }

        // 采样间隔
        QThread::msleep(100);
    }

    qDebug() << QString("数据采集完成，共 %1 个样本").arg(data.size());
    return data;

//    QVector<double> data;
    
//    int sampleCount = config.cycleNum.toInt();
//    double baseValue = config.calibrationPoint.toDouble();

//    for(int i = 0; i < sampleCount && !m_shouldStop; i++) {
//        double noise = (qrand() % 100 - 50) / 1000.0;
//        data.append(baseValue + noise);
//        QThread::msleep(250);
//    }

//    return data;
}
// 解析RTD数据帧
double calibrationController::parseRTDFrame(char *buffer, int rtdType)
{
    float rt;
    float result;

    if(rtdType == 0) {
        // PT100
        rt = static_cast<float>(*reinterpret_cast<quint32*>(&buffer[8])) * 2500;
        result = rt / (1 << 26);
    } else {
        // PT1000
        rt = static_cast<float>(*reinterpret_cast<quint32*>(&buffer[8])) * 10000;
        result = rt / (1 << 25);
    }

    // 时间戳未解析

    return static_cast<double>(result);
}

bool calibrationController::writeCoefficientsToCard(int channelNum, double k, double b, const QString &rtdType)
{
    if(!m_rtdCardInitialized) {
        qDebug() << "RTD卡未初始化，无法写入系数";
        return false;
    }

    qDebug() << QString("写入校准系数到RTD卡 - 通道%1, k=%2, b=%3")
                .arg(channelNum).arg(k, 0, 'f', 6).arg(b, 0, 'f', 6);

    // 读取当前卡中的系数
    float coefficients[CARD_RTD_CHANNEL_AMOUNT * 2];

    if(rtdType.toUpper() == "PT100") {
        m_rtdDriver->getPt100Cofficient(coefficients);

        // 更新指定通道的系数
        int index = (channelNum - 1) * 2;
        coefficients[index] = static_cast<float>(k);
        coefficients[index + 1] = static_cast<float>(b);

        // 写回卡中
        m_rtdDriver->setPt100Cofficient(coefficients);
    } else {
        m_rtdDriver->getPt1000Cofficient(coefficients);

        // 更新指定通道的系数
        int index = (channelNum - 1) * 2;
        coefficients[index] = static_cast<float>(k);
        coefficients[index + 1] = static_cast<float>(b);

        // 写回卡中
        m_rtdDriver->setPt1000Cofficient(coefficients);
    }

    qDebug() << "✓ 校准系数写入成功";
    return true;
}

void calibrationController::processTaskData(CalibrationTask &task)
{
    int channelNum = task.config.channelNum.toInt();

    if(!m_channelData.contains(channelNum)) {
        ChannelCalibrationData channelData;
        channelData.channelNum = channelNum;
        channelData.sensorType = task.config.rtdType;
        channelData.coefficientsCalculated = false;
        m_channelData[channelNum] = channelData;
    }

    m_channelData[channelNum].standardValues.append(task.config.calibrationPoint.toDouble());
    m_channelData[channelNum].measuredValues.append(task.averageValue);
}

void calibrationController::processChannelCompletion(int channelNum)
{
    if(!m_channelData.contains(channelNum)) return;

    ChannelCalibrationData &channelData = m_channelData[channelNum];

    calculateChannelCoefficients(channelData);
    insertCoefficientRecord(channelData);

    // 将系数写入RTD卡
    if(m_rtdCardInitialized) {
        writeCoefficientsToCard(channelNum,
                               channelData.kCoeff,
                               channelData.bCoeff,
                               channelData.sensorType);
    }
    
    emit channelCompleted(channelNum, channelData);
}

void calibrationController::calculateChannelCoefficients(ChannelCalibrationData &channelData)
{
    if(channelData.standardValues.size() != channelData.measuredValues.size() ||
       channelData.standardValues.size() < 2) {
        return;
    }

    performLinearRegression(channelData.standardValues, channelData.measuredValues,
                           channelData.kCoeff, channelData.bCoeff);

    double sumSquaredResiduals = 0.0;
    int n = channelData.standardValues.size();

    for(int i = 0; i < n; i++) {
        double predicted = channelData.kCoeff * channelData.standardValues[i] + channelData.bCoeff;
        double residual = channelData.measuredValues[i] - predicted;
        sumSquaredResiduals += residual * residual;
    }

    channelData.standardDeviation = sqrt(sumSquaredResiduals / (n - 2));

    double maxError = 0.0;
    for(int i = 0; i < channelData.standardValues.size(); i++) {
        double predicted = channelData.kCoeff * channelData.standardValues[i] + channelData.bCoeff;
        double error = abs(predicted - channelData.measuredValues[i]);
        maxError = qMax(maxError, error);
    }

    channelData.maxError = maxError;
    channelData.coefficientsCalculated = true;
}

void calibrationController::performLinearRegression(const QVector<double> &x,
                                                    const QVector<double> &y,
                                                   double &slope, double &intercept)
{
    int n = x.size();
    if(n < 2) return;
    
    double sumX = 0, sumY = 0, sumXY = 0, sumXX = 0;
    
    for(int i = 0; i < n; i++) {
        sumX += x[i];
        sumY += y[i];
        sumXY += x[i] * y[i];
        sumXX += x[i] * x[i];
    }
    
    slope = (n * sumXY - sumX * sumY) / (n * sumXX - sumX * sumX);
    intercept = (sumY - slope * sumX) / n;
}

bool calibrationController::insertRawDataRecord(const CalibrationTask &task)
{
    QSqlQuery query(m_database);

    query.prepare(R"(
        INSERT INTO rtd_raw_data (
            card_name, card_sn, channel_num, sensor_type, calibration_point,
            standard_resistance, measured_resistance, resistance_error, error_percent,
            sample_count, measurement_time, outside_temperature, switch_position
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    )");

    double standardValue = task.config.calibrationPoint.toDouble();
    double error = task.averageValue - standardValue;
    double errorPercent = (error / standardValue) * 100.0;

    query.addBindValue("RTD_CARD_01");
    // SN号的获取
    query.addBindValue("SN001");
    query.addBindValue(task.config.channelNum.toInt());
    query.addBindValue(task.config.rtdType);
    query.addBindValue(1);
    query.addBindValue(standardValue);
    query.addBindValue(task.averageValue);
    query.addBindValue(error);
    query.addBindValue(errorPercent);
    query.addBindValue(task.collectedData.size());
    // 解析时间戳
    query.addBindValue(QDateTime::currentDateTime());
    query.addBindValue(25.0);
    query.addBindValue(task.config.sourceChannelNum.toInt());

    if(!query.exec()) {
        qDebug() << "插入原始数据失败:" << query.lastError().text();
        return false;
    }

    return true;
}

bool calibrationController::insertCoefficientRecord(const ChannelCalibrationData &channelData)
{
    QSqlQuery query(m_database);

    query.prepare(R"(
        INSERT INTO rtd_coefficients (
            card_name, card_sn, channel_num, sensor_type, k_coeff, b_coeff,
            standard_deviation, max_error_before, max_error_after, points_used,
            fitting_type, calculation_time, applied_to_board
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    )");

    query.addBindValue("RTD_CARD_01");
    query.addBindValue("SN001");
    query.addBindValue(channelData.channelNum);
    query.addBindValue(channelData.sensorType);
    query.addBindValue(channelData.kCoeff);
    query.addBindValue(channelData.bCoeff);
    query.addBindValue(channelData.standardDeviation);
    query.addBindValue(channelData.maxError);
    query.addBindValue(0.0);
    query.addBindValue(channelData.standardValues.size());
    query.addBindValue("LSQ");
    query.addBindValue(QDateTime::currentDateTime());
    query.addBindValue(false);

    if(!query.exec()) {
        qDebug() << "插入系数数据失败:" << query.lastError().text();
        return false;
    }

    return true;
}

void calibrationController::groupTasksByChannel()
{
    std::sort(m_calibrationTasks.begin(), m_calibrationTasks.end(),
              [](const CalibrationTask &a, const CalibrationTask &b) {
                  int channelA = a.config.channelNum.toInt();
                  int channelB = b.config.channelNum.toInt();
                  if(channelA == channelB) {
                      return a.config.calibrationPoint.toDouble() < 
                             b.config.calibrationPoint.toDouble();
                  }
                  return channelA < channelB;
              });
}

bool calibrationController::isChannelCompleted(int channelNum)
{
    int channelTaskCount = 0;
    int completedTaskCount = 0;

    for(const CalibrationTask &task : m_calibrationTasks) {
        if(task.config.channelNum.toInt() == channelNum) {
            channelTaskCount++;
            if(task.completed) {
                completedTaskCount++;
            }
        }
    }
    
    return channelTaskCount > 0 && channelTaskCount == completedTaskCount;
}

bool calibrationController::initializeDeviceState()
{
    qDebug() << "初始化设备状态...";

    if(!m_calibratorController->setOutputState(false)) {
        qDebug() << "关闭M632输出失败";
        return false;
    }

    QThread::msleep(200);

    if(!m_switchController->disconnectAllChannels()) {
        qDebug() << "断开所有开关失败";
        return false;
    }

    QThread::msleep(300);

    qDebug() << "✓ 设备状态初始化完成";
    return true;
}

void calibrationController::cleanupDeviceState()
{
    qDebug() << "清理设备状态...";

    try {
        m_calibratorController->setOutputState(false);
        QThread::msleep(200);
        m_switchController->disconnectAllChannels();
        QThread::msleep(300);
        qDebug() << "✓ 设备状态清理完成";
    } catch(...) {
        qDebug() << "清理设备状态时发生异常";
    }
}

void calibrationController::onCalibrationComplete() {}

void calibrationController::onSwitchOperationCompleted(int channel, bool success)
{
    if(!success) {
        emit calibrationError(QString("开关操作失败，通道: %1").arg(channel));
    }
}

void calibrationController::onDeviceError(const QString &error)
{
    emit calibrationError(QString("设备错误: %1").arg(error));
}

void calibrationController::pauseCalibration()
{
    if(m_isCalibrating && !m_isPaused) {
        m_isPaused = true;
    }
}

void calibrationController::resumeCalibration()
{
    if(m_isCalibrating && m_isPaused) {
        m_isPaused = false;
    }
}
