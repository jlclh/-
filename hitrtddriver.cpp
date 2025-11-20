#include "hitrtddriver.h"

HitRtdDriver::HitRtdDriver(QObject *parent)
    : QObject{parent}
{
    mConfigInCard = new HIT_RTD_CHANNEL;
}

bool HitRtdDriver::openCard(unsigned int indexOfTheSameType, char *cardTypeName)
{
    char driverName[100] = {0};
    char driverNameUser[100] = {0};
    char driverNameC2H[100] = {0};
    strcat(driverName, cardTypeName);
    sprintf(driverNameUser, "/dev/%s_%d_user", driverName, indexOfTheSameType);
    sprintf(driverNameC2H, "/dev/%s_%d_c2h_0", driverName, indexOfTheSameType);
    mRegFd = open(driverNameUser,  O_RDWR | O_SYNC);
    mRegBaseAd =(unsigned char*)mmap(NULL, 0x100000, (PROT_READ | PROT_WRITE), MAP_SHARED, mRegFd ,  0) ;

    mC2HFd=open(driverNameC2H, O_RDWR | O_TRUNC);
    if( mRegFd < 0||mC2HFd<0)
    {
        qDebug("%s\n", "card open faild!");
        return false;
    }
    return true;
}



void HitRtdDriver::resetCard()
{
    writeReg(WAddr::WReset,0);
    usleep(1000);
    writeReg(WAddr::WReset,1);
    usleep(1000);
    writeReg(WAddr::WAllowConfigADCSiganl, 0);
    usleep(1000);
}

bool HitRtdDriver::configEEPROM()
{
    //底层都写死
    resetCard();
    selectInput();
    setSamplingRate();
    setCurSrcChan();
    setADCGPIO();
    //根据上位机配置
    AdcMux adcMux;
    unsigned int sampleRate;
    unsigned int rtdTypeIndex;
    unsigned int maxTemp;
    unsigned int movAvgIndex;
    unsigned alpha;
    //配置
    for(int i=0;i<CARD_RTD_CHANNEL_AMOUNT;i++)
    {
        adcMux=static_cast<AdcMux>(static_cast<unsigned>(AdcMux::ConfigChan0)+i);
        sampleRate=mConfigFromPC->sampleRate[i];
        rtdTypeIndex=mConfigFromPC->rtdType[i];
        maxTemp=mConfigFromPC->maxTemperature[i];
        movAvgIndex=mConfigFromPC->movingAverage[i];

        switch(i){
        case 0:chanelConfig(adcMux,sampleRate,rtdTypeIndex,movAvgIndex, WAddr::WAdcChannel0); break;
        case 1:chanelConfig(adcMux,sampleRate,rtdTypeIndex,movAvgIndex, WAddr::WAdcChannel1); break;
        case 2:chanelConfig(adcMux,sampleRate,rtdTypeIndex,movAvgIndex, WAddr::WAdcChannel2); break;
        case 3:chanelConfig(adcMux,sampleRate,rtdTypeIndex,movAvgIndex, WAddr::WAdcChannel3); break;
        case 4:chanelConfig(adcMux,sampleRate,rtdTypeIndex,movAvgIndex, WAddr::WAdcChannel4); break;
        case 5:chanelConfig(adcMux,sampleRate,rtdTypeIndex,movAvgIndex, WAddr::WAdcChannel5); break;
        case 6:chanelConfig(adcMux,sampleRate,rtdTypeIndex,movAvgIndex, WAddr::WAdcChannel6); break;
        case 7:chanelConfig(adcMux,sampleRate,rtdTypeIndex,movAvgIndex, WAddr::WAdcChannel7); break;
        case 8:chanelConfig(adcMux,sampleRate,rtdTypeIndex,movAvgIndex, WAddr::WAdcChannel8); break;
        case 9:chanelConfig(adcMux,sampleRate,rtdTypeIndex,movAvgIndex, WAddr::WAdcChannel9); break;
        case 10:chanelConfig(adcMux,sampleRate,rtdTypeIndex,movAvgIndex, WAddr::WAdcChannel10); break;
        case 11:chanelConfig(adcMux,sampleRate,rtdTypeIndex,movAvgIndex, WAddr::WAdcChannel11); break;
        case 12:chanelConfig(adcMux,sampleRate,rtdTypeIndex,movAvgIndex, WAddr::WAdcChannel12); break;
        case 13:chanelConfig(adcMux,sampleRate,rtdTypeIndex,movAvgIndex, WAddr::WAdcChannel13); break;
        case 14:chanelConfig(adcMux,sampleRate,rtdTypeIndex,movAvgIndex, WAddr::WAdcChannel14); break;
        case 15:chanelConfig(adcMux,sampleRate,rtdTypeIndex,movAvgIndex, WAddr::WAdcChannel15); break;
        }
        alpha=mConfigFromPC->alphaCoefficient[i];
        writeReg(WAddr::WAdcAlphaCoefficient,alpha);
        //*********************************************// 补0xffffffff
    }
    setEnChannel(mConfigFromPC->rxEnable);
    //写死
    StartConvert();
    EnWEEPROM(true);
    return true;
}

