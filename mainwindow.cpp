#include "mainwindow.h"
#include "ui_mainwindow.h"
#include <QDateTime>
#include <QHostAddress>
#include <QDebug>
#include <QtEndian>
#include <QStatusBar>

QFile MainWindow::logFile;
QTextStream MainWindow::logStream;

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , server(new QTcpServer(this))
    , timeUs(SAMPLES)
    , volts(SAMPLES)
{
    ui->setupUi(this);
    resetLogFile();
    writeToNotes("*****  Application Started  *****");
    statsTimer.start();
    setupPlot();
    ui->txtLog->setMaximumBlockCount(500);
    ui->btnStart->setEnabled(false);

    connect(ui->btnStart, &QPushButton::clicked, this, &MainWindow::onStartClicked);
    connect(server, &QTcpServer::newConnection, this, &MainWindow::onNewConnection);
    connect(&plotTimer, &QTimer::timeout, this, &MainWindow::updatePlot);
    plotTimer.start(33);    // about 30 frames per second

    if (server->listen(QHostAddress::AnyIPv4, PORT))
        log(QString("Server listening on port %1").arg(PORT));
    else
        log("Server failed to start: " + server->errorString());
}

MainWindow::~MainWindow()
{
    if (client)
        client->disconnect(this);   // no slot calls while closing
    csv.finish();
    writeToNotes(csv.status());
    writeToNotes("*****  Application Closed  *****");
    closeLogFile();
    delete ui;
}

void MainWindow::resetLogFile()
{
    closeLogFile();
    logFile.setFileName("debug_notes.txt");
    // Truncate: each run starts with an empty file
    if (logFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        logStream.setDevice(&logFile);
    else
        qCritical() << "Failed to open log file:" << logFile.errorString();
}

void MainWindow::writeToNotes(const QString &data)
{
    qDebug().noquote() << data;      // Qt Creator console
    if (!logFile.isOpen())
        return;
    const QString timestamp =
        QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    logStream << "[" << timestamp << "] " << data << Qt::endl;   // flushes
}

void MainWindow::closeLogFile()
{
    if (logFile.isOpen()) {
        logStream.flush();
        logFile.close();
    }
}

void MainWindow::setupPlot()
{
    // Give the plot all the spare height
    ui->customPlot->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    ui->customPlot->addGraph();
    ui->customPlot->xAxis->setLabel("Time (us)");
    ui->customPlot->yAxis->setLabel("Amplitude (V)");
    ui->customPlot->xAxis->setRange(0, SAMPLES * SAMPLE_US);
    ui->customPlot->yAxis->setRange(-0.1, 3.4);
    ui->customPlot->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);

    // Redraw the recording in more detail when the user zooms or drags
    connect(ui->customPlot->xAxis,
            QOverload<const QCPRange &>::of(&QCPAxis::rangeChanged),
            this, &MainWindow::drawRecord);
    // Double click: back to the complete recording
    connect(ui->customPlot, &QCustomPlot::mouseDoubleClick, this, [this]() {
        if (showingRecord)
            showRecord();
    });

    for (int i = 0; i < SAMPLES; ++i)
        timeUs[i] = i * SAMPLE_US;
}

void MainWindow::log(const QString &text)
{
    ui->txtLog->appendPlainText(
        QDateTime::currentDateTime().toString("[hh:mm:ss.zzz] ") + text);
    writeToNotes(text);     // every on-screen message also goes to the file
}

