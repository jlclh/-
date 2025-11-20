#include "mainwindow.h"
#include "ui_mainwindow.h"

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_xmlManager(nullptr)
    , m_calibrationController(nullptr)
    , m_progressBar(nullptr)
    , m_statusLabel(nullptr)
    , m_deviceStatusLabel(nullptr)
    , m_isCalibrating(false)
    , m_devicesInitialized(false)
    , m_totalTasks(0)
    , m_completedTasks(0)
{
    ui->setupUi(this);

    // 加载应用程序设置
    m_settings = new QSettings("RTDCalibration", "Settings", this);
    loadSettings();

    // 创建XML管理器
    m_xmlManager = new xmlManager(this);

    // 设置表格视图属性和代理
    setupTableView();

    // 连接XML管理器的信号
    connect(m_xmlManager, &xmlManager::fileOperationFinished,
            this, &MainWindow::onFileOperationFinished);
    connect(m_xmlManager, &xmlManager::parseProgress,
            this, &MainWindow::onParseProgress);

    setLED(ui->labelM632LED, 0, 16);          // 灰色，未连接
    setLED(ui->labelRelayLED, 0, 16);

    // 不在构造函数中创建进度对话框，而是在需要时创建

    // 设置状态栏和进度条
    setupStatusBar();
    setupProgressBar();

    // 设置UI更新定时器，用于状态指示器的动态效果
    m_uiUpdateTimer = new QTimer(this);
    connect(m_uiUpdateTimer, &QTimer::timeout, this, &MainWindow::updateUI);
    m_uiUpdateTimer->start(1000); // 每秒更新一次

    // 初始化校准控制器（但不连接设备）
    m_calibrationController = new calibrationController(this);
    connectCalibrationSignals();

    setWindowTitle("RTD自动校准");


    // 初始状态设置
    enableControls(true);
    ui->pushButton_4->setEnabled(false); // 校准按钮初始禁用
    ui->pushButton_5->setEnabled(false); // 停止按钮初始禁用

    // 清空显示区域
    ui->lineEdit->clear();
    ui->lineEdit_2->clear();
    ui->lineEdit_3->clear();
}

// 设置表格视图属性
void MainWindow::setupTableView()
{
    // 设置表格数据模型
    ui->tableView->setModel(m_xmlManager->getTableModel());

    // 为传感器类型列（第4列，索引为4）设置下拉委托
    SensorTypeDelegate *sensorDelegate = new SensorTypeDelegate(this);
    ui->tableView->setItemDelegateForColumn(4, sensorDelegate);

    // 设置表格属性
    ui->tableView->setAlternatingRowColors(true);                           // 交替行颜色
    ui->tableView->setSelectionBehavior(QAbstractItemView::SelectRows);     // 整行选择
    ui->tableView->setSelectionMode(QAbstractItemView::SingleSelection);    // 单选模式
    ui->tableView->horizontalHeader()->setStretchLastSection(true);         // 最后一列自动拉伸
    ui->tableView->verticalHeader()->setVisible(false);                     // 隐藏行号

    // 调整列宽自适应
    ui->tableView->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);

    // 修改编辑触发方式 - 只允许双击编辑
    ui->tableView->setEditTriggers(QAbstractItemView::DoubleClicked);

//    ui->tableView->setEditTriggers(QAbstractItemView::DoubleClicked |
//                                   QAbstractItemView::EditKeyPressed);
//    ui->tableView->setEditTriggers(QAbstractItemView::DoubleClicked |
//                                   QAbstractItemView::SelectedClicked |
//                                   QAbstractItemView::EditKeyPressed);

    // 移除了 QAbstractItemView::SelectedClicked，这样单击不会进入编辑模式

    // 设置右键菜单
    m_xmlManager->setupContextMenu(ui->tableView);
}

