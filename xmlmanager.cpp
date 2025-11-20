#include "xmlmanager.h"
#include <QTextBrowser>
#include <QDebug>

// ====================
// XmlTableModel 实现
// ====================

xmlTableModel::xmlTableModel(QObject *parent)
    : QAbstractTableModel(parent)
{
    // 初始化表格列标题
    m_headers << "ID" << "槽位号" << "通道号" << "源通道号" << "传感器型号"
              << "校准点" << "循环次数";
}
// 返回表格行数
int xmlTableModel::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent)
    return m_rtdConfigs.size();
}
// 返回表格列数
int xmlTableModel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent)
    return m_headers.size();
}
// 获取指定位置的数据
QVariant xmlTableModel::data(const QModelIndex &index, int role) const
{
    // 检查索引有效性
    if (!index.isValid() || index.row() >= m_rtdConfigs.size())
        return QVariant();

    const rtdXml &rtdXml = m_rtdConfigs.at(index.row());

    if (role == Qt::DisplayRole) {
        // 根据列索引返回对应的数据
        switch (index.column()) {
        case 0: return rtdXml.id;
        case 1: return rtdXml.slotNum;
        case 2: return rtdXml.channelNum;
        case 3: return rtdXml.sourceChannelNum;
        case 4: return rtdXml.rtdType;
        case 5: return rtdXml.calibrationPoint;
        case 6: return rtdXml.cycleNum;
        default: return QVariant();
        }
    }
    else if (role == Qt::TextAlignmentRole) {
        // 设置文本对齐方式
        if (index.column() == 0 || index.column() == 4) {
            return Qt::AlignCenter;     // ID和传感器类型居中
        }
        return static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter);  // 其他列左对齐垂直居中
    }

    return QVariant();
}
// 获取表头数据
QVariant xmlTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation == Qt::Horizontal && role == Qt::DisplayRole) {
        if (section < m_headers.size()) {
            return m_headers.at(section);
        }
    }
    return QVariant();
}
// 返回指定位置的项标志
Qt::ItemFlags xmlTableModel::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return Qt::NoItemFlags;
    // 所有单元格都可以被启用、选择和编辑
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable;
}
// 设置指定位置的数据
bool xmlTableModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    // 检查索引有效性和角色类型
    if (!index.isValid() || index.row() >= m_rtdConfigs.size() || role != Qt::EditRole)
        return false;

    rtdXml &rtd = m_rtdConfigs[index.row()];
    QString oldRtdType = rtd.rtdType; // 保存旧类型，用于检测类型变化
    // 根据列索引设置对应的数据
    switch (index.column()) {
    case 0: rtd.id = value.toString(); break;
    case 1: rtd.slotNum = value.toString(); break;
    case 2: rtd.channelNum = value.toString(); break;
    case 3: rtd.sourceChannelNum = value.toString(); break;
    case 4:
        rtd.rtdType = value.toString();
        // 如果传感器类型改变，自动更新校准点和通道号
        if (oldRtdType != rtd.rtdType) {
            updateConfigOnTypeChange(index.row());
        }
        break;
    case 5: rtd.calibrationPoint = value.toString(); break;
    case 6: rtd.cycleNum = value.toString(); break;
    default: return false;
    }
    // 通知视图数据已改变
    emit dataChanged(index, index);
    return true;
}
// 设置完整的配置数据列表
void xmlTableModel::setRtdConfigs(const QList<rtdXml> &configs)
{
    // 通知视图即将重置模型
    beginResetModel();
    m_rtdConfigs = configs;
    endResetModel();
}
// 清空所有数据
void xmlTableModel::clearData()
{
    beginResetModel();
    m_rtdConfigs.clear();
    endResetModel();
}
// 获取当前所有配置数据
QList<rtdXml> xmlTableModel::getRtdConfigs() const
{
    return m_rtdConfigs;
}
// 在表格末尾插入新行
void xmlTableModel::insertNewRow()
{
    int row = m_rtdConfigs.size();
    // 通知视图开始插入行操作
    beginInsertRows(QModelIndex(), row, row);

    rtdXml newConfig = createDefaultRtdConfig();
    m_rtdConfigs.append(newConfig);
    // 通知视图插入行操作完成
    endInsertRows();
}
// 在指定位置插入新行
void xmlTableModel::insertRowAt(int row)
{
    if (row < 0 || row > m_rtdConfigs.size())
        return;

    beginInsertRows(QModelIndex(), row, row);

    rtdXml newConfig = createDefaultRtdConfig();
    m_rtdConfigs.insert(row, newConfig);

    endInsertRows();
}
// 删除指定位置的行
void xmlTableModel::removeRowAt(int row)
{
    if (row < 0 || row >= m_rtdConfigs.size())
        return;

    beginRemoveRows(QModelIndex(), row, row);
    m_rtdConfigs.removeAt(row);
    endRemoveRows();
}
// 创建默认的RTD配置
rtdXml xmlTableModel::createDefaultRtdConfig() const
{
    rtdXml config;

    // 智能生成唯一ID
    QStringList existingIds;
    for (const rtdXml &rtd : m_rtdConfigs) {
        existingIds.append(rtd.id);
    }

    int newId = 1;
    QString idStr;
    do {
        idStr = QString("%1").arg(newId, 3, 10, QChar('0'));    // 格式化为3位数字
        newId++;
    } while (existingIds.contains(idStr) && newId <= 999);

    config.id = idStr;
    config.slotNum = "1";

    // 默认传感器类型（用户可以后续修改）
    config.rtdType = "PT1000";

    // 根据当前传感器类型统计已有配置数量
    int sameTypeCount = 0;
    for (const rtdXml &rtd : m_rtdConfigs) {
        if (rtd.rtdType == config.rtdType) {
            sameTypeCount++;
        }
    }

    // 根据同类型配置数量计算通道号和校准点
    int channelNum = sameTypeCount / 9 + 1;  // 每9个配置一个通道
    int pointIndex = sameTypeCount % 9;       // 在当前通道中的校准点索引 (0-8)

    config.channelNum = QString::number(channelNum);
    config.sourceChannelNum = QString::number(channelNum);     // 源通道与目标通道相同

    // 定义9个标准校准点电阻值 (PT100在不同温度下的标准电阻值)
    QVector<QString> pt100Points = {
        "60.26",   // -100°C
        "80.31",   // -50°C
        "100.00",  // 0°C
        "119.40",  // 50°C
        "138.51",  // 100°C
        "157.33",  // 150°C
        "175.86",  // 200°C
        "194.07",  // 250°C
        "212.05"   // 300°C
    };

    QVector<QString> pt1000Points = {
        "602.6",   // -100°C
        "803.1",   // -50°C
        "1000.0",  // 0°C
        "1194.0",  // 50°C
        "1385.1",  // 100°C
        "1573.3",  // 150°C
        "1758.6",  // 200°C
        "1940.7",  // 250°C
        "2120.5"   // 300°C
    };
    // 根据传感器类型选择对应的校准点
    if (config.rtdType == "PT1000") {
        config.calibrationPoint = pt1000Points[pointIndex];
    } else {
        config.calibrationPoint = pt100Points[pointIndex];
    }

    config.cycleNum = "10";     // 默认采样10次

    return config;
}