void MainWindow::onNewConnection()
{
    while (server->hasPendingConnections()) {
        QTcpSocket *socket = server->nextPendingConnection();
        const QString ip = socket->peerAddress().toString();

        if (client) {
            if (client->peerAddress() != socket->peerAddress()) {
                log("Rejected second client: " + ip);
                socket->abort();
                socket->deleteLater();
                continue;
            }
            // Same device reconnected: drop the old connection
            client->disconnect(this);
            client->abort();
            client->deleteLater();
            log("Client reconnected, old connection closed");
        }

        client = socket;
        rxBuffer.clear();
        newData = false;
        record.clear();
        showingRecord = false;
        ui->customPlot->xAxis->setLabel("Time (us)");
        ui->customPlot->xAxis->setRange(0, SAMPLES * SAMPLE_US);
        ui->customPlot->yAxis->setRange(-0.1, 3.4);
        ui->customPlot->axisRect()->setRangeDrag(Qt::Horizontal | Qt::Vertical);
        ui->customPlot->axisRect()->setRangeZoom(Qt::Horizontal | Qt::Vertical);
        resetRxCounters();
        csv.start();
        haveCounter = counterWarned = false;
        printTimer.invalidate();
        printedPackets = 0;
        goodPackets = badPackets = skippedBytes = reportedErrors = 0;

        connect(client, &QTcpSocket::readyRead, this, &MainWindow::onReadyRead);
        connect(client, &QTcpSocket::disconnected, this, &MainWindow::onDisconnected);

        const QString details = QString("%1:%2").arg(ip).arg(client->peerPort());
        log("Client connected: " + details);
        ui->lblStatus->setText("Connected: " + details);
        ui->btnStart->setEnabled(true);
    }
}

void MainWindow::onStartClicked()
{
    if (!client)
        return;

    const QByteArray command("START\n");    // 53 54 41 52 54 0A
    if (client->write(command) != command.size()) {
        log("Could not send START: " + client->errorString());
        return;
    }
    ui->btnStart->setEnabled(false);
    startSent = true;
    rxTimer.start();
    writeToNotes("Sent bytes: " + command.toHex(' ').toUpper());
    log("START sent, waiting for data...");
}

void MainWindow::onReadyRead()
{
    const QByteArray chunk = client->readAll();
    totalBytes += chunk.size();
    intervalBytes += chunk.size();
    ++intervalReads;

    // Show the first few reads in detail
    if (readsShown < 5) {
        ++readsShown;
        writeToNotes(QString("readData #%1: %2 bytes | first: %3 | last: %4")
                         .arg(readsShown)
                         .arg(chunk.size())
                         .arg(QString(chunk.left(16).toHex(' ').toUpper()))
                         .arg(QString(chunk.right(8).toHex(' ').toUpper())));
    }

    rxBuffer.append(chunk);
    parseBuffer();
}

void MainWindow::resetRxCounters()
{
    startSent = false;
    totalBytes = intervalBytes = intervalReads = 0;
    readsShown = 0;
    rxTimer.start();
}

// Called by the plot timer, so it also reports when nothing arrives
void MainWindow::printRxStatus()
{
    if (!client || (!startSent && intervalBytes == 0) || rxTimer.elapsed() < 1000)
        return;

    if (intervalBytes == 0)
        writeToNotes(QString("NO DATA from hardware in the last second (total %1 bytes)")
                         .arg(totalBytes));
    else
        writeToNotes(QString("RX: %1 bytes in %2 reads | total %3 | good %4 | bad %5 | waiting in buffer %6")
                         .arg(intervalBytes).arg(intervalReads).arg(totalBytes)
                         .arg(goodPackets).arg(badPackets).arg(rxBuffer.size()));

    intervalBytes = intervalReads = 0;
    rxTimer.start();
}