bool HitRtdDriver::loadEEPROMtoCard()
{
    EnConfigADC(true);
    EnREEPROM(true);
    return true;
}

bool HitRtdDriver::getConfigFromCard(HIT_RTD_CHANNEL *configInCard)
{
    EnConfigADC(false);
    EnREEPROM(true);
    unsigned count=128;
    unsigned adc1_data=0;
    unsigned pre_data=-1;

    bool error = true;
    unsigned int  FunctionEn;
    unsigned int AdcMux;
    unsigned int data;
    unsigned countPt100[CARD_RTD_CHANNEL_AMOUNT]={0};
    unsigned countPt1000[CARD_RTD_CHANNEL_AMOUNT]={0};
    while(count--)
    {
        usleep(1000);
        readReg(RAddr::RAdcConfig,&adc1_data);

        if(pre_data==adc1_data)
        {
            qDebug("FINISH\n");
            break;
        }
        pre_data=adc1_data;
        FunctionEn = (pre_data & 0x01e00000) >> 21;
        AdcMux = (pre_data & 0x001f0000) >> 16;
        data = pre_data & 0x0000ffff ;


        if (FunctionEn == 0b1000)
        {
            for(int i=0;i<CARD_RTD_CHANNEL_AMOUNT;i++)
            {
                configInCard->rxEnable[i] = getBits(data,i,i);
            }
        }
        else if (FunctionEn == 0b0100)
        {
            configInCard->sampleRate[AdcMux - 1] = 1024 / data;
        }
        else if (FunctionEn == 0b0010)
        {
            configInCard->movingAverage[AdcMux - 1] = data;
        }
        else if (FunctionEn == 0b0001)//解析eeprom的配置信息(ADC部分)
            // 测量pt100 需要配置 1、放大倍数(0x430c 0x430d) 2、参考电压选择(0x4502和0x5001) 3、电流源大小(0x4605)
            // 测量pt1000 需要配置 1、放大倍数(0x430b) 2、参考电压选择(0x4506和0x5000) 3、电流源大小(0x4603)
            // 解析时，所有指令都正确才代表配置正确，所以对每一条指令正确时，rtdtype+=1，当rtdtype=4，代表pt1000；rtdtype=0 代表pt100；其他时，配置出错。
        {
            switch (data)
            {
            case 0x4212 :
                break;
            case 0x447c:
                break;
            case 0x4750:
                break;
            case 0x510f:
                break;
                //电压放大倍数 0x430c/d pt100 b pt1000
            case 0x430c :
                countPt100[AdcMux - 1]++;
                break;
            case 0x430b :
                countPt1000[AdcMux - 1]++;
                break;
//            case 0x430d :
//                countPt100[AdcMux - 1]++;
//                break;
                //
            case 0x4502 :
                countPt100[AdcMux - 1]++;
                break;
            case 0x4506 :
                countPt1000[AdcMux - 1]++;
                break;
            case 0x4605 :
                countPt100[AdcMux - 1]++;
                break;
            case 0x4603 :
                countPt1000[AdcMux - 1]++;
                break;
            case 0x5001 :
                countPt100[AdcMux - 1]++;
                break;
            case 0x5000 :
                countPt1000[AdcMux - 1]++;
                break;
            default:
                error = -1;
                break;
            }
        }
        qDebug("reg : %x\n", adc1_data);
    }

    for(int i=0;i<CARD_RTD_CHANNEL_AMOUNT;i++)
    {
        readReg(RAddr::RAdcAlphaCoefficient,&configInCard->alphaCoefficient[i]);
        qDebug("ALPHA : %x\n", configInCard->alphaCoefficient[i]);
    }
    for (unsigned i = 0; i < CARD_RTD_CHANNEL_AMOUNT; i++)
    {
        if ( countPt1000[i] == 4)
            configInCard->rtdType[i] = 1;
        else if (countPt100[i] == 4)
            configInCard-> rtdType[i] = 0;
        else
            configInCard-> rtdType[i] = -1;
    }
    mGetConfigured=true;
    return error;
}

