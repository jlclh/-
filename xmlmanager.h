#ifndef XMLMANAGER_H
#define XMLMANAGER_H

#include <QObject>
#include <QAbstractTableModel>
#include <QTableView>
#include <QMenu>
#include <QAction>
#include <QMessageBox>
#include <QFileDialog>
#include <QDir>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QFile>
#include <QIODevice>
#include <QtConcurrent>
#include <QFuture>
#include <QFutureWatcher>
#include <QProgressDialog>
#include <QStyledItemDelegate>
#include <QComboBox>

// RTD校准配置数据结构体，存储单个校准任务的所有参数
struct rtdXml {
    QString id;                   // 唯一标识符，用于区分不同的校准配置
    QString slotNum;              // 槽位号
    QString channelNum;           // 通道号（1-16）
    QString sourceChannelNum;     // 源通道号，多路开关的通道选择
    QString rtdType;              // 传感器类型（PT100或PT1000）
    QString calibrationPoint;     // 校准点电阻值（欧姆）
    QString cycleNum;             // 每个校准点的采样次数
};

// 传感器类型下拉选择框委托类，为表格中的传感器类型列提供下拉选择功能
class SensorTypeDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:

    explicit SensorTypeDelegate(QObject *parent = nullptr);

    /** QStyledItemDelegate虚函数重写 - 自定义编辑器行为 **/

    // 创建自定义编辑器（下拉组合框）
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                         const QModelIndex &index) const override;

    // 将模型数据设置到编辑器中
    void setEditorData(QWidget *editor, const QModelIndex &index) const override;

    // 将编辑器数据保存到模型中
    void setModelData(QWidget *editor, QAbstractItemModel *model,
                     const QModelIndex &index) const override;

    // 更新编辑器的几何形状和位置
    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option,
                             const QModelIndex &index) const override;

private slots:
    // 下拉框文本变化时的回调函数，text新选择的文本
    void onCurrentTextChanged(const QString &text);

    // 下拉框索引变化时的回调函数，index新选择的索引
    void onCurrentIndexChanged(int index);

private:
    QStringList m_sensorTypes;    // 可选的传感器类型列表（PT100, PT1000）
};

// XML表格模型类，管理校准配置数据的显示和编辑
class xmlTableModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    explicit xmlTableModel(QObject *parent = nullptr);

    /** QAbstractTableModel必须重写的核心方法 **/

    // 返回表格行数
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;

    // 返回表格列数（固定7列）
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;

    // 获取指定位置的数据
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    // 获取表头数据（列标题）
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    /** 支持编辑功能的方法 **/

    // 返回指定位置的项标志（是否可编辑、可选择等）
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    // 设置指定位置的数据
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;

    /** 数据管理方法 **/

    // 设置完整的配置数据列表
    void setRtdConfigs(const QList<rtdXml> &configs);

    // 清空所有数据
    void clearData();

    // 获取当前所有配置数据
    QList<rtdXml> getRtdConfigs() const;

    /** 行操作方法 **/

    // 在表格末尾插入新行
    void insertNewRow();

    // 在指定位置插入新行
    void insertRowAt(int row);

    // 删除指定位置的行
    void removeRowAt(int row);

private:
    QList<rtdXml> m_rtdConfigs;      // 存储所有校准配置数据
    QStringList m_headers;           // 表格列标题列表

    /** 辅助方法 **/

    // 创建默认的RTD配置，包含智能分配的参数
    rtdXml createDefaultRtdConfig() const;

    // 当传感器类型改变时，自动更新相关配置（通道号、校准点等）
    void updateConfigOnTypeChange(int row);
};

// XML配置文件管理器类，负责文件的读写和用户界面交互
class xmlManager : public QObject
{
    Q_OBJECT

public:

    explicit xmlManager(QWidget *parent = nullptr);
    ~xmlManager();

    // 获取表格数据模型的指针
    xmlTableModel* getTableModel() { return m_tableModel; }

    /** 文件操作方法 **/

    // 打开XML配置文件（显示文件选择对话框）
    void openXmlFile();

    // 保存当前配置到XML文件
    void saveXmlFile();

    /** 表格数据操作方法 **/

    // 插入新的配置行
    void insertNewRow();

    // 删除选中的配置行
    void deleteSelectedRow();

    /** 用户界面管理方法 **/

    // 为表格视图设置右键菜单
    void setupContextMenu(QTableView *tableView);

    /** 状态查询方法 **/

    // 检查是否正在进行文件处理操作
    bool isProcessing() const;

    // 获取当前打开的文件名
    QString getCurrentFileName() const { return m_currentFileName; }

signals:
    // 文件操作完成信号
    void fileOperationFinished(const QString &message);

    // 文件解析进度信号
    void parseProgress(const QString &message);

private slots:
    // 异步解析完成时的回调函数
    void onParseFinished();

    // 显示右键菜单时的回调函数
    void showContextMenu(const QPoint &pos);

private:
    // 用户界面组件
    QWidget *m_parentWidget;              // 父窗口指针
    xmlTableModel *m_tableModel;          // 表格数据模型
    QTableView *m_tableView;              // 表格视图控件
    QString m_currentFileName;            // 当前打开的文件名

    // 异步处理组件
    QFutureWatcher<QList<rtdXml>> *m_futureWatcher;  // 异步操作监控器
    QProgressDialog *m_progressDialog;               // 进度显示对话框

    // 右键菜单组件
    QMenu *m_contextMenu;                 // 右键菜单
    QAction *m_insertAction;              // 插入行动作
    QAction *m_deleteAction;              // 删除行动作

    /** 静态方法（供QtConcurrent异步执行使用） **/

    // 静态方法：解析XML文件内容
    static QList<rtdXml> parseXmlFileStatic(const QString &filePath);

    // 静态方法：保存配置数据到XML文件
    static bool saveXmlFileStatic(const QString &filePath, const QList<rtdXml> &configs);

    /** 辅助方法 **/

    // 设置进度对话框
    void setupProgressDialog();

    // 显示信息提示消息
    void showMessage(const QString &message);

    // 启用/禁用表格视图控件
    void enableTableView(bool enabled);
};
#endif // XMLMANAGER_H