void MainWindow::parseBuffer()
{
    static const QByteArray header = QByteArray::fromHex("AABBCC");
    static const QByteArray footer = QByteArray::fromHex("DDEEFF");

    int pos = 0;
    while (true) {
        const int start = rxBuffer.indexOf(header, pos);
        if (start < 0) {
            // Keep the last 2 bytes: they may be the beginning of a header
            const int keepFrom = qMax(pos, rxBuffer.size() - 2);
            skippedBytes += keepFrom - pos;
            pos = keepFrom;
            break;
        }
        skippedBytes += start - pos;
        pos = start;

        if (rxBuffer.size() - start < PACKET_SIZE)
            break;                          // wait for the rest

        if (rxBuffer.mid(start + 7 + DATA_SIZE, 3) == footer) {
            // 4-byte counter after the header, LSB first
            const quint32 counter = qFromLittleEndian<quint32>(
                reinterpret_cast<const uchar *>(rxBuffer.constData() + start + 3));
            latestData = rxBuffer.mid(start + 7, DATA_SIZE);
            newData = true;
            csv.writePacket(latestData, nextStartUs(counter));
            if (record.size() < MAX_PACKETS) {
                record.append(latestData);
                if (record.size() == MAX_PACKETS)
                    log("Recording full (5 minutes); live view continues");
            }
            if (++goodPackets == 1)
                log("Receiving data");
            if (goodPackets > 1 && goodPackets <= 101)
                qDebug() << "Packet" << goodPackets << "gap:"
                         << packetTimer.nsecsElapsed() / 1000000.0 << "ms";
            packetTimer.start();
            pos = start + PACKET_SIZE;
        } else {
            ++badPackets;
            pos = start + 1;                // search for the next header
        }
    }
    rxBuffer.remove(0, pos);
}

void MainWindow::updatePlot()
{
    statusBar()->showMessage(csv.status());
    printRxStatus();

    // Report errors at most once per second
    if (badPackets + skippedBytes != reportedErrors
            && (!errorLogTimer.isValid() || errorLogTimer.elapsed() > 1000)) {
        reportedErrors = badPackets + skippedBytes;
        log(QString("Data errors: %1 bad footers, %2 bytes skipped")
                .arg(badPackets).arg(skippedBytes));
        errorLogTimer.start();
    }

    // Packet counts go to the file only, every 10 seconds
    if (client && goodPackets > 0 && statsTimer.elapsed() > 10000) {
        writeToNotes(QString("Packets good: %1, bad: %2, bytes skipped: %3")
                         .arg(goodPackets).arg(badPackets).arg(skippedBytes));
        statsTimer.start();
    }

    if (!newData)
        return;
    newData = false;

    const uchar *d = reinterpret_cast<const uchar *>(latestData.constData());
    for (int i = 0; i < SAMPLES; ++i) {
        const quint16 value = d[2 * i] | (d[2 * i + 1] << 8);   // LSB first
        volts[i] = value * 3.3 / 4096.0;
    }
    if (PRINT_SAMPLES
            && (!printTimer.isValid() || printTimer.elapsed() >= PRINT_INTERVAL_MS))
        printSamples(d);

    ui->customPlot->graph(0)->setData(timeUs, volts, true);
    ui->customPlot->replot();
}

// Console only: the values of the packet that is being plotted
void MainWindow::printSamples(const uchar *data)
{
    const double seconds = printTimer.isValid() ? printTimer.elapsed() / 1000.0 : 0;
    const double rate = seconds > 0 ? (goodPackets - printedPackets) / seconds : 0;
    printedPackets = goodPackets;
    printTimer.start();

    double vMin = volts[0], vMax = volts[0];
    for (double v : volts) {
        vMin = qMin(vMin, v);
        vMax = qMax(vMax, v);
    }

    // Summary goes to the console and the log file
    writeToNotes(QString("Plotting packet #%1 | %2 packets/s | min %3 V | max %4 V")
                     .arg(goodPackets)
                     .arg(rate, 0, 'f', 0)
                     .arg(vMin, 0, 'f', 4)
                     .arg(vMax, 0, 'f', 4));

    qDebug().noquote() << QString("First sample bytes: %1 %2 -> raw %3 -> %4 V")
        .arg(data[0], 2, 16, QChar('0'))
        .arg(data[1], 2, 16, QChar('0'))
        .arg(data[0] | (data[1] << 8))
        .arg(volts[0], 0, 'f', 4);

    // All 1000 voltages, 10 per line; the number on the left is the time in us
    for (int i = 0; i < SAMPLES; i += 10) {
        QString line = QString("%1 us:").arg(i * SAMPLE_US, 4);
        for (int j = i; j < i + 10; ++j)
            line += QString(" %1").arg(volts[j], 0, 'f', 4);
        qDebug().noquote() << line;
    }
}

