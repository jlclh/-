#include "mainwindow.h"
#include <QCoreApplication>
#include <QApplication>
#include <QObject>
//#include "ptptime.h"
//#include "SUSI4.2.23775/Susi4Demo/Susi4.h"

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    MainWindow w;
    w.show();
    return a.exec();
}