int HitRtdDriver::checkConfig()
{
    getConfigFromCard(mConfigInCard);
    for(unsigned ch=0;ch<CARD_RTD_CHANNEL_AMOUNT;ch++)
    {
        if(mConfigInCard->rxEnable[ch]!=mConfigFromPC->rxEnable[ch])
        {
            return false;
        }
        else if(mConfigInCard->sampleRate[ch]!=mConfigFromPC->sampleRate[ch])
        {
            return false;
        }

        else if(mConfigInCard->movingAverage[ch]!=mConfigFromPC->movingAverage[ch])
        {
            return false;
        }
        else if(mConfigInCard->rtdType[ch]!=mConfigFromPC->rtdType[ch])
        {
            return false;
        }
        else if(mConfigInCard->alphaCoefficient[ch]!=mConfigFromPC->alphaCoefficient[ch])
        {
            return false;
        }
        else
        {
        }
    }
    return true;
}

double HitRtdDriver::receiveTemperature()
{
    uint tempreatureValue = -1000;
    readReg(RAddr::RTemp,&tempreatureValue);
    return tempreatureValue*0.0078;
}

uint HitRtdDriver::getLogicVersion()
{
    uint version = -1;
    readReg(RAddr::RBoardLogicNum0, &version);
    return  version;
}

uint HitRtdDriver::getLogicTime()
{
    uint time = -1;
    readReg(RAddr::RBoardLogicNum1, &time);
    return time;
}

uint HitRtdDriver::getSN()
{
    uint SN = -1;
    EnConfigADC(false);
    EnREEPROM(true);
    readReg(RAddr::RBoard,&SN);
    return SN;
}

void HitRtdDriver::setSN(uint SN)
{
    writeReg(WAddr::WBoard, SN);
    EnWEEPROM(true);
}

int HitRtdDriver::receiveData(char *buffer, unsigned int frameAmount)
{
    QElapsedTimer timer;
    timer.start();
    ssize_t frameLength=16;
    int totalBytes=frameAmount*frameLength;
    int unReadBytes=totalBytes;
    ssize_t bytesRead=0;
    ssize_t oneTimeBytesRead=0;
    unsigned ddrDataCount=0;
    unsigned ddrBytesCount=0;
    int bytesFromChan=0;
    while(unReadBytes>0&&timer.elapsed()<=1000000)
    {
        readRxLength(&ddrDataCount);
        ddrBytesCount=ddrDataCount*sizeof (qint64);
        bytesFromChan=(ddrBytesCount/frameLength*frameLength<=unReadBytes) ?
                    ddrBytesCount/frameLength*frameLength : unReadBytes ;
        if(ddrBytesCount>=frameLength)
        {
            oneTimeBytesRead=read(mC2HFd,buffer+bytesRead,bytesFromChan);
            bytesRead+=oneTimeBytesRead;
            unReadBytes-=oneTimeBytesRead;
        }
    }
    return bytesRead;
}

void HitRtdDriver::setPt100Cofficient(float *PGA) //write  PT1000 k b
{
    for(int i=0;i<16*2;i++)
    {
        fwriteReg(WAddr::WAdcCoefficient8,PGA[i]);
    }
    EnWEEPROM(true);
}

void HitRtdDriver::setPt1000Cofficient(float *PGA)  // write PT100 k b
{
    for(int i=0;i<16*2;i++)
    {
        fwriteReg(WAddr::WAdcCoefficient16,PGA[i]);
    }
    EnWEEPROM(true);
}