// 传感器类型改变时更新相关配置
void xmlTableModel::updateConfigOnTypeChange(int row)
{
    if (row < 0 || row >= m_rtdConfigs.size()) return;

    rtdXml &config = m_rtdConfigs[row];

    // 重新计算通道号和校准点
    int sameTypeCount = 0;
    for (int i = 0; i < m_rtdConfigs.size(); i++) {
        if (i != row && m_rtdConfigs[i].rtdType == config.rtdType) {
            sameTypeCount++;
        }
    }

    // 重新分配通道号
    int channelNum = sameTypeCount / 9 + 1;
    int pointIndex = sameTypeCount % 9;

    config.channelNum = QString::number(channelNum);
    config.sourceChannelNum = QString::number(channelNum);

    // 根据类型设置相应的校准点
    QVector<QString> pt100Points = {
        "60.26", "80.31", "100.00", "119.40", "138.51",
        "157.33", "175.86", "194.07", "212.05"
    };

    QVector<QString> pt1000Points = {
        "602.6", "803.1", "1000.0", "1194.0", "1385.1",
        "1573.3", "1758.6", "1940.7", "2120.5"
    };

    if (config.rtdType == "PT1000") {
        config.calibrationPoint = pt1000Points[pointIndex];
    } else {
        config.calibrationPoint = pt100Points[pointIndex];
    }

    // 通知视图更新相关列
    QModelIndex channelIndex = index(row, 2);
    QModelIndex sourceChannelIndex = index(row, 3);
    QModelIndex calibrationIndex = index(row, 5);

    emit dataChanged(channelIndex, sourceChannelIndex);
    emit dataChanged(calibrationIndex, calibrationIndex);
}

