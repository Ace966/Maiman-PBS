#include "DeviceService.h"
#include "FakeCommunicationSource.h"
#include "serialdatasource.h"
#include "tcpdatasource.h"

#include <QPointer>
#include <QSignalSpy>
#include <QTcpServer>
#include <QtTest>

namespace {
using Result = CommunicationWorker::Result;
using Outcome = CommunicationWorker::Outcome;
using State = DeviceService::State;

DeviceConfiguration configuration() {
    DeviceConfiguration config(0x2222, QStringLiteral("TCP fixture"));
    if (!config.addParameter(0x0012, {QStringLiteral("mA"), 0.1})) qFatal("Invalid TCP fixture");
    return config;
}

struct Fixture {
public:
    QTcpServer server;
    QPointer<QTcpSocket> peer;
    QByteArray wire;
    CommunicationConnection connection;
    DeviceRepository repository{configuration()};
    DeviceService service{connection, repository};
    QSignalSpy results{&connection, &CommunicationConnection::requestFinished};
    QSignalSpy changes{&repository, &DeviceRepository::propertyChanged};
    int accepted{0};

    explicit Fixture(CommunicationWorker::SourceFactory factory = {}) : connection(std::move(factory)) {
        if (!server.listen(QHostAddress::LocalHost, 0)) qFatal("Cannot listen on loopback");
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            peer = server.nextPendingConnection();
            ++accepted;
            wire.clear();
            auto* socket = peer.data();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] { wire += socket->readAll(); });
        });
    }
    TcpSettings settings() const { return {QStringLiteral("127.0.0.1"), server.serverPort()}; }
    void open() {
        if (!service.connectTcpDevice(settings())) qFatal("TCP fixture connect rejected");
    }
    void answer(const QByteArray& bytes) {
        if (!peer) qFatal("Missing TCP peer");
        peer->write(bytes);
        peer->flush();
    }
    Result result(int index) const { return qvariant_cast<Result>(results[index][0]); }
    void finish() {
        service.disconnectDevice();
        connection.shutdown();
        QCOMPARE(connection.outstanding(), 0);
    }
};

class ObservedTcp : public TcpDataSource {
public:
    explicit ObservedTcp(QSharedPointer<TestCommunication::State> state) : m_state(std::move(state)) {
        QMutexLocker lock(&m_state->mutex);
        ++m_state->created;
        m_state->owner = QThread::currentThread();
    }
    ~ObservedTcp() override {
        QMutexLocker lock(&m_state->mutex);
        if (thread() != QThread::currentThread()) ++m_state->affinityErrors;
        ++m_state->destroyed;
    }
    bool open(const ConnectionSettings& settings) override {
        {
            QMutexLocker lock(&m_state->mutex);
            if (thread() != QThread::currentThread() || !std::holds_alternative<TcpSettings>(settings))
                ++m_state->affinityErrors;
        }
        return TcpDataSource::open(settings);
    }
private:
    QSharedPointer<TestCommunication::State> m_state;
};
}

class TcpDataSourceTests : public QObject {
    Q_OBJECT
private slots:
    void settingsAdmission_data();
    void settingsAdmission();
    void sourceWaitsAndRemoteClose();
    void failedOpenCleanupAndRetry();
    void receivedRead_data();
    void receivedRead();
    void writeNeedsReadback();
    void remoteDisconnectAndReconnect();
    void readDeadline();
    void sourceFactoryAndThreadOwnership();
    void pollingOverTcp();
};

void TcpDataSourceTests::settingsAdmission_data() {
    QTest::addColumn<QString>("host");
    QTest::addColumn<quint16>("port");
    QTest::newRow("empty") << QString() << quint16(5000);
    QTest::newRow("blank") << QStringLiteral(" \t") << quint16(5000);
    QTest::newRow("NUL") << (QStringLiteral("127.0.0.1") + QChar(0)) << quint16(5000);
    QTest::newRow("zero-port") << QStringLiteral("127.0.0.1") << quint16(0);
}

void TcpDataSourceTests::settingsAdmission() {
    QFETCH(QString, host);
    QFETCH(quint16, port);
    Fixture f;
    QVERIFY(!f.service.connectTcpDevice({host, port}));
    QCOMPARE(f.service.state(), State::Disconnected);
    QCOMPARE(f.accepted, 0);
    QVERIFY(f.results.isEmpty());
    f.finish();
}