// 连接校准控制器信号
void MainWindow::connectCalibrationSignals()
{
    connect(m_calibrationController, &calibrationController::calibrationStarted,
            this, &MainWindow::onCalibrationStarted);
    connect(m_calibrationController, &calibrationController::calibrationProgress,
            this, &MainWindow::onCalibrationProgress);
    connect(m_calibrationController, &calibrationController::taskCompleted,
            this, &MainWindow::onTaskCompleted);
    connect(m_calibrationController, &calibrationController::channelCompleted,
            this, &MainWindow::onChannelCompleted);
    connect(m_calibrationController, &calibrationController::calibrationFinished,
            this, &MainWindow::onCalibrationFinished);
    connect(m_calibrationController, &calibrationController::calibrationError,
            this, &MainWindow::onCalibrationError);
    connect(m_calibrationController, &calibrationController::measurementDataReady,
            this, &MainWindow::onMeasurementDataReady);

    // 连接设备状态信号（新增）
    connect(m_calibrationController, &calibrationController::m632DeviceReady,
            this, &MainWindow::onM632DeviceReady);
    connect(m_calibrationController, &calibrationController::m632DeviceDisconnected,
            this, &MainWindow::onM632DeviceDisconnected);
    connect(m_calibrationController, &calibrationController::switchDeviceConnected,
            this, &MainWindow::onSwitchDeviceConnected);
    connect(m_calibrationController, &calibrationController::switchDeviceDisconnected,
            this, &MainWindow::onSwitchDeviceDisconnected);
}

// M632设备连接并验证成功处理
void MainWindow::onM632DeviceReady()
{
    // 更新M632 LED状态为绿色（已连接）
    setLED(ui->labelM632LED, 2, 16);

    // 更新设备状态标签
    m_deviceStatusLabel->setText("M632已连接");

    // 在文本浏览器中显示消息
    ui->textBrowser->append("✅ M632设备连接并验证成功");

    qDebug() << "M632设备就绪";
}

// M632设备断开处理
void MainWindow::onM632DeviceDisconnected()
{
    // 更新M632 LED状态为灰色（未连接）
    setLED(ui->labelM632LED, 0, 16);

    // 更新设备状态标签
    m_deviceStatusLabel->setText("M632已断开");

    // 在文本浏览器中显示消息
    ui->textBrowser->append("⚠️ M632设备断开连接");

    // 如果正在校准，停止校准
    if(m_isCalibrating) {
        m_calibrationController->stopCalibration();
        QMessageBox::warning(this, "设备断开", "M632设备断开连接，校准已停止");
    }

    // 设备断开后，禁用校准按钮
    m_devicesInitialized = false;
    ui->pushButton_4->setEnabled(false);

    qDebug() << "M632设备断开";
}

// 多路开关设备连接成功处理
void MainWindow::onSwitchDeviceConnected()
{
    // 更新多路开关LED状态为绿色（已连接）
    setLED(ui->labelRelayLED, 2, 16);

    // 更新设备状态标签
    if(m_deviceStatusLabel->text().contains("M632已连接")) {
        m_deviceStatusLabel->setText("所有设备已连接");
    } else {
        m_deviceStatusLabel->setText("多路开关已连接");
    }

    // 在文本浏览器中显示消息
    ui->textBrowser->append("✅ 多路开关连接成功");

    qDebug() << "多路开关设备连接成功";
}

// 多路开关设备断开处理
void MainWindow::onSwitchDeviceDisconnected()
{
    // 更新多路开关LED状态为灰色（未连接）
    setLED(ui->labelRelayLED, 0, 16);

    // 更新设备状态标签
    m_deviceStatusLabel->setText("多路开关已断开");

    // 在文本浏览器中显示消息
    ui->textBrowser->append("⚠️ 多路开关断开连接");

    // 如果正在校准，停止校准
    if(m_isCalibrating) {
        m_calibrationController->stopCalibration();
        QMessageBox::warning(this, "设备断开", "多路开关断开连接，校准已停止");
    }

    // 设备断开后，禁用校准按钮
    m_devicesInitialized = false;
    ui->pushButton_4->setEnabled(false);

    qDebug() << "多路开关设备断开";
}

// 设置状态栏
void MainWindow::setupStatusBar()
{
    // 创建状态栏组件
    m_statusLabel = new QLabel("就绪", this);
    m_deviceStatusLabel = new QLabel("设备未连接", this);

    // 添加到状态栏
    statusBar()->addWidget(m_statusLabel, 1);               // 主状态标签，占用剩余空间
    statusBar()->addPermanentWidget(m_deviceStatusLabel);   // 设备状态标签，固定
}