// SensorTypeDelegate 实现

// 传感器类型委托构造函数
SensorTypeDelegate::SensorTypeDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
    m_sensorTypes << "PT100" << "PT1000";
}
// 创建自定义编辑器（下拉组合框）
QWidget *SensorTypeDelegate::createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                                         const QModelIndex &index) const
{
    Q_UNUSED(option)
    Q_UNUSED(index)
    // 创建组合框编辑器
    QComboBox *editor = new QComboBox(parent);
    editor->addItems(m_sensorTypes);    // 添加传感器类型选项
    editor->setFrame(false);            // 无边框样式

    // 设置焦点策略，确保能够正确接收焦点
    editor->setFocusPolicy(Qt::StrongFocus);

    // 连接多个信号确保数据能正确提交
    connect(editor, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &SensorTypeDelegate::onCurrentIndexChanged);

    connect(editor, &QComboBox::currentTextChanged,
            this, &SensorTypeDelegate::onCurrentTextChanged);

    return editor;
}
// 将模型数据设置到编辑器中
void SensorTypeDelegate::setEditorData(QWidget *editor, const QModelIndex &index) const
{
    QComboBox *comboBox = qobject_cast<QComboBox*>(editor);
    if (!comboBox) return;
    // 获取当前单元格的数据
    QString currentText = index.model()->data(index, Qt::EditRole).toString();
    int currentIndex = comboBox->findText(currentText);

    if (currentIndex >= 0) {
        comboBox->setCurrentIndex(currentIndex);    // 设置为当前值
    } else {
        comboBox->setCurrentIndex(0); // 默认选择第一项
    }
}
// 将编辑器数据保存到模型中
void SensorTypeDelegate::setModelData(QWidget *editor, QAbstractItemModel *model,
                                     const QModelIndex &index) const
{
    QComboBox *comboBox = qobject_cast<QComboBox*>(editor);
    if (!comboBox) return;
    // 获取组合框当前选中的文本并保存到模型
    QString currentText = comboBox->currentText();
    model->setData(index, currentText, Qt::EditRole);
}
// 更新编辑器的几何形状和位置
void SensorTypeDelegate::updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option,
                                             const QModelIndex &index) const
{
    Q_UNUSED(index)
    // 设置编辑器的几何位置与表格单元格一致
    editor->setGeometry(option.rect);
}
// 下拉框文本变化时的回调函数
void SensorTypeDelegate::onCurrentTextChanged(const QString &text)
{
    Q_UNUSED(text)
    QComboBox *comboBox = qobject_cast<QComboBox*>(sender());
    if (comboBox) {
        // 立即提交编辑器数据
        emit commitData(comboBox);
    }
}
// 下拉框索引变化时的回调函数
void SensorTypeDelegate::onCurrentIndexChanged(int index)
{
    Q_UNUSED(index)
    QComboBox *comboBox = qobject_cast<QComboBox*>(sender());
    if (comboBox) {
        // 立即提交编辑器数据并关闭编辑器
        emit commitData(comboBox);
        emit closeEditor(comboBox);
    }
}

// ====================
// XmlManager 实现
// ====================

xmlManager::xmlManager(QWidget *parent)
    : QObject(parent)
    , m_parentWidget(parent)
    , m_tableView(nullptr)
    , m_futureWatcher(nullptr)
    , m_progressDialog(nullptr)
    , m_contextMenu(nullptr)
    , m_insertAction(nullptr)
    , m_deleteAction(nullptr)
{
    // 创建表格模型
    m_tableModel = new xmlTableModel(this);

    // 初始化FutureWatcher
    m_futureWatcher = new QFutureWatcher<QList<rtdXml>>(this);
    connect(m_futureWatcher, &QFutureWatcher<QList<rtdXml>>::finished,
            this, &xmlManager::onParseFinished);
}