void TcpDataSourceTests::sourceWaitsAndRemoteClose() {
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    TcpDataSource source;
    QVERIFY(source.open(TcpSettings{QStringLiteral("127.0.0.1"), server.serverPort()}));
    QTRY_VERIFY(server.hasPendingConnections());
    auto* peer = server.nextPendingConnection();
    QVERIFY(!source.hasError());
    QVERIFY(!source.waitForReadyRead(20));
    QVERIFY(!source.hasError());
    QVERIFY(source.errorString().isEmpty());
    QVERIFY(!source.open(TcpSettings{QStringLiteral("127.0.0.1"), server.serverPort()}));
    QVERIFY(!source.hasError()); // Rejecting repeated open must not break the existing socket.
    peer->write("K0012 0082\r");
    peer->flush();
    QVERIFY(source.waitForReadyRead(500));
    QCOMPARE(source.bytesAvailable(), qint64(11));
    char data[16];
    QCOMPARE(source.read(data, sizeof(data)), qint64(11));
    QCOMPARE(QByteArray(data, 11), QByteArray("K0012 0082\r"));
    peer->abort();
    QVERIFY(!source.waitForReadyRead(500));
    QVERIFY(source.hasError());
    QVERIFY(!source.errorString().isEmpty());
    source.close();
    source.close();
    QCOMPARE(source.bytesAvailable(), qint64(0));
    QCOMPARE(source.bytesToWrite(), qint64(0));
    QCOMPARE(source.write("x"), qint64(-1));
    QVERIFY(!source.open(ConnectionSettings{SerialSettings{"FAKE", 115200}}));
    SerialDataSource serial;
    QVERIFY(!serial.open(ConnectionSettings{TcpSettings{"127.0.0.1", server.serverPort()}}));
    QVERIFY(serial.hasError()); // Wrong transport never allocates/opens a physical serial port.
}

void TcpDataSourceTests::failedOpenCleanupAndRetry() {
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    const auto port = server.serverPort();
    server.close();
    TcpDataSource source;
    QElapsedTimer elapsed;
    elapsed.start();
    QVERIFY(!source.open(TcpSettings{"127.0.0.1", port}));
    QVERIFY(elapsed.elapsed() < 2500);
    QVERIFY(source.hasError());
    QVERIFY(!source.errorString().isEmpty());
    QVERIFY(server.listen(QHostAddress::LocalHost, port));
    QVERIFY(source.open(TcpSettings{"127.0.0.1", port}));
    QVERIFY(!source.hasError());
    QVERIFY(source.errorString().isEmpty());
    source.close();
}

void TcpDataSourceTests::receivedRead_data() {
    QTest::addColumn<int>("mode");
    QTest::newRow("complete") << 0;
    QTest::newRow("fragmented") << 1;
    QTest::newRow("coalesced") << 2;
}

void TcpDataSourceTests::receivedRead() {
    QFETCH(int, mode);
    Fixture f;
    f.open();
    QTRY_COMPARE(f.service.state(), State::Connected);
    QTRY_VERIFY(f.peer);
    QVERIFY(f.connection.read(0x0012));
    QTRY_COMPARE(f.wire, QByteArray("J0012\r"));
    if (mode == 1) {
        f.answer("K001");
        QTest::qWait(30);
        QVERIFY(f.results.isEmpty());
        QVERIFY(!f.repository.value(0x0012).isValid());
        f.answer("2 0082\r");
    } else if (mode == 2) {
        f.answer("K0801 0001\rK0012 0082\r");
    } else {
        f.answer("K0012 0082\r");
    }
    QTRY_COMPARE(f.results.size(), 1);
    QCOMPARE(f.result(0).outcome, Outcome::ReadResponse);
    QCOMPARE(f.result(0).parameter, quint16(0x0012));
    QCOMPARE(f.result(0).value, quint16(0x0082));
    QCOMPARE(f.repository.value(0x0012).toDouble(), 13.0);
    QCOMPARE(f.changes.size(), 1);
    f.finish();
}