// 设置进度条
void MainWindow::setupProgressBar()
{
    // 创建进度条并添加到状态栏
    m_progressBar = new QProgressBar(this);
    m_progressBar->setVisible(false);   // 初始隐藏
    m_progressBar->setRange(0, 100);
    statusBar()->addPermanentWidget(m_progressBar);
}

// 加载应用设置
void MainWindow::loadSettings()
{
    // 从配置文件加载设备IP地址
    m_m632IP = m_settings->value("devices/m632_ip", "192.168.1.100").toString();
    m_switchIP = m_settings->value("devices/switch_ip", "192.168.1.101").toString();

    // 恢复窗口状态和位置
    restoreGeometry(m_settings->value("geometry").toByteArray());
    restoreState(m_settings->value("windowState").toByteArray());
}

// 打开配置文件按钮事件
void MainWindow::on_pushButton_clicked()
{
    // 禁用控件防止重复操作
    enableControls(false);
    // 调用XML管理器打开文件
    m_xmlManager->openXmlFile();
}

void MainWindow::on_pushButton_2_clicked()
{
    // 保存XML文件
    m_xmlManager->saveXmlFile();
}

void MainWindow::on_pushButton_3_clicked()
{
    // 插入新行
    m_xmlManager->insertNewRow();
}

// 开始校准按钮事件
void MainWindow::on_pushButton_4_clicked() // 开始校准
{
    // 检查是否有校准任务
    QList<rtdXml> tasks = m_xmlManager->getTableModel()->getRtdConfigs();
    if(tasks.isEmpty()) {
        QMessageBox::warning(this, "警告", "没有校准任务，请先加载配置文件");
        return;
    }

    // 检查设备是否已初始化
    if(!m_devicesInitialized) {
        if(!initializeDevices()) {
            return;
        }
    }

    // 确认开始校准
    int ret = QMessageBox::question(this, "确认校准",
                                   QString("确定要开始自动校准吗？\n共有 %1 个校准任务")
                                   .arg(tasks.size()),
                                   QMessageBox::Yes | QMessageBox::No);

    if(ret != QMessageBox::Yes) {
        return;
    }

    // 清空显示区域
    ui->textBrowser->clear();
    ui->lineEdit->clear();
    ui->lineEdit_2->clear();
    ui->lineEdit_3->clear();

    // 更新UI状态
    enableControls(false);
    ui->pushButton_5->setEnabled(true); // 启用停止按钮

    // 开始校准
    m_calibrationController->startAutoCalibration(tasks);
}

void MainWindow::on_pushButton_5_clicked() // 停止校准
{
    if(!m_isCalibrating) {
        return;
    }

    int ret = QMessageBox::question(this, "确认停止",
                                   "确定要停止当前校准吗？\n已完成的数据将会保存。",
                                   QMessageBox::Yes | QMessageBox::No);

    if(ret == QMessageBox::Yes) {
        m_calibrationController->stopCalibration();
        ui->textBrowser->append("用户停止校准...");
    }
}

void MainWindow::on_pushButton_6_clicked() // 查看数据库
{
    // 这里可以打开一个数据库查看对话框
    // 或者导出数据到文件
    QString info = QString("数据库位置: rtd_calibration.db\n"
                          "可以使用SQLite工具查看详细数据\n\n"
                          "表结构:\n"
                          "- rtd_raw_data: 原始校准数据\n"
                          "- rtd_coefficients: 校准系数数据\n"
                          "- rtd_verify_data: 校准后验证数据");
    QMessageBox::information(this, "数据库信息", info);
}

void MainWindow::on_pushButton_7_clicked() // 删除任务
{
    // 通过xmlManager处理删除功能
    m_xmlManager->deleteSelectedRow();
}

// 文件操作完成处理
void MainWindow::onFileOperationFinished(const QString &message)
{
    // 在文本浏览器中显示消息
    ui->textBrowser->append(message);

    // 重新启用控件
    enableControls(true);

    // 如果有任务且设备已初始化，启用校准按钮
    if(!m_xmlManager->getTableModel()->getRtdConfigs().isEmpty() && m_devicesInitialized) {
        ui->pushButton_4->setEnabled(true);
    }
}

// 文件解析进度处理
void MainWindow::onParseProgress(const QString &message)
{
    // 在文本浏览器中显示进度消息
    ui->textBrowser->append(message);
}

