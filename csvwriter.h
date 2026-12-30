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
    void writePacket(const QByteArray &data, qint64 startUs);  // 2000 data bytes
    void finish();                              // disconnect or app exit
    QString status() const { return m_status; } // text for the status bar

private:
    bool openFile();
    void fail(const QString &reason);

    QFile m_file;
    QString m_folder;
    QString m_baseName;
    QString m_status = "CSV: idle";
    qint64 m_packets = 0;
    bool m_active = false;
};

#endif // CSVWRITER_H