void MainWindow::onDisconnected()
{
    updatePlot();       // show the last packet
    log(QString("Client disconnected. Good packets: %1, bad: %2")
            .arg(goodPackets).arg(badPackets));

    showRecord();
    csv.finish();
    log(csv.status());

    client->deleteLater();
    client = nullptr;
    rxBuffer.clear();
    ui->btnStart->setEnabled(false);
    ui->lblStatus->setText("No client connected");
}

void MainWindow::showRecord()
{
    if (record.isEmpty())
        return;
    showingRecord = true;

    const double totalMs = record.size() * PACKET_MS;       // in ms
    ui->customPlot->xAxis->setLabel("Time (ms)");
    ui->customPlot->yAxis->setRange(-0.1, 3.4);
    ui->customPlot->axisRect()->setRangeDrag(Qt::Horizontal);
    ui->customPlot->axisRect()->setRangeZoom(Qt::Horizontal);
    ui->customPlot->xAxis->setRange(0, totalMs);
    drawRecord(ui->customPlot->xAxis->range());
    log(QString("Showing complete recording: %1 packets").arg(record.size()));
}

// Draws the visible part. With too many samples for the screen, each group is
// drawn as its min and max, so peaks and glitches are not lost.
void MainWindow::drawRecord(const QCPRange &range)
{
    if (!showingRecord)
        return;

    const qint64 total = qint64(record.size()) * SAMPLES;
    const qint64 first = qBound<qint64>(0, qint64(range.lower / PACKET_MS * SAMPLES), total);
    const qint64 last = qBound<qint64>(0, qint64(range.upper / PACKET_MS * SAMPLES) + 2, total);
    const qint64 group = qMax<qint64>(1, (last - first) / 2000);

    QVector<double> x, y;
    for (qint64 g = first; g < last; g += group) {
        int lo = 65535, hi = 0;
        for (qint64 i = g; i < qMin(g + group, last); ++i) {
            const uchar *d = reinterpret_cast<const uchar *>(
                record.at(int(i / SAMPLES)).constData()) + 2 * (i % SAMPLES);
            const int value = d[0] | (d[1] << 8);
            lo = qMin(lo, value);
            hi = qMax(hi, value);
        }
        x.append(double(g) * PACKET_MS / SAMPLES);
        y.append(lo * 3.3 / 4096.0);
        if (group > 1) {
            x.append(double(g + group / 2) * PACKET_MS / SAMPLES);
            y.append(hi * 3.3 / 4096.0);
        }
    }
    ui->customPlot->graph(0)->setData(x, y, true);
    ui->customPlot->replot(QCustomPlot::rpQueuedReplot);
}

// Time of this packet's first sample. The counter belongs to the LAST sample.
qint64 MainWindow::nextStartUs(quint32 counter)
{
    quint32 step = SAMPLES;
    if (!haveCounter) {
        haveCounter = true;
        lastTick = SAMPLES - 1;             // first sample of the session = 0 us
    } else {
        step = counter - lastCounter;       // still correct when the counter wraps
        if (step == 0 || step > 0x7FFFFFFF) {
            if (!counterWarned)
                log("Warning: hardware counter repeated or went backwards");
            counterWarned = true;
            step = SAMPLES;                 // carry on after the previous packet
        }
        lastTick += step;
    }
    lastCounter = counter;

    const qint64 startUs = qint64(lastTick - (SAMPLES - 1)) * SAMPLE_US;
    if (goodPackets < 5)                    // check the first few packets
        writeToNotes(QString("Counter %1 | step %2 | packet starts at %3 us")
                         .arg(counter).arg(step).arg(startUs));
    return startUs;
}