bool HitRtdDriver::chanelConfig(AdcMux adcMux, unsigned int sampleRate, unsigned int rtdTypeIndex, unsigned int movAvgIndex, WAddr addr)
{
    /*
    1、放大倍数
    2、ADC参考电压选择设置
    3、电流源设置
    */
    int gain;
    int curSrcValue;
    int ref;
    if (rtdTypeIndex)
    {
        gain = PGA8;    //gain is 8
        curSrcValue = CUR100uA;
        ref = REF2V;
    }
    else
    {
        gain = PGA16;   // gain is 16
        curSrcValue = CUR500uA;
        ref = REF2_5V;
    }
    setGain(adcMux, gain, addr); //1
    setCurSrcValue(adcMux, curSrcValue, addr); //1
    setRefVol(adcMux, ref, addr); //2
    setEnSample(adcMux, sampleRate, addr);  //1
    setEnMovAvg(adcMux, movAvgIndex, addr); //1
}

void HitRtdDriver::writeReg(WAddr reg, unsigned int data)
{
    unsigned offset=static_cast<unsigned>(reg);
    *(volatile  unsigned  *)(mRegBaseAd+ offset) = data ; //修改该寄存器地址的value
}

void HitRtdDriver::readReg(RAddr reg, unsigned int *data)
{
    unsigned offset=static_cast<unsigned>(reg);
    unsigned read_value=0;
    read_value=*(volatile unsigned *)(mRegBaseAd+offset);
    *data=read_value;
}

void HitRtdDriver::fwriteReg(WAddr reg, float data)
{
    int offset = static_cast<int>(reg);
    *(volatile  float*)(mRegBaseAd + offset) = data; //修改该寄存器地址的value
}

void HitRtdDriver::freadReg(RAddr reg, float *data)
{
//    int offset = static_cast<int>(reg);
//    float read_value = 0;
//  read_value = *(volatile float*)(mRegBaseAd + offset);
//    *data = read_value;
  unsigned offset = static_cast<unsigned>(reg);
  unsigned read_value = 0;
  read_value = *(volatile unsigned*)(mRegBaseAd + offset);
  union{
      unsigned u;
      float f;

  }converter;
  converter.u = read_value;
  *data = converter.f;
}

unsigned int HitRtdDriver::setBits(unsigned int num, unsigned int start, unsigned int end, unsigned int n)
{
    unsigned a=1;
    // 创建一个掩码，将start到end之间的位设置为1
    unsigned  mask = ((a << (end - start + a)) - a) << start;

    // 清除num中从start到end的位
    unsigned b=~mask;
    num &= ~mask;

    // 将n左移start位，使其位于正确的位置
    n <<= start;

    // 将n中的位设置到num中
    num |= n;

    return num;
}

unsigned int HitRtdDriver::getBits(unsigned int num, unsigned int start, unsigned int end)
{
    unsigned a=1;
    if (start > end || start >= 32 || end >= 32)
    {
        return 0; // 如果输入无效，返回0或者根据需求处理
    }
    // 创建掩码，将start到end位设为1，注意掩码的构建正确方式
    unsigned  mask = ((a<< (end - start + a)) - a) << start;
    // 应用掩码
    unsigned  extractedValue = (num & mask) >> start; // 直接移位以提取出目标位段
    return extractedValue;
}

unsigned int HitRtdDriver::setInstructionData(bool enWord, Func function, RegAddr regAddr, unsigned int data)
{
    if (enWord)
    {
        data = setBits(data, 13, 15, static_cast<int>(function));
        data = setBits(data, 8, 12, static_cast<int>(regAddr));
        data = setBits(data, 0, 7, data);
    }

    return data;
}

