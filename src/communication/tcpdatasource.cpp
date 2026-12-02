#include "tcpdatasource.h"

TcpDataSource::~TcpDataSource() { close(); }

bool TcpDataSource::open(const ConnectionSettings& settings) {
    const auto* tcp = std::get_if<TcpSettings>(&settings);
    if (!tcp) {
        m_error = QStringLiteral("TCP source requires TCP settings.");
        return false;
    }
    return open(*tcp);
}

bool TcpDataSource::open(const TcpSettings& settings) {
    if (m_device) {
        m_error = QStringLiteral("TCP connection is already open.");
        return false;
    }
    m_error.clear();
    m_failed = false;
    m_device.reset(new QTcpSocket);
    connect(m_device.data(), &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError error) {
        if (error == QAbstractSocket::SocketTimeoutError) return;
        m_error = QStringLiteral("%1 (Qt socket error %2).")
            .arg(m_device->errorString()).arg(int(error));
        m_failed = true;
    });
    m_device->connectToHost(settings.host, settings.port);
    if (!m_device->waitForConnected(1000)) {
        m_error = QStringLiteral("Cannot connect to %1:%2: %3 (Qt socket error %4).")
            .arg(settings.host).arg(settings.port).arg(m_device->errorString()).arg(int(m_device->error()));
        close();
        return false;
    }
    m_device->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    return true;
}

void TcpDataSource::close() {
    if (!m_device) return;
    disconnect(m_device.data(), nullptr, this, nullptr);
    m_device->abort();
    m_device.reset();
}

qint64 TcpDataSource::write(const QByteArray& data) {
    if (!m_device || m_device->state() != QAbstractSocket::ConnectedState) {
        m_error = QStringLiteral("TCP connection is not open.");
        return -1;
    }
    const auto count = m_device->write(data);
    if (count < 0) {
        m_error = m_device->errorString();
        m_failed = true;
    }
    return count;
}

qint64 TcpDataSource::read(char* data, qint64 maximum) {
    if (!m_device || m_device->state() != QAbstractSocket::ConnectedState) {
        m_error = QStringLiteral("TCP connection is not open.");
        return -1;
    }
    const auto count = m_device->read(data, maximum);
    if (count < 0) {
        m_error = m_device->errorString();
        m_failed = true;
    }
    return count;
}

qint64 TcpDataSource::bytesAvailable() const { return m_device ? m_device->bytesAvailable() : 0; }
qint64 TcpDataSource::bytesToWrite() const { return m_device ? m_device->bytesToWrite() : 0; }

bool TcpDataSource::waitForReadyRead(int timeoutMs) {
    if (!m_device || m_device->state() != QAbstractSocket::ConnectedState) {
        m_error = QStringLiteral("TCP connection is not open.");
        return false;
    }
    return m_device->waitForReadyRead(timeoutMs);
}

bool TcpDataSource::waitForBytesWritten(int timeoutMs) {
    if (!m_device || m_device->state() != QAbstractSocket::ConnectedState) {
        m_error = QStringLiteral("TCP connection is not open.");
        return false;
    }
    return m_device->waitForBytesWritten(timeoutMs);
}

bool TcpDataSource::hasError() const {
    return !m_device || m_device->state() != QAbstractSocket::ConnectedState || m_failed;
}

QString TcpDataSource::errorString() const { return m_error; }
