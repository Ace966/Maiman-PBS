#pragma once
#include "IDataSource.h"
#include <QScopedPointer>
#include <QTcpSocket>

class TcpDataSource : public IDataSource {
public:
    using IDataSource::IDataSource;
    ~TcpDataSource() override;
    bool open(const ConnectionSettings& settings) override;
    bool open(const TcpSettings& settings);
    void close() override;
    qint64 write(const QByteArray& data) override;
    qint64 read(char* data, qint64 maximum) override;
    qint64 bytesAvailable() const override;
    qint64 bytesToWrite() const override;
    bool waitForReadyRead(int timeoutMs) override;
    bool waitForBytesWritten(int timeoutMs) override;
    bool hasError() const override;
    QString errorString() const override;
private:
    QScopedPointer<QTcpSocket> m_device;
    QString m_error;
    bool m_failed{false};
};