// 校准开始信号处理
void MainWindow::onCalibrationStarted(int totalTasks)
{
    // 更新校准状态
    m_isCalibrating = true;
    m_totalTasks = totalTasks;
    m_completedTasks = 0;
    // 显示进度条并设置范围
    m_progressBar->setVisible(true);
    m_progressBar->setRange(0, totalTasks);
    m_progressBar->setValue(0);
    // 更新状态标签
    m_statusLabel->setText("校准进行中...");
    ui->textBrowser->append(QString("=== 开始自动校准，共 %1 个任务 ===").arg(totalTasks));

    // 更新LED状态为正在工作
    setLED(ui->labelM632LED, 3, 16);    // 黄色，工作中
    setLED(ui->labelRelayLED, 3, 16);   // 黄色，工作中
}

// 校准进度更新处理
void MainWindow::onCalibrationProgress(int current, int total, const QString &status)
{
    // 更新进度条
    m_progressBar->setValue(current);
    // 更新状态标签
    m_statusLabel->setText(status);
    // 在textBrowser中显示进度
    ui->textBrowser->append(QString("[%1/%2] %3").arg(current).arg(total).arg(status));
}

// 单个任务完成处理
void MainWindow::onTaskCompleted(int taskIndex, const CalibrationTask &task)
{
    m_completedTasks++;

    QString result = QString("任务 %1 完成 - 通道%2，标准值%3Ω，测量值%4Ω")
                    .arg(taskIndex + 1)
                    .arg(task.config.channelNum)
                    .arg(task.config.calibrationPoint)
                    .arg(task.averageValue, 0, 'f', 3);

    ui->textBrowser->append(result);

    // 更新统计信息
    ui->lineEdit_3->setText(QString::number(m_completedTasks));
}

// 通道校准完成处理
void MainWindow::onChannelCompleted(int channelNum, const ChannelCalibrationData &channelData)
{
    QString coeffResult = QString("● 通道%1校准系数计算完成:")
                         .arg(channelNum);
    ui->textBrowser->append(coeffResult);
    ui->textBrowser->append(QString("   k = %1, b = %2")
                           .arg(channelData.kCoeff, 0, 'f', 6)
                           .arg(channelData.bCoeff, 0, 'f', 6));
    ui->textBrowser->append(QString("   最大误差 = %1Ω")
                           .arg(channelData.maxError, 0, 'f', 3));
}

// 校准流程完成处理
void MainWindow::onCalibrationFinished()
{
    // 重置校准状态
    m_isCalibrating = false;
    // 隐藏进度条
    m_progressBar->setVisible(false);
    m_statusLabel->setText("校准完成");

    ui->textBrowser->append("=== 自动校准完成 ===");

    // 恢复控件状态
    enableControls(true);
    ui->pushButton_5->setEnabled(false);

    // 更新LED状态
    setLED(ui->labelM632LED, 2, 16);    // 绿色，完成
    setLED(ui->labelRelayLED, 2, 16);   // 绿色，完成

    // 显示完成提示
    QMessageBox::information(this, "校准完成",
                            QString("自动校准已完成！\n共处理 %1 个任务，完成 %2 个")
                            .arg(m_totalTasks).arg(m_completedTasks));
}

// 校准错误处理
void MainWindow::onCalibrationError(const QString &error)
{
    ui->textBrowser->append(QString("❌ 错误: %1").arg(error));
    m_statusLabel->setText("校准出错");

    // 更新LED为错误状态（需修改）
    setLED(ui->labelM632LED, 1, 16);    // 红色，错误
    setLED(ui->labelRelayLED, 1, 16);   // 红色，错误

    QMessageBox::critical(this, "校准错误", error);

    // 如果校准过程中出错，恢复控件状态
    if(m_isCalibrating) {
        enableControls(true);
        ui->pushButton_5->setEnabled(false);
        m_progressBar->setVisible(false);
        m_isCalibrating = false;
    }
}

// 测量数据就绪处理
void MainWindow::onMeasurementDataReady(int channel, const QVector<double> &data, double average)
{
    // 更新QCustomPlot显示
//    updatePlot(channel, data, average);

    // 更新界面显示
    ui->lineEdit_2->setText(QString::number(average, 'f', 3));

    // 更新当前校准信息
    ui->lineEdit->setText(QString("通道%1").arg(channel));
}