void TcpDataSourceTests::writeNeedsReadback() {
    Fixture f;
    f.open();
    QTRY_COMPARE(f.service.state(), State::Connected);
    QVERIFY(f.connection.read(0x0012));
    QTRY_COMPARE(f.wire, QByteArray("J0012\r"));
    f.answer("K0012 0064\r");
    QTRY_COMPARE(f.results.size(), 1);
    QCOMPARE(f.repository.value(0x0012).toDouble(), 10.0);
    QVERIFY(f.connection.write(0x0012, 0x0082));
    QTRY_COMPARE(f.wire, QByteArray("J0012\rP0012 0082\r"));
    QTRY_COMPARE(f.results.size(), 2); // Server sends no acknowledgement for the Write.
    QCOMPARE(f.result(1).outcome, Outcome::BytesSent);
    QCOMPARE(f.repository.value(0x0012).toDouble(), 10.0);
    QCOMPARE(f.changes.size(), 1);
    QVERIFY(f.connection.read(0x0012));
    QTRY_COMPARE(f.wire, QByteArray("J0012\rP0012 0082\rJ0012\r"));
    f.answer("K0012 0082\r");
    QTRY_COMPARE(f.results.size(), 3);
    QCOMPARE(f.repository.value(0x0012).toDouble(), 13.0);
    QCOMPARE(f.changes.size(), 2);
    f.finish();
}

void TcpDataSourceTests::remoteDisconnectAndReconnect() {
    Fixture f;
    f.open();
    QTRY_COMPARE(f.service.state(), State::Connected);
    QVERIFY(f.connection.read(0x0012));
    QTRY_COMPARE(f.wire, QByteArray("J0012\r"));
    f.peer->abort();
    QTRY_COMPARE(f.results.size(), 1);
    QCOMPARE(f.result(0).outcome, Outcome::TransportError);
    QCOMPARE(f.service.state(), State::Error);
    QVERIFY(!f.service.errorString().isEmpty());
    QVERIFY(!f.repository.value(0x0012).isValid());
    f.open();
    QTRY_COMPARE(f.service.state(), State::Connected);
    QTRY_COMPARE(f.accepted, 2);
    QVERIFY(f.connection.read(0x0012));
    QTRY_COMPARE(f.wire, QByteArray("J0012\r"));
    f.answer("K0012 0082\r");
    QTRY_COMPARE(f.results.size(), 2);
    QCOMPARE(f.result(1).outcome, Outcome::ReadResponse);
    QCOMPARE(f.repository.value(0x0012).toDouble(), 13.0);
    f.finish();
}

void TcpDataSourceTests::readDeadline() {
    Fixture f;
    f.open();
    QTRY_COMPARE(f.service.state(), State::Connected);
    QVERIFY(f.connection.read(0x0012, 100));
    QTRY_COMPARE(f.wire, QByteArray("J0012\r"));
    QTRY_COMPARE(f.results.size(), 1);
    QCOMPARE(f.result(0).outcome, Outcome::Timeout);
    QCOMPARE(f.service.state(), State::Error);
    QVERIFY(!f.repository.value(0x0012).isValid());
    f.finish();
}

void TcpDataSourceTests::sourceFactoryAndThreadOwnership() {
    auto state = QSharedPointer<TestCommunication::State>::create();
    Fixture f([state] { return new ObservedTcp(state); });
    f.open();
    QTRY_COMPARE(f.service.state(), State::Connected);
    QCOMPARE(state->created, 1);
    QVERIFY(state->owner != QThread::currentThread());
    QVERIFY(f.connection.read(0x0012));
    QTRY_COMPARE(f.wire, QByteArray("J0012\r"));
    f.answer("K0012 0082\r");
    QTRY_COMPARE(f.results.size(), 1);
    f.finish();
    QCOMPARE(state->created, state->destroyed);
    QCOMPARE(state->affinityErrors, 0);
}

void TcpDataSourceTests::pollingOverTcp() {
    Fixture f;
    QVERIFY(f.service.setPollingList({{0x0012, DeviceService::PollPriority::High}}));
    f.open();
    QTRY_COMPARE(f.wire, QByteArray("J0012\r"));
    f.answer("K0012 0064\r");
    QTRY_COMPARE(f.results.size(), 1);
    QTRY_COMPARE(f.wire, QByteArray("J0012\rJ0012\r"));
    QVERIFY(f.service.setPollingList({}));
    f.answer("K0012 0082\r");
    QTRY_COMPARE(f.results.size(), 2);
    QCOMPARE(f.repository.value(0x0012).toDouble(), 13.0);
    QCOMPARE(f.service.state(), State::Connected);
    f.finish();
}

QTEST_GUILESS_MAIN(TcpDataSourceTests)
#include "tst_tcpdatasource.moc"