unsigned int HitRtdDriver::setInstruction(bool enChannel, bool enSamp, bool enMovAvg, bool enWord, AdcMux adcMux, Func function, RegAddr regAddr, unsigned int data)
{
    int instruction=0;
    instruction=setBits(instruction, 25, 31, 0);
    instruction=setBits(instruction, 24, 24, enChannel);
    instruction=setBits(instruction, 23, 23, enSamp);
    instruction=setBits(instruction, 22, 22, enMovAvg);
    instruction=setBits(instruction, 21, 21, enWord );
    instruction=setBits(instruction, 16, 20,static_cast<int>(adcMux) );


    //instruction=setBits(instruction, 13, 15,static_cast<int>(function) );   //要改
    //instruction=setBits(instruction, 8, 12,static_cast<int>(regAddr) );     //改


    data = setInstructionData(enWord, function, regAddr, data);
    instruction=setBits(instruction, 0, 15,data);                            //改
    return instruction;
}
void HitRtdDriver::getPt100Cofficient(float *PGA8Cofficient)
{
    EnConfigADC(false);
    EnREEPROM(true);
    for (int i = 0; i < CARD_RTD_CHANNEL_AMOUNT*2 ; i+=2)
    {

        freadReg(RAddr::RAdcCoefficient8, &PGA8Cofficient[i]);
        freadReg(RAddr::RAdcCoefficient8, &PGA8Cofficient[i+1]);
        qDebug("PT100 k b : %f   %f\n", PGA8Cofficient[i], PGA8Cofficient[i+1]);

    }

}
void HitRtdDriver::getPt1000Cofficient(float *PGA16Cofficient)
{
    EnConfigADC(false);
    EnREEPROM(true);
    for (int i = 0; i <CARD_RTD_CHANNEL_AMOUNT*2 ; i+=2)
    {
        freadReg(RAddr::RAdcCoefficient16, PGA16Cofficient+i);
        freadReg(RAddr::RAdcCoefficient16, PGA16Cofficient+i+1);
        qDebug("PT1000 k b : %f   %f\n", PGA16Cofficient[i], PGA16Cofficient[i+1]);
    }
}





void HitRtdDriver::setEnSample(AdcMux adcMux, unsigned int sampleRate, WAddr addr)
{
    int instruction;
    int data=1024/sampleRate;
    instruction=setInstruction(0,1,0,0, adcMux,Func::WAdcReg, RegAddr::InputSelectReg, data);  //要改
    writeReg(addr,instruction);
    usleep(1000);
}


void HitRtdDriver::setGain(AdcMux adcMux, unsigned int gain, WAddr addr)
{
    int instruction;
    instruction=setInstruction(0,0,0,1, adcMux,Func::WAdcReg, RegAddr::GainSettingReg, gain);
    writeReg(addr,instruction);
    usleep(1000);
}

void HitRtdDriver::setSamplingRate()
{
    int instruction;
    instruction=setInstruction(0,0,0,1,  AdcMux::EnALLChan,Func::WAdcReg, RegAddr::SamplingRate, 0x7c);
    writeReg(WAddr::WAdcChannel15,instruction);
    usleep(1000);
}
void HitRtdDriver::setRefVol(AdcMux adcMux, unsigned int ref, WAddr addr)
{
    int instruction;
    instruction=setInstruction(0,0,0,1, adcMux,Func::WAdcReg, RegAddr::RefVol, ref);
    writeReg(addr,instruction);
    usleep(1000);
    if(ref==0x02)
    {
        setSwitch(adcMux,0x01, addr);
    }
    if(ref==0x06)
    {
        setSwitch(adcMux,0x00, addr);
    }
}

void HitRtdDriver::setCurSrcValue(AdcMux adcMux, unsigned int curSrcValue, WAddr addr)
{
    int instruction;
    instruction=setInstruction(0,0,0,1, adcMux,Func::WAdcReg, RegAddr::CurSrcValue, curSrcValue);
    writeReg(addr,instruction);
    usleep(1000);
}

void HitRtdDriver::setSwitch(AdcMux adcMux, unsigned int sensor, WAddr addr)
{
    int instruction;
    instruction=setInstruction(0,0,0,1, adcMux,Func::WAdcReg, RegAddr::Sensor, sensor);
    writeReg(addr,instruction);
    usleep(1000);
}

void HitRtdDriver::selectInput()
{
    int instruction;
    instruction=setInstruction(0,0,0,1, AdcMux::EnALLChan,Func::WAdcReg, RegAddr::InputSelectReg, 0x12);
    writeReg(WAddr::WAdcChannel15,instruction);
    usleep(1000);
}

void HitRtdDriver::setCurSrcChan()
{
    int instruction;
    instruction=setInstruction(0,0,0,1, AdcMux::EnALLChan,Func::WAdcReg, RegAddr::CurSrcChann, 0x50);
    writeReg(WAddr::WAdcChannel15,instruction);
    usleep(1000);
}

void HitRtdDriver::setADCGPIO()
{
    int instruction;
    instruction=setInstruction(0,0,0,1, AdcMux::EnALLChan,Func::WAdcReg, RegAddr::ADCGPIO, 0x0f);
    writeReg(WAddr::WAdcChannel15,instruction);
    usleep(1000);
}

