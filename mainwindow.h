#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QElapsedTimer>
#include <QVector>
#include "qcustomplot.h"
#include "csvwriter.h"
#include <QFile>
#include <QTextStream>

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

    // File logging (static, so other classes can use it too)
    static void writeToNotes(const QString &data);
    void resetLogFile();
    void closeLogFile();

private slots:
    void onNewConnection();
    void onReadyRead();
    void onDisconnected();
    void onStartClicked();
    void updatePlot();
    void drawRecord(const QCPRange &range);

private:
    void setupPlot();
    void parseBuffer();
    void printSamples(const uchar *data);
    void printRxStatus();
    void resetRxCounters();
    void showRecord();
    void log(const QString &text);

    static const int PORT = 5000;
    static const int MAX_PACKETS = 300000;          // 5 minutes (about 600 MB)
    static const bool PRINT_SAMPLES = true;         // false = no value dump
    static const int PRINT_INTERVAL_MS = 2000;      // one dump every 2 seconds
    static const int SAMPLES = 1000;
    static const int DATA_SIZE = SAMPLES * 2;
    static const int PACKET_SIZE = DATA_SIZE + 10;  // 2010 bytes
    static const int SAMPLE_US = 2;                 // time between samples
    static const int PACKET_MS = SAMPLES * SAMPLE_US / 1000;    // 2 ms

    static QFile logFile;
    static QTextStream logStream;
    QElapsedTimer statsTimer;
    QElapsedTimer printTimer;
    QElapsedTimer rxTimer;          // for the once-a-second receive status
    bool startSent = false;
    QVector<QByteArray> record;     // data of every valid packet, 1 ms each
    bool showingRecord = false;
    CsvWriter csv;
    quint32 lastCounter = 0;        // hardware counter of the previous packet
    quint64 lastTick = 0;           // its last sample, counted from the first one
    bool haveCounter = false;
    bool counterWarned = false;
    qint64 nextStartUs(quint32 counter);
    QElapsedTimer packetTimer;      // time between packets
    quint64 totalBytes = 0;
    quint64 intervalBytes = 0;
    quint64 intervalReads = 0;
    int readsShown = 0;
    quint64 printedPackets = 0;     // good packet count at the last dump

    Ui::MainWindow *ui;
    QTcpServer *server;
    QTcpSocket *client = nullptr;
    QTimer plotTimer;
    QElapsedTimer errorLogTimer;

    QByteArray rxBuffer;        // bytes not yet parsed
    QByteArray latestData;      // data of the newest valid packet
    bool newData = false;

    quint64 goodPackets = 0;
    quint64 badPackets = 0;
    quint64 skippedBytes = 0;
    quint64 reportedErrors = 0;

    QVector<double> timeUs;
    QVector<double> volts;
};

#endif // MAINWINDOW_H