xmlManager::~xmlManager()
{
    // 等待异步操作完成
    if (m_futureWatcher && m_futureWatcher->isRunning()) {
        m_futureWatcher->cancel();
        m_futureWatcher->waitForFinished();
    }

    // 清理进度对话框
    if (m_progressDialog) {
        delete m_progressDialog;
        m_progressDialog = nullptr;
    }

    // 清理右键菜单
    if (m_contextMenu) {
        delete m_contextMenu;
        m_contextMenu = nullptr;
    }
}

void xmlManager::openXmlFile()
{
    // 检查是否正在处理
    if (isProcessing()) {
        showMessage("正在解析文件，请稍候...");
        return;
    }

    // 打开文件对话框
    QString fileName = QFileDialog::getOpenFileName(
        m_parentWidget,
        tr("选择XML配置文件"),
        QDir::currentPath(),
        tr("XML文件(*.xml);;所有文件(*.*)"));

    if (fileName.isEmpty()) {
        emit fileOperationFinished("警告: 未选择文件!");
        return;
    }
    // 保存当前文件名
    m_currentFileName = fileName;
    emit parseProgress(QString("开始加载配置文件: %1").arg(fileName));

    // 禁用表格视图，防止用户操作
    enableTableView(false);

    // 设置进度对话框
    setupProgressDialog();
    m_progressDialog->show();

    // 使用QtConcurrent异步解析
    QFuture<QList<rtdXml>> future = QtConcurrent::run(parseXmlFileStatic, fileName);
    m_futureWatcher->setFuture(future);
}
// 保存当前配置到XML文件
void xmlManager::saveXmlFile()
{
    // 检查是否有数据可保存
    QList<rtdXml> configs = m_tableModel->getRtdConfigs();
    if (configs.isEmpty()) {
        emit fileOperationFinished("警告: 没有数据可保存!");
        return;
    }

    QString saveFileName;

    // 如果已经打开过文件，询问是否保存到原文件
    if (!m_currentFileName.isEmpty()) {
        int ret = QMessageBox::question(m_parentWidget, "保存配置",
                                      QString("是否保存到原文件？\n%1").arg(m_currentFileName),
                                      QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
        if (ret == QMessageBox::Cancel) {
            return;
        } else if (ret == QMessageBox::Yes) {
            saveFileName = m_currentFileName;
        }
    }

    // 如果没有原文件或选择保存到新文件
    if (saveFileName.isEmpty()) {
        saveFileName = QFileDialog::getSaveFileName(
            m_parentWidget,
            tr("保存XML配置文件"),
            QDir::currentPath() + "/rtdConfig.xml",
            tr("XML文件(*.xml);;所有文件(*.*)"));

        if (saveFileName.isEmpty()) {
            emit fileOperationFinished("警告: 未选择保存文件!");
            return;
        }
    }

    // 保存文件
    emit parseProgress(QString("开始保存配置文件: %1").arg(saveFileName));

    if (saveXmlFileStatic(saveFileName, configs)) {
        emit fileOperationFinished("成功: 配置文件保存完成!");
        m_currentFileName = saveFileName;
    } else {
        emit fileOperationFinished("错误: 配置文件保存失败!");
    }
}
// 插入新的配置行
void xmlManager::insertNewRow()
{
    if (!m_tableView) return;

    // 检查当前是否有选中行
    QModelIndexList selectedRows = m_tableView->selectionModel()->selectedRows();
    int insertRow = m_tableModel->rowCount(); // 默认在末尾插入

    if (!selectedRows.isEmpty()) {
        // 在选中行的下一行插入
        insertRow = selectedRows.first().row() + 1;
        m_tableModel->insertRowAt(insertRow);
    } else {
        // 在末尾插入
        m_tableModel->insertNewRow();
    }

    // 滚动到新行并选中
    QModelIndex newRowModelIndex = m_tableModel->index(insertRow, 0);
    m_tableView->scrollTo(newRowModelIndex, QAbstractItemView::EnsureVisible);
    m_tableView->selectRow(insertRow);

//    // 自动进入编辑模式
//    m_tableView->edit(newRowModelIndex);
    // 移除自动进入编辑模式的代码，让用户手动双击进入编辑
    // 这样就不会出现自动清除数据的问题

    emit fileOperationFinished(QString("添加了新的RTD配置，ID: %1")
                               .arg(m_tableModel->data(newRowModelIndex).toString()));
}
// 删除选中的配置行
void xmlManager::deleteSelectedRow()
{
    if (!m_tableView) return;
    // 获取选中的行
    QModelIndexList selectedRows = m_tableView->selectionModel()->selectedRows();
    if (selectedRows.isEmpty()) {
        emit fileOperationFinished("警告: 请先选择要删除的行!");
        return;
    }

    int rowToDelete = selectedRows.first().row();
    QString id = m_tableModel->data(m_tableModel->index(rowToDelete, 0)).toString();

    // 确认删除
    int ret = QMessageBox::question(m_parentWidget, "确认删除",
                                   QString("确定要删除ID为 '%1' 的配置吗？").arg(id),
                                   QMessageBox::Yes | QMessageBox::No);

    if (ret == QMessageBox::Yes) {
        m_tableModel->removeRowAt(rowToDelete);
        emit fileOperationFinished(QString("已删除配置: %1").arg(id));

        // 如果还有行，选中附近的行
        if (m_tableModel->rowCount() > 0) {
            int newSelectedRow = qMin(rowToDelete, m_tableModel->rowCount() - 1);
            m_tableView->selectRow(newSelectedRow);
        }
    }
}
// 为表格视图设置右键菜单
void xmlManager::setupContextMenu(QTableView *tableView)
{
    m_tableView = tableView;

    // 创建右键菜单
    m_contextMenu = new QMenu(m_parentWidget);

    // 创建动作
    m_insertAction = new QAction("添加新配置", this);
    m_deleteAction = new QAction("删除选中行", this);

    // 添加到菜单
    m_contextMenu->addAction(m_insertAction);
    m_contextMenu->addSeparator();
    m_contextMenu->addAction(m_deleteAction);

    // 连接信号槽
    connect(m_insertAction, &QAction::triggered, this, &xmlManager::insertNewRow);
    connect(m_deleteAction, &QAction::triggered, this, &xmlManager::deleteSelectedRow);

    // 设置右键菜单
    tableView->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tableView, &QTableView::customContextMenuRequested,
            this, &xmlManager::showContextMenu);
}
// 检查是否正在进行文件处理
bool xmlManager::isProcessing() const
{
    return m_futureWatcher && m_futureWatcher->isRunning();
}
// 异步解析完成处理
void xmlManager::onParseFinished()
{
    // 隐藏进度对话框并启用表格视图
    m_progressDialog->hide();
    enableTableView(true);

    try {
        QList<rtdXml> configs = m_futureWatcher->result();

        if (configs.isEmpty()) {
            emit fileOperationFinished("提示: 未读取到有效数据或文件格式不正确!");
            m_tableModel->clearData();
        } else {
            m_tableModel->setRtdConfigs(configs);
            emit fileOperationFinished(QString("成功: 读取到 %1 条配置记录!").arg(configs.size()));
        }
    } catch (const std::exception &e) {
        emit fileOperationFinished(QString("解析出错: %1").arg(e.what()));
        m_tableModel->clearData();
    }
}
// 显示右键菜单
void xmlManager::showContextMenu(const QPoint &pos)
{
    if (!m_tableView || !m_contextMenu) return;
    // 根据当前选择状态启用/禁用删除按钮
    bool hasSelection = m_tableView->selectionModel()->hasSelection();
    m_deleteAction->setEnabled(hasSelection && m_tableModel->rowCount() > 0);
    // 在指定位置显示菜单
    m_contextMenu->exec(m_tableView->mapToGlobal(pos));
}