void HitRtdDriver::EnConfigADC(bool en)
{
    writeReg(WAddr::WAllowConfigADCSiganl,en);
    usleep(10000);
}

void HitRtdDriver::EnWEEPROM(bool en)
{
    //EnConfigADC(false);
    writeReg(WAddr::WAllowWEEPROM,en);
    usleep(200000);
}
void HitRtdDriver::EnREEPROM(bool en)
{
    writeReg(WAddr::WAllowREEPROM,en);
    usleep(200000);
}
void HitRtdDriver::StartConvert()
{
    writeReg(WAddr::WAdcChannel15, 0x00318000);
}
void HitRtdDriver::setEnMovAvg(AdcMux adcMux, unsigned int workSet, WAddr addr)
{
    int instruction;
    instruction=setInstruction(0,0,1,0, adcMux,Func::WAdcReg, RegAddr::InputSelectReg, workSet);
    writeReg(addr,instruction);
    usleep(1000);
}

void HitRtdDriver::setEnChannel(bool active[])
{
    int instruction=0;
    instruction=setBits(instruction,24,24,1);
    for(int i=0;i<CARD_RTD_CHANNEL_AMOUNT;i++)
    {
        if(active[i])
        {
            instruction=setBits(instruction,i,i,1);
        }
    }
    writeReg(WAddr::WAdcChannel15,instruction);
    usleep(1000);
}

void HitRtdDriver::linear_regression(double *x, double *y, unsigned int n, double *slope, double *intercept) // ji suan k b chuan r
{

    double sum_x = 0.0, sum_y = 0.0, sum_xy = 0.0, sum_xx = 0.0;

    // 计算必要的统计量
    for (unsigned i = 0; i < n; i++) {
        sum_x += x[i];
        sum_y += y[i];
        sum_xy += x[i] * y[i];
        sum_xx += x[i] * x[i];
    }

    // 计算斜率和截距
    *slope = (n * sum_xy - sum_x * sum_y) / (n * sum_xx - sum_x * sum_x);
    *intercept = (sum_y - (*slope) * sum_x) / n;
}

void HitRtdDriver::readRxLength(unsigned int *ddrDataCount)
{
    RAddr reg=static_cast<RAddr>(static_cast<int>(RAddr::RDataAmt));
    readReg(reg,ddrDataCount);
    usleep(10);
}

//void HitRtdDriver::switchChannel(int channel)
//{
//    writeReg(WAddr::WDMAChan,channel);// DMA回传数据通道选择)
//}

void HitRtdDriver::getConfigFromPC(HIT_RTD_CHANNEL *configFromPC)
{
    mConfigFromPC=configFromPC;
}

double HitRtdDriver::ResitorToTemp(double R, unsigned int alpha, double R0)
{
    double t1, t2;
    double middle1;
    double A = alphaA[alpha];
    double B = alphaB[alpha];
    double C = alphaC[alpha];
    middle1 = R / R0 - 1;
    t1 = middle1 / A;
    double function_ans, DerivativeFt_ans;
    function_ans = ft(t1, A, B, C, R0, R);
    DerivativeFt_ans = DerivativeFt(t1, A, B, C, R0);
    t2 = t1 - function_ans / DerivativeFt_ans;
    while ((t2 - t1) > 0.001 || (t1 - t2) > 0.001)
    {
        t1 = t2;
        function_ans = ft(t1, A, B, C, R0, R);
        DerivativeFt_ans = DerivativeFt(t1, A, B, C, R0);
    }
    return t2;
  }
double HitRtdDriver::ft(double temp_t, double A, double B, double C, double R0, double R)
{
    double ans;
    if (temp_t > 0)
    {
        ans = R0 * (1 + A * temp_t + B * temp_t * temp_t) - R;

    }
    else
    {
        ans = R0 * (1 + A * temp_t + B * temp_t * temp_t + C * temp_t * temp_t * temp_t * (temp_t - 100.0)) - R;
    }
    return ans;
}

double HitRtdDriver::DerivativeFt(double temp_t, double A, double B, double C, double R0)
{
    double ans;
    if (temp_t > 0)
    {
        ans = R0 * (A + 2 * B * temp_t);
    }
    else
    {
        ans = R0 * (A + 2 * B * temp_t + 3 * C * temp_t * temp_t + 3 * C * temp_t * temp_t * (temp_t - 100.0));
    }
    return ans;
}
