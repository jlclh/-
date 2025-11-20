#ifndef HITRTDDRIVER_H
#define HITRTDDRIVER_H

#include <QObject>
#include <sys/mman.h>
#include <QFile>
#include <QDir>
#include <QThread>
#include <QTextStream>
#include <QIODevice>
#include <fcntl.h>
#include <malloc.h>
#include <unistd.h>
#include <QVector>
#include <QElapsedTimer>

enum ParameterRTD{
    PGA8 =0x0b,
    PGA16 =0x0c,
    PGA32 =0x0d,
    INPUTSELECT =0x12,
    SAMPRATING =0x7c,
    REF2_5V =0x02,
    REF2V =0x06,
    CUR100uA =0x03,
    CUR500uA =0x05,
    CURSRC =0x50,
    GPIOINIT =0x0f,
};

//选通位
enum class AdcMux:unsigned{
    KeepLastChanMode=0x00,//保持上次通道模式
    ConfigChan0=0x01,//通道0使能
    ConfigChan1=0x02,//通道1使能
    ConfigChan2=0x03,//通道2使能
    ConfigChan3=0x04,//通道3使能
    ConfigChan4=0x05,//通道4使能
    ConfigChan5=0x06,//通道5使能
    ConfigChan6=0x07,//通道6使能
    ConfigChan7=0x08,//通道7使能
    ConfigChan8=0x09,//通道8使能
    ConfigChan9=0x0a,//通道9 使能
    ConfigChan10=0x0b,//通道10使能
    ConfigChan11=0x0c,//通道11使能
    ConfigChan12=0x0d,//通道12使能
    ConfigChan13=0x0e,//通道13使能
    ConfigChan14=0x0f,//通道14使能
    ConfigChan15=0x10,//通道15使能
    EnALLChan=0x11,//通道全部使能

};

//功能位
enum class Func:unsigned{
    StopConversion=0b000,//停止转换
    RAdcReg=0b001,//读adc寄存器
    WAdcReg=0b010,//写adc寄存器
    ResetADC=0b011,//复位adc
    OpenConversion=0b100,//启动转换
    SysOffsetCalibration=0b101,//系统偏移校准
    SysGainCalibration=0b110,//系统增益校准
    SysSelfOffsetCalibration=0b111,//系统自偏移校准
};

//adc寄存器地址
enum class RegAddr:int{

    RegAddr_0=0x00,//
    InputSelectReg=0x02,//输入选择寄存器   固定值(0x12)
    GainSettingReg=0x03,//增益设置寄存器   x
    SamplingRate=0x04,//adc内部采样率设置 固定值(0x7c)
    RefVol=0x05,//参考电压设置 REF0:0x02(Pt100) REF1:0x06(Pt1000)
    CurSrcValue=0x06,//电流源值设置 500uA:0x05(Pt100) 100uA,//0x03(Pt1000)
    CurSrcChann=0x07,//电流源通道选择 固定值(0x50)
    Sensor=0x10,//固定值 REF25:0x01(Pt100) REF20:0x00(Pt1000)
    ADCGPIO=0x11,//固定值 0x0f

};
//PCIE_Lite 写寄存器地址
enum class WAddr:int{
    WBoard=0x0c,// 写bankahao
    WAdcCoefficient8=0x10,// 写增益8时的校准系数
    WAdcCoefficient16= 0x14,// 写增益16时的校准系数
    WAdcChannel0=0x18,// 写tongdao1
    WAdcChannel1=0x1c,
    WAdcChannel2=0x20,
    WAdcChannel3=0x24,
    WAdcChannel4=0x28,
    WAdcChannel5=0x2c,
    WAdcChannel6=0x30,
    WAdcChannel7=0x34,
    WAdcChannel8=0x38,
    WAdcChannel9=0x3c,
    WAdcChannel10=0x40,
    WAdcChannel11=0x44,
    WAdcChannel12=0x48,
    WAdcChannel13=0x4c,
    WAdcChannel14=0x50,
    WAdcChannel15=0x54,
    WAllowWEEPROM = 0x58,
    WAllowREEPROM=0x5c,// 允许读eeprom信号
    WAllowConfigADCSiganl=0x60,// 允许配置adc信号
    WDMAChan=0x64,// DMA回传数据通道选择
    WReset=0x68,//复位,
    WAdcAlphaCoefficient=0x6c

};
//PCIE_Lite 读寄存器地址
enum class RAddr:int{
    RBoardLogicNum0 = 0x00,//逻辑版本号
    RBoardLogicNum1 = 0x04,//逻辑生成时间
    RTemp=0x08,// 读温度
    RDataAmt=0x0c,// 通道的数据量
    RBoard=0x4c,// dubankahao
    RAdcCoefficient8=0x50,// 读增益8时的校准系数
    RAdcCoefficient16=0x54,// 读增益16时的校准系数
    RAdcConfig=0x58,// 读adc配置信息
    RAdcAlphaCoefficient = 0x5c


};

#define CARD_RTD_CHANNEL_AMOUNT 16
typedef struct{
    bool rxEnable[CARD_RTD_CHANNEL_AMOUNT];             //通道采集使能
    quint32 movingAverage[CARD_RTD_CHANNEL_AMOUNT];     //滤波选择 1/2/4/...128
    quint32 rtdType[CARD_RTD_CHANNEL_AMOUNT];           //传感器类型 0-Pt100 1-Pt1000
    qint32 minTemperature[CARD_RTD_CHANNEL_AMOUNT];     //温度采集下限获取不到 -100~300摄氏度
    qint32 maxTemperature[CARD_RTD_CHANNEL_AMOUNT];     //温度采集上限获取不到 -100~300摄氏度
    quint32 alphaCoefficient[CARD_RTD_CHANNEL_AMOUNT];  //热电阻alpha温度系数 0:0.3850 1:0.3851
    quint32 sampleRate[CARD_RTD_CHANNEL_AMOUNT];        //采样率 1/2/4...1024
    int calibrationEnable[CARD_RTD_CHANNEL_AMOUNT];
    float coefficientK[CARD_RTD_CHANNEL_AMOUNT];   //校准系数
    float coefficientB[CARD_RTD_CHANNEL_AMOUNT];   //校准系数
}HIT_RTD_CHANNEL;