// 初始化测试设备
bool MainWindow::initializeDevices()
{
    // 显示进度对话框
    QProgressDialog progress("正在初始化设备...", "取消", 0, 3, this);
    progress.setWindowModality(Qt::WindowModal);
    progress.show();
    // 步骤1：连接M632程控电阻箱
    progress.setLabelText("连接M632程控电阻箱...");
    progress.setValue(1);
    QApplication::processEvents();

    if(!m_calibrationController->initializeDevices(m_m632IP, m_switchIP)) {
        progress.close();
        QMessageBox::critical(this, "初始化失败", "设备初始化失败，请检查设备连接和IP配置");
        showDeviceConfigDialog();
        return false;
    }
    // 步骤2：初始化数据库
    progress.setLabelText("初始化数据库...");
    progress.setValue(2);
    QApplication::processEvents();

    if(!m_calibrationController->initializeDatabase()) {
        progress.close();
        QMessageBox::critical(this, "初始化失败", "数据库初始化失败");
        return false;
    }
    // 步骤3：完成初始化
    progress.setValue(3);
    progress.close();
    // 更新状态标志
    m_devicesInitialized = true;
    m_deviceStatusLabel->setText("设备已连接");

    // 如果有校准任务，启用校准按钮
    if(!m_xmlManager->getTableModel()->getRtdConfigs().isEmpty()) {
        ui->pushButton_4->setEnabled(true);
    }

    // 更新LED状态
    setLED(ui->labelM632LED, 2, 16);    // 绿色，已连接
    setLED(ui->labelRelayLED, 2, 16);   // 绿色，已连接

    ui->textBrowser->append("✅ 设备初始化成功");
    m_statusLabel->setText("设备就绪");
    return true;
}

// 显示设备配置对话框
void MainWindow::showDeviceConfigDialog()
{
    bool ok;
    QString newM632IP = QInputDialog::getText(this, "M632 IP配置",
                                             "请输入M632设备IP地址:",
                                             QLineEdit::Normal, m_m632IP, &ok);
    if(ok && !newM632IP.isEmpty()) {
        m_m632IP = newM632IP;
        m_settings->setValue("devices/m632_ip", m_m632IP);
    }

    QString newSwitchIP = QInputDialog::getText(this, "开关 IP配置",
                                               "请输入多路开关IP地址:",
                                               QLineEdit::Normal, m_switchIP, &ok);
    if(ok && !newSwitchIP.isEmpty()) {
        m_switchIP = newSwitchIP;
        m_settings->setValue("devices/switch_ip", m_switchIP);
    }
}

// 更新测量数据图表
//void MainWindow::updatePlot(int channel, const QVector<double> &data, double average)
//{
//    QCustomPlot *customPlot = ui->widget;

//    // 清除旧数据图线
//    customPlot->clearGraphs();

//    if(data.isEmpty()) return;

//    // 添加测量数据图线
//    customPlot->addGraph();
//    customPlot->graph(0)->setName(QString("通道%1测量值").arg(channel));
//    customPlot->graph(0)->setPen(QPen(Qt::blue, 2));
//    customPlot->graph(0)->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssCircle, 4));

//    // 设置X轴数据（采样点序号）
//    QVector<double> x(data.size());
//    for(int i = 0; i < data.size(); i++) {
//        x[i] = i + 1;
//    }
//    customPlot->graph(0)->setData(x, data);

//    // 添加平均值参考线
//    customPlot->addGraph();
//    customPlot->graph(1)->setName(QString("平均值: %1Ω").arg(average, 0, 'f', 3));
//    customPlot->graph(1)->setPen(QPen(Qt::red, 2, Qt::DashLine));   // 红色虚线

//    QVector<double> avgLine(data.size(), average);  // 创建平均值水平线
//    customPlot->graph(1)->setData(x, avgLine);

//    // 设置坐标轴标签
//    customPlot->xAxis->setLabel("采样点");
//    customPlot->yAxis->setLabel("电阻值(Ω)");
//    // 显示图例
//    customPlot->legend->setVisible(true);
//    customPlot->legend->setFont(QFont("Arial", 9));

