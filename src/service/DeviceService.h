#pragma once

#include "CommunicationConnection.h"
#include "DeviceRepository.h"

#include <QObject>
#include <QList>
#include <QTimer>
#include <optional>

// Application owns both dependencies; they outlive this service and share its thread.
// Use the service for lifecycle controls and commands; other manual requests use the connection.
class DeviceService : public QObject {
    Q_OBJECT
public:
    enum class State { Disconnected, Connecting, Connected, Error };
    Q_ENUM(State)
    enum class PollPriority { High, Low };
    struct PollEntry {
    public:
        quint16 code;
        PollPriority priority;
    };

    explicit DeviceService(CommunicationConnection& connection, DeviceRepository& repository,
                           QObject* parent = nullptr);
    State state() const { return m_state; }
    QString errorString() const { return m_error; }
    bool connectDevice(const SerialSettings& settings);
    bool connectTcpDevice(const TcpSettings& settings);
    bool disconnectDevice();
    // True admits an asynchronous Write; device confirmation requires a later Read.
    bool sendCommand(quint16 registerCode, quint16 commandValue);
    // Unique known registers; invalid input leaves the previous list intact. Empty disables polling.
    // Replacing the list does not cancel an already admitted Read.
    bool setPollingList(const QList<PollEntry>& entries);

signals:
    void stateChanged(DeviceService::State state);

private:
    void armPolling();
    void pollNext();
    void setState(State state, const QString& error = {});
    void onConnectionChanged(bool connected, const QString& error);
    void onRequestFinished(const CommunicationWorker::Result& result);

    CommunicationConnection& m_connection;
    DeviceRepository& m_repository;
    State m_state;
    QString m_error;
    QTimer m_pollTimer;
    QList<quint16> m_pollOrder;
    qsizetype m_pollIndex{0};
    std::optional<quint16> m_pollPending;
};
