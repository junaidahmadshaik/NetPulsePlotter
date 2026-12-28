#ifndef CSVWRITER_H
#define CSVWRITER_H

#include <QFile>
#include <QString>
#include <QByteArray>

// Saves the samples of one client connection to CSV on the Desktop
class CsvWriter
{
public:
    ~CsvWriter() { finish(); }

    void start();                               // new connection
    void writePacket(const QByteArray &data);   // one valid packet (2000 bytes)
    void finish();                              // disconnect or app exit
    QString status() const { return m_status; } // text for the status bar

private:
    bool openNextFile();
    void fail(const QString &reason);

    static const int PACKETS_PER_FILE = 1000;   // 1 million rows, fits in Excel

    QFile m_file;
    QString m_folder;
    QString m_baseName;
    QString m_status = "CSV: Recording Not Yet Started";
    qint64 m_packets = 0;
    int m_part = 0;
    bool m_active = false;
};

#endif // CSVWRITER_H