typedef struct{
}HIT_RTD_CALIBRATION;

class HitRtdDriver : public QObject
{
    Q_OBJECT
    friend class ThreadWorker;
public:
    explicit HitRtdDriver(QObject *parent = nullptr);
    bool openCard(unsigned indexOfTheSameType, char *cardTypeName);
    void resetCard();
    void getConfigFromPC(HIT_RTD_CHANNEL*  configFromPC);
    bool configEEPROM();
    bool loadEEPROMtoCard();
    bool getConfigFromCard(HIT_RTD_CHANNEL*  configInCard);
    int checkConfig();
    int receiveData(char *buffer, unsigned frameAmount);

    double receiveTemperature();
    uint getLogicVersion();
    uint getLogicTime();
    uint getSN();
    void setSN(uint SN);
    void setPt100Cofficient(float *);//pt100校准系数 ，十六个通道都要写，每个通道两个（一个k，一个b）y=kx+b
    void setPt1000Cofficient(float *);//pt1000校准系数 ，十六个通道都要写，每个通道两个（一个k，一个b）y=kx+b
    void getPt100Cofficient(float *);
    void getPt1000Cofficient(float *);
    //    void switchChannel(int channel);
    double ResitorToTemp(double R, unsigned int alpha, double R0);
    static void linear_regression(double *x, double *y, unsigned n, double *slope, double *intercept);
public:
    double alphaA[3] = {3.9083e-3, 3.9083e-3, 3.9827e-3};       //Alpha = 3850(000) 3851(001) 392(010)
    double alphaB[3] = {-5.775e-7, -5.775e-7, -5.875e-7};
    double alphaC[3] = {-4.183e-12, -4.183e-12, -4.171e-12};
private:
    unsigned mC2HFd;
    unsigned mRegFd;
    unsigned char *mRegBaseAd=nullptr;
    bool mConfigured=false;
    bool mGetConfigured=false;
    HIT_RTD_CHANNEL *mConfigFromPC;
    HIT_RTD_CHANNEL *mConfigInCard;
    unsigned mCurChannel;
private:
    bool chanelConfig(AdcMux adcMux, unsigned sampleRate, unsigned rtdTypeIndex, unsigned movAvgIndex, WAddr addr);
    void writeReg(WAddr reg,unsigned data);
    void readReg(RAddr reg,unsigned int *data);
    void fwriteReg(WAddr reg, float data);
    void freadReg(RAddr reg, float *data);
    unsigned setBits(unsigned num,unsigned start,unsigned end,unsigned n);
    unsigned getBits(unsigned num,unsigned start,unsigned end);
    unsigned setInstructionData(bool enWord, Func function, RegAddr regAddr,unsigned data);
    unsigned setInstruction(bool enChannel, bool enSamp ,bool enMovAvg , bool enWord,AdcMux adcMux,Func function,RegAddr regAddr,unsigned data);
//    void getPt100Cofficient(float *);
    float mPGA8Cofficient[16*2]={0};
//    void getPt1000Cofficient(float *);
    float mPGA16Cofficient[16*2]={0};
    void setEnSample(AdcMux adcMux, unsigned sampleRate, WAddr addr);
    void setEnMovAvg(AdcMux adcMux, unsigned workSet ,WAddr addr);
    //增益设置寄存器
    void setGain(AdcMux adcMux, unsigned gain, WAddr addr);
    //    x:1000  放大倍数为1
    //    x:1001  放大倍数为2
    //    x:1010  放大倍数为4
    //    x:1011  放大倍数为8
    //    x:1100  放大倍数为16
    //    x:1101  放大倍数为32
    //    x:1110  放大倍数为64
    //    x:1111  放大倍数为128
    //：采样率设置 固定值(0x5e)
    void setSamplingRate(void);
    //参考电压设置 REF0:0x02(Pt100) REF1:0x06(Pt1000)
    void setRefVol(AdcMux adcMux, unsigned ref, WAddr addr);
    //电流源值设置 500uA：0x05Pt100) 100uA：0x03(Pt1000)
    void setCurSrcValue(AdcMux adcMux, unsigned curSrcValue, WAddr addr);
    //Switch REF25:0x01(Pt100) REF20:0x00(Pt1000)
    void setSwitch(AdcMux adcMux,unsigned sensor,  WAddr addr);
    //输入选择寄存器   固定值(0x12)
    void selectInput(void);
    //电流源通道选择 固定值(0x50)
    void setCurSrcChan(void);
    //ADCGPIO 0x0f
    void setADCGPIO(void);
    //允许配置adc信号
    void EnConfigADC(bool en);
    //允许缓存写入到EEPROM的脉冲信号
    void EnWEEPROM(bool en);
    //允许du EEPROM的脉冲信号
    void EnREEPROM(bool en);
    //启动adc转换
    void StartConvert(void);
    //设置通道接收使能
    void setEnChannel(bool active[]);//通道使能
    void readRxLength(unsigned *ddrDataCount);
    double ft(double temp_t, double A, double B, double C, double R0, double R);
    double DerivativeFt(double temp_t, double A, double B, double C, double R0);

};

#endif // HITRTDDRIVER_H