// 静态方法：解析XML文件内容
QList<rtdXml> xmlManager::parseXmlFileStatic(const QString &filePath)
{
    QList<rtdXml> configs;
    QFile file(filePath);
    // 尝试打开文件
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return configs;
    }
    // 创建XML流读取器
    QXmlStreamReader xml(&file);
    rtdXml currentRtd;
    // 逐个解析XML元素
    while (!xml.atEnd() && !xml.hasError()) {
        QXmlStreamReader::TokenType token = xml.readNext();

        if (token == QXmlStreamReader::StartDocument) {
            continue;
        }

        if (token == QXmlStreamReader::StartElement) {
            // 开始解析新的配置项
            if (xml.name() == "rtd" || xml.name() == "config") {
                currentRtd = rtdXml();
            }
            // 解析各个字段，支持多种标签名格式
            else if (xml.name() == "id") {
                currentRtd.id = xml.readElementText();
            }
            else if (xml.name() == "slotNum" || xml.name() == "slot") {
                currentRtd.slotNum = xml.readElementText();
            }
            else if (xml.name() == "channelNum" || xml.name() == "channel") {
                currentRtd.channelNum = xml.readElementText();
            }
            else if (xml.name() == "sourceChannelNum" || xml.name() == "sourceChannel") {
                currentRtd.sourceChannelNum = xml.readElementText();
            }
            else if (xml.name() == "rtdType" || xml.name() == "type") {
                currentRtd.rtdType = xml.readElementText();
            }
            else if (xml.name() == "calibrationPoint" || xml.name() == "point") {
                currentRtd.calibrationPoint = xml.readElementText();
            }
            else if (xml.name() == "cycleNum" || xml.name() == "cycle") {
                currentRtd.cycleNum = xml.readElementText();
            }
        }

        if (token == QXmlStreamReader::EndElement) {
            // 完成一个配置项的解析，添加到列表
            if (xml.name() == "config" || xml.name() == "rtd") {
                configs.append(currentRtd);
            }
        }
    }
    // 检查XML解析错误
    if (xml.hasError()) {
        qDebug() << "XML解析错误:" << xml.errorString();
        configs.clear();
    }

    file.close();
    return configs;
}
// 静态方法：保存配置数据到XML文件
bool xmlManager::saveXmlFileStatic(const QString &filePath, const QList<rtdXml> &configs)
{
    QFile file(filePath);
    // 尝试打开文件进行写入
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    // 创建XML流写入器
    QXmlStreamWriter xml(&file);
    xml.setAutoFormatting(true);        // 自动格式化
    xml.setAutoFormattingIndent(4);     // 缩进4个空格
    // 写入XML文档声明
    xml.writeStartDocument("1.0", true);
    xml.writeStartElement("rtdCalibration");
    // 写入每个配置项
    for (const rtdXml &config : configs) {
        xml.writeStartElement("rtd");
        xml.writeTextElement("id", config.id);
        xml.writeTextElement("slotNum", config.slotNum);
        xml.writeTextElement("channelNum", config.channelNum);
        xml.writeTextElement("sourceChannelNum", config.sourceChannelNum);
        xml.writeTextElement("rtdType", config.rtdType);
        xml.writeTextElement("calibrationPoint", config.calibrationPoint);
        xml.writeTextElement("cycleNum", config.cycleNum);
        xml.writeEndElement();
    }
    // 结束文档
    xml.writeEndElement();
    xml.writeEndDocument();
    file.close();
    // 检查写入是否成功
    return !xml.hasError();
}
// 设置进度对话框
void xmlManager::setupProgressDialog()
{
    if (!m_progressDialog) {
        m_progressDialog = new QProgressDialog("正在解析XML文件...", "取消", 0, 0, m_parentWidget);
        m_progressDialog->setWindowModality(Qt::WindowModal);
        m_progressDialog->setAutoReset(false);
        m_progressDialog->setAutoClose(false);
    }
}
// 显示信息提示消息
void xmlManager::showMessage(const QString &message)
{
    QMessageBox::information(m_parentWidget, "提示", message);
}
// 启用/禁用表格视图控件
void xmlManager::enableTableView(bool enabled)
{
    if (m_tableView) {
        m_tableView->setEnabled(enabled);
    }
}