//    // 设置网格线
//    customPlot->xAxis->grid()->setVisible(true);
//    customPlot->yAxis->grid()->setVisible(true);

//    // 自适应坐标轴范围
//    customPlot->rescaleAxes();

//    // 给Y轴留一点余量，方便观察
//    QCPRange yRange = customPlot->yAxis->range();
//    double margin = yRange.size() * 0.05;       // 5%的余量
//    customPlot->yAxis->setRange(yRange.lower - margin, yRange.upper + margin);
//    // 重绘图表
//    customPlot->replot();
//}

// 控制界面控件的启用状态
void MainWindow::enableControls(bool enabled)
{
    ui->pushButton_3->setEnabled(enabled);
    ui->pushButton->setEnabled(enabled);
    ui->pushButton_2->setEnabled(enabled);
    ui->pushButton_4->setEnabled(enabled);
    ui->pushButton_5->setEnabled(enabled);
    ui->pushButton_6->setEnabled(enabled);

    // 校准按钮的启用需要同时满足enabled和设备已初始化以及有任务
    if(enabled && m_devicesInitialized &&
       !m_xmlManager->getTableModel()->getRtdConfigs().isEmpty()) {

        ui->pushButton_4->setEnabled(true);
    } else {
        ui->pushButton_4->setEnabled(false);
    }
}

// UI更新定时器处理
void MainWindow::updateUI()
{
    // 定期更新UI状态
    if(m_isCalibrating) {
        // 可以添加一些动态效果，比如闪烁等
        static bool blink = false;
        blink = !blink;
        if(blink) {
            setLED(ui->labelM632LED, 3, 16);    // 黄色
            setLED(ui->labelRelayLED, 3, 16);   // 黄色
        } else {
            setLED(ui->labelM632LED, 2, 16);    // 绿色
            setLED(ui->labelRelayLED, 2, 16);   // 绿色
        }
    }
}

// 该函数将label控件变成一个圆形指示灯，需要指定颜色color以及直径size
// color 0:灰（未连接） 1:红（错误） 2:绿（已连接/正常） 3:黄（工作中）
// size  单位是像素
void MainWindow::setLED(QLabel* label, int color, int size)
{
    // 将label中的文字清空
    label->setText("");
    // 先设置矩形大小
    // 如果ui界面设置的label大小比最小宽度和高度小，矩形将被设置为最小宽度和最小高度；
    // 如果ui界面设置的label大小比最小宽度和高度大，矩形将被设置为最大宽度和最大高度；
    QString min_width = QString("min-width: %1px;").arg(size);              // 最小宽度：size
    QString min_height = QString("min-height: %1px;").arg(size);            // 最小高度：size
    QString max_width = QString("max-width: %1px;").arg(size);              // 最小宽度：size
    QString max_height = QString("max-height: %1px;").arg(size);            // 最小高度：size
    // 再设置边界形状及边框
    QString border_radius = QString("border-radius: %1px;").arg(size/2);    // 边框是圆角，半径为size/2
    QString border = QString("border:1px solid black;");                    // 边框为1px黑色
    // 最后设置背景颜色
    QString background = "background-color:";
    switch (color) {
    case 0:
        // 灰色
        background += "rgb(190,190,190)";
        break;
    case 1:
        // 红色
        background += "rgb(255,0,0)";
        break;
    case 2:
        // 绿色
        background += "rgb(0,255,0)";
        break;
    case 3:
        // 黄色
        background += "rgb(255,255,0)";
        break;
    default:
        break;
    }

    const QString SheetStyle = min_width + min_height + max_width +
                                max_height + border_radius + border + background;
    label->setStyleSheet(SheetStyle);
}
// 保存应用设置
void MainWindow::saveSettings()
{
    // 保存窗口几何信息和状态
    m_settings->setValue("geometry", saveGeometry());
    m_settings->setValue("windowState", saveState());
    m_settings->setValue("devices/m632_ip", m_m632IP);
    m_settings->setValue("devices/switch_ip", m_switchIP);
}

MainWindow::~MainWindow()
{
    // 保存设置
    saveSettings();

    // 停止校准
    if(m_isCalibrating && m_calibrationController) {
        m_calibrationController->stopCalibration();
    }

    delete ui;
}
