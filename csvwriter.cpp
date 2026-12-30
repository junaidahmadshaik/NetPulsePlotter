#include "csvwriter.h"
#include <QDateTime>
#include <QDir>
#include <QStandardPaths>

void CsvWriter::start()
{
    finish();
    m_folder = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation)
               + "/NetPulsePlotter_CSV";
    m_baseName = "capture_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz");
    m_packets = 0;
    m_active = true;
    m_status = "CSV: waiting for data";
}

// The file is created with the first packet, so there are no empty files
bool CsvWriter::openFile()
{
    if (!QDir().mkpath(m_folder)) {
        fail("cannot create folder " + m_folder);
        return false;
    }
    m_file.setFileName(m_folder + "/" + m_baseName + ".csv");
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        fail(m_file.errorString());
        return false;
    }
    m_file.write("Time (us),Amplitude (V)\n");
    return true;
}

void CsvWriter::writePacket(const QByteArray &data, qint64 startUs)
{
    if (!m_active)
        return;
    if (m_packets == 0 && !openFile())
        return;

    const int samples = data.size() / 2;
    const uchar *d = reinterpret_cast<const uchar *>(data.constData());

    QByteArray rows;
    for (int i = 0; i < samples; ++i) {
        const int value = d[2 * i] | (d[2 * i + 1] << 8);
        rows += QByteArray::number(startUs + 2 * i) + ','
                + QByteArray::number(value * 3.3 / 4096.0, 'f', 4) + '\n';
    }
    if (m_file.write(rows) != rows.size() || !m_file.flush()) {
        fail(m_file.errorString());
        return;
    }
    ++m_packets;
    m_status = QString("CSV: recording... %1 packets -> %2")
                   .arg(m_packets).arg(QDir::toNativeSeparators(m_file.fileName()));
}

void CsvWriter::finish()
{
    if (!m_active)
        return;
    m_active = false;
    if (m_packets == 0) {
        m_status = "CSV: no data received, no file saved";
    } else {
        m_status = QString("CSV: completed, %1 packets -> %2")
                       .arg(m_packets)
                       .arg(QDir::toNativeSeparators(m_file.fileName()));
    }
    m_file.close();
}

void CsvWriter::fail(const QString &reason)
{
    m_active = false;
    m_file.close();
    m_status = "CSV ERROR: " + reason;
}
