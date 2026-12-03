#include "DeviceFactory.h"
#include "DeviceService.h"
#include <QScopeGuard>
#include <QSignalSpy>
#include <QtTest>

class EmulatorSmokeTests : public QObject {
    Q_OBJECT
private slots:
    void pic8SetpointReadback() {
        constexpr quint16 parameter = 0x0012; // Channel 1 current setpoint, 0.1 mA per raw step.
        constexpr quint16 setpointA = 0x0082; // 13.0 mA
        constexpr quint16 setpointB = 0x0096; // 15.0 mA

        const auto catalog = QFINDTESTDATA("../config/device_db.xml");
        QVERIFY(!catalog.isEmpty());
        QString error;
        const auto repository = DeviceFactory::create(catalog, 0x1700, &error);
        QVERIFY2(repository, qPrintable(error));
        QCOMPARE(repository->configuration().parameters().value(parameter).unit, QStringLiteral("mA"));

        CommunicationConnection connection;
        DeviceService service(connection, *repository);
        QVERIFY(service.setPollingList({})); // Manual sequence; no competing polling reads.
        QSignalSpy results(&connection, &CommunicationConnection::requestFinished);
        QVERIFY(service.connectTcpDevice({QStringLiteral("127.0.0.1"), 5000}));
        QTRY_COMPARE_WITH_TIMEOUT(service.state(), DeviceService::State::Connected, 3000);

        // 1. Read and preserve the emulator's initial value.
        QVERIFY(connection.read(parameter));
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 1, 3000);
        const auto initial = qvariant_cast<CommunicationWorker::Result>(results[0][0]);
        QCOMPARE(initial.kind, CommunicationWorker::Kind::Read);
        QCOMPARE(initial.outcome, CommunicationWorker::Outcome::ReadResponse);
        QCOMPARE(initial.parameter, parameter);
        const auto beforeWrite = repository->value(parameter);
        QVERIFY(beforeWrite.isValid());
        QCOMPARE(beforeWrite.toDouble(), initial.value * 0.1);
        qInfo() << "Initial raw" << initial.value << "processed mA" << beforeWrite;

        // Pick a different valid setpoint even if the emulator was left at either test value.
        const quint16 testValue = initial.value == setpointA ? setpointB : setpointA;
        QVERIFY(testValue != initial.value);

        // Best-effort rollback if a later assertion fails. Normal-path restore is verified below.
        bool restoreNeeded = false;
        auto restoreOnFailure = qScopeGuard([&] {
            if (!restoreNeeded) return;
            if (!connection.isConnected()) {
                qWarning() << "Could not restore initial setpoint: TCP connection is closed";
                return;
            }
            QSignalSpy rollbackResults(&connection, &CommunicationConnection::requestFinished);
            if (!connection.write(parameter, initial.value, 2000)) {
                qWarning() << "Could not submit rollback to raw" << initial.value;
                return;
            }
            if (rollbackResults.isEmpty() && !rollbackResults.wait(3000)) {
                qWarning() << "Rollback write did not complete; check emulator state";
                return;
            }
            const auto rollback = qvariant_cast<CommunicationWorker::Result>(rollbackResults[0][0]);
            if (rollback.kind != CommunicationWorker::Kind::Write
                || rollback.outcome != CommunicationWorker::Outcome::BytesSent)
                qWarning() << "Rollback was not confirmed as sent; check emulator state";
            else
                qInfo() << "Best-effort rollback sent raw" << initial.value;
        });

        // 2. Write a genuinely different value (BytesSent is not device-state confirmation).
        const bool writeAccepted = connection.write(parameter, testValue);
        restoreNeeded = writeAccepted;
        QVERIFY(writeAccepted);
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 2, 3000);
        const auto sent = qvariant_cast<CommunicationWorker::Result>(results[1][0]);
        QCOMPARE(sent.kind, CommunicationWorker::Kind::Write);
        QCOMPARE(sent.parameter, parameter);
        QCOMPARE(sent.outcome, CommunicationWorker::Outcome::BytesSent);
        QCOMPARE(repository->value(parameter), beforeWrite); // Updated only by readback.

        // 3. Read back the changed raw value and the converted repository value.
        QVERIFY(connection.read(parameter));
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 3, 3000);
        const auto changed = qvariant_cast<CommunicationWorker::Result>(results[2][0]);
        QCOMPARE(changed.kind, CommunicationWorker::Kind::Read);
        QCOMPARE(changed.outcome, CommunicationWorker::Outcome::ReadResponse);
        QCOMPARE(changed.parameter, parameter);
        QCOMPARE(changed.value, testValue);
        QCOMPARE(repository->value(parameter).toDouble(), testValue * 0.1);
        qInfo() << "Changed raw" << changed.value << "processed mA" << repository->value(parameter);

        // 4. Restore the exact original raw value and verify by another read.
        QVERIFY(connection.write(parameter, initial.value));
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 4, 3000);
        const auto restoredWrite = qvariant_cast<CommunicationWorker::Result>(results[3][0]);
        QCOMPARE(restoredWrite.kind, CommunicationWorker::Kind::Write);
        QCOMPARE(restoredWrite.outcome, CommunicationWorker::Outcome::BytesSent);
        QCOMPARE(repository->value(parameter).toDouble(), testValue * 0.1);

        QVERIFY(connection.read(parameter));
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 5, 3000);
        const auto restoredRead = qvariant_cast<CommunicationWorker::Result>(results[4][0]);
        QCOMPARE(restoredRead.kind, CommunicationWorker::Kind::Read);
        QCOMPARE(restoredRead.outcome, CommunicationWorker::Outcome::ReadResponse);
        QCOMPARE(restoredRead.parameter, parameter);
        QCOMPARE(restoredRead.value, initial.value);
        QCOMPARE(repository->value(parameter), beforeWrite);
        qInfo() << "Restored raw" << restoredRead.value << "processed mA" << repository->value(parameter);
        restoreNeeded = false;
        restoreOnFailure.dismiss();

        QVERIFY(service.disconnectDevice());
        QCOMPARE(service.state(), DeviceService::State::Disconnected);
        connection.shutdown();
        QCOMPARE(connection.outstanding(), 0);
    }
};

QTEST_GUILESS_MAIN(EmulatorSmokeTests)
#include "tcp_emulator_smoke.moc"
