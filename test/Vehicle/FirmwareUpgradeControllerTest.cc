#include "FirmwareUpgradeControllerTest.h"

#include <QtCore/QFile>
#include <QtCore/QScopeGuard>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTextStream>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QTcpServer>
#include <QtQuick/QQuickItem>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "FirmwareImage.h"
#include "FirmwareUpgradeController.h"
#include "PX4FirmwareUpgradeThread.h"
#include "QGCFileDownload.h"

namespace {
class FirmwareUpgradeStatusLogStub : public QQuickItem
{
    Q_OBJECT

public slots:
    void append(const QString&) {}
};
} // namespace

void FirmwareUpgradeControllerTest::_px4FirmwareUrlsForFMUv6_data()
{
    using Controller = FirmwareUpgradeController;
    QTest::addColumn<int>("boardId");
    QTest::addColumn<Controller::FirmwareBuildType_t>("channel");
    QTest::addColumn<QString>("directory");
    QTest::addColumn<QString>("firmwareFile");

    const auto addBoardRows = [](int boardId, const QString& firmwareFile) {
        QTest::addRow("%d-stable", boardId) << boardId << Controller::StableFirmware << QStringLiteral("stable")
                                           << firmwareFile;
        QTest::addRow("%d-beta", boardId) << boardId << Controller::BetaFirmware << QStringLiteral("beta")
                                         << firmwareFile;
        QTest::addRow("%d-master", boardId) << boardId << Controller::DeveloperFirmware << QStringLiteral("master")
                                           << firmwareFile;
    };

    addBoardRows(53, QStringLiteral("px4_fmu-v6x_default.px4"));
    addBoardRows(56, QStringLiteral("px4_fmu-v6c_default.px4"));
    addBoardRows(5407, QStringLiteral("holybro_fmu-v6x_default.px4"));
    addBoardRows(5408, QStringLiteral("holybro_fmu-v6c_default.px4"));
}

void FirmwareUpgradeControllerTest::_px4FirmwareUrlsForFMUv6()
{
    using Controller = FirmwareUpgradeController;
    QFETCH(int, boardId);
    QFETCH(Controller::FirmwareBuildType_t, channel);
    QFETCH(QString, directory);
    QFETCH(QString, firmwareFile);

    // Keep firmware and constructor metadata requests on loopback without serving a response.
    QTcpServer proxy;
    QVERIFY(proxy.listen(QHostAddress::LocalHost));
    const auto previousProxy = QNetworkProxy::applicationProxy();
    const auto restoreProxy = qScopeGuard([previousProxy] { QNetworkProxy::setApplicationProxy(previousProxy); });
    QNetworkProxy::setApplicationProxy(
        QNetworkProxy(QNetworkProxy::HttpProxy, proxy.serverAddress().toString(), proxy.serverPort()));

    FirmwareUpgradeStatusLogStub statusLog;
    Controller controller;
    controller.setStatusLog(&statusLog);
    controller._startFlashWhenBootloaderFound = false;
    emit controller._threadController->foundBoardInfo(5, boardId, 2 * 1024 * 1024);
    controller.flash(Controller::AutoPilotStackPX4, channel, Controller::DefaultVehicleFirmware);

    QVERIFY(controller._activeDownloader);
    QCOMPARE(controller._activeDownloader->url(),
             QUrl(QStringLiteral("http://px4-travis.s3.amazonaws.com/Firmware/%1/%2").arg(directory, firmwareFile)));
}

void FirmwareUpgradeControllerTest::_manifestCompleteErrorClearsDownloadingState()
{
    FirmwareUpgradeController controller;
    QSignalSpy spy(&controller, &FirmwareUpgradeController::downloadingFirmwareListChanged);
    QVERIFY(spy.isValid());

    controller._downloadingFirmwareList = true;
    expectLogMessage("Vehicle.VehicleSetup.FirmwareUpgradeController", QtWarningMsg, QRegularExpression("ArduPilot Manifest download failed"));
    controller._ardupilotManifestDownloadComplete(false, QString(), QStringLiteral("simulated error"));
    verifyExpectedLogMessage();

    QVERIFY(!controller._downloadingFirmwareList);
    QVERIFY(!spy.isEmpty());
    QCOMPARE(spy.last().at(0).toBool(), false);
}

void FirmwareUpgradeControllerTest::_manifestCompleteBadJsonClearsDownloadingState()
{
    QTemporaryDir tempDir;
    FirmwareUpgradeController controller;
    QSignalSpy spy(&controller, &FirmwareUpgradeController::downloadingFirmwareListChanged);
    QVERIFY(spy.isValid());

    const QString missingFile = tempDir.filePath(QStringLiteral("missing_manifest.json"));

    controller._downloadingFirmwareList = true;
    expectLogMessage("Vehicle.VehicleSetup.FirmwareUpgradeController", QtWarningMsg, QRegularExpression("Json file read failed"));
    controller._ardupilotManifestDownloadComplete(true, missingFile, QString());
    verifyExpectedLogMessage();

    QVERIFY(!controller._downloadingFirmwareList);
    QVERIFY(!spy.isEmpty());
    QCOMPARE(spy.last().at(0).toBool(), false);
}

void FirmwareUpgradeControllerTest::_manifestCompleteValidJsonPopulatesManifestInfo()
{
    QTemporaryDir tempDir;
    FirmwareUpgradeController controller;
    QSignalSpy spy(&controller, &FirmwareUpgradeController::downloadingFirmwareListChanged);
    QVERIFY(spy.isValid());

    const QString manifestPath = tempDir.filePath(QStringLiteral("manifest.json"));

    QFile manifestFile(manifestPath);
    QVERIFY(manifestFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text));
    QTextStream out(&manifestFile);
    out << "{\n";
    out << "  \"firmware\": [\n";
    out << "    {\n";
    out << "      \"board_id\": 42,\n";
    out << "      \"mav-type\": \"Copter\",\n";
    out << "      \"format\": \"apj\",\n";
    out << "      \"url\": \"https://example.com/fw.apj\",\n";
    out << "      \"mav-firmware-version-type\": \"OFFICIAL\",\n";
    out << "      \"USBID\": [\"0x1209/0x5740\"],\n";
    out << "      \"mav-firmware-version\": \"4.5.0\",\n";
    out << "      \"bootloader_str\": [\"BL42\"],\n";
    out << "      \"platform\": \"fmuv3\",\n";
    out << "      \"brand_name\": \"TestBrand\"\n";
    out << "    }\n";
    out << "  ]\n";
    out << "}\n";
    manifestFile.close();

    controller._bootloaderFound = false;
    controller._rgManifestFirmwareInfo.clear();
    controller._downloadingFirmwareList = true;
    controller._ardupilotManifestDownloadComplete(true, manifestPath, QString());

    QVERIFY(!controller._downloadingFirmwareList);
    QVERIFY(!spy.isEmpty());
    QCOMPARE(spy.last().at(0).toBool(), false);

    QCOMPARE(controller._rgManifestFirmwareInfo.size(), 1);
    const auto& info = controller._rgManifestFirmwareInfo.first();
    QCOMPARE(info.boardId, static_cast<uint32_t>(42));
    QCOMPARE(info.firmwareBuildType, FirmwareUpgradeController::StableFirmware);
    QCOMPARE(info.vehicleType, FirmwareUpgradeController::CopterFirmware);
    QCOMPARE(info.url, QStringLiteral("https://example.com/fw.apj"));
    QCOMPARE(info.version, QStringLiteral("4.5.0"));
    QVERIFY(info.chibios);
    QVERIFY(!info.fmuv2);
    QCOMPARE(info.rgBootloaderPortString.size(), 1);
    QCOMPARE(info.rgBootloaderPortString.first(), QStringLiteral("BL42"));
    QCOMPARE(info.rgVID.size(), 1);
    QCOMPARE(info.rgPID.size(), 1);
    QCOMPARE(info.rgVID.first(), 0x1209);
    QCOMPARE(info.rgPID.first(), 0x5740);
    QVERIFY(info.friendlyName.contains(QStringLiteral("TestBrand")));
}

void FirmwareUpgradeControllerTest::_px4ReleasesCompleteParsesStableAndBeta()
{
    QTemporaryDir tempDir;
    FirmwareUpgradeController controller;

    const QString releasesPath = tempDir.filePath(QStringLiteral("releases.json"));

    QFile releasesFile(releasesPath);
    QVERIFY(releasesFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text));
    QTextStream out(&releasesFile);
    out << "[\n";
    out << "  {\"name\": \"v1.15.2\", \"prerelease\": false},\n";
    out << "  {\"name\": \"v1.16.0-beta1\", \"prerelease\": true}\n";
    out << "]\n";
    releasesFile.close();

    controller._px4StableVersion.clear();
    controller._px4BetaVersion.clear();
    controller._px4ReleasesGithubDownloadComplete(true, releasesPath, QString());

    QCOMPARE(controller._px4StableVersion, QStringLiteral("v1.15.2"));
    QCOMPARE(controller._px4BetaVersion, QStringLiteral("v1.16.0-beta1"));
}

void FirmwareUpgradeControllerTest::_px4ReleasesCompleteBadJsonKeepsPreviousVersions()
{
    QTemporaryDir tempDir;
    FirmwareUpgradeController controller;
    controller._px4StableVersion = QStringLiteral("old_stable");
    controller._px4BetaVersion = QStringLiteral("old_beta");

    const QString releasesPath = tempDir.filePath(QStringLiteral("releases_bad.json"));
    QFile releasesFile(releasesPath);
    QVERIFY(releasesFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text));
    QTextStream out(&releasesFile);
    out << "{ invalid json\n";
    releasesFile.close();

    expectLogMessage("Vehicle.VehicleSetup.FirmwareUpgradeController", QtWarningMsg, QRegularExpression("Unable to open px4 releases json document"));
    controller._px4ReleasesGithubDownloadComplete(true, releasesPath, QString());
    verifyExpectedLogMessage();

    QCOMPARE(controller._px4StableVersion, QStringLiteral("old_stable"));
    QCOMPARE(controller._px4BetaVersion, QStringLiteral("old_beta"));
}

void FirmwareUpgradeControllerTest::_px4ReleasesCompleteNonArrayJsonKeepsPreviousVersions()
{
    QTemporaryDir tempDir;
    FirmwareUpgradeController controller;
    controller._px4StableVersion = QStringLiteral("old_stable");
    controller._px4BetaVersion = QStringLiteral("old_beta");

    const QString releasesPath = tempDir.filePath(QStringLiteral("releases_object.json"));
    QFile releasesFile(releasesPath);
    QVERIFY(releasesFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text));
    QTextStream out(&releasesFile);
    out << "{ \"name\": \"v1.15.2\", \"prerelease\": false }\n";
    releasesFile.close();

    expectLogMessage("Vehicle.VehicleSetup.FirmwareUpgradeController", QtWarningMsg, QRegularExpression("px4 releases json document is not an array"));
    controller._px4ReleasesGithubDownloadComplete(true, releasesPath, QString());
    verifyExpectedLogMessage();

    QCOMPARE(controller._px4StableVersion, QStringLiteral("old_stable"));
    QCOMPARE(controller._px4BetaVersion, QStringLiteral("old_beta"));
}

void FirmwareUpgradeControllerTest::_px4ReleasesCompleteOnlyStableKeepsBetaEmpty()
{
    QTemporaryDir tempDir;
    FirmwareUpgradeController controller;

    const QString releasesPath = tempDir.filePath(QStringLiteral("releases_stable_only.json"));
    QFile releasesFile(releasesPath);
    QVERIFY(releasesFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text));
    QTextStream out(&releasesFile);
    out << "[\n";
    out << "  {\"name\": \"v1.15.2\", \"prerelease\": false},\n";
    out << "  {\"name\": \"v1.14.0\", \"prerelease\": false}\n";
    out << "]\n";
    releasesFile.close();

    controller._px4StableVersion.clear();
    controller._px4BetaVersion.clear();
    controller._px4ReleasesGithubDownloadComplete(true, releasesPath, QString());

    QCOMPARE(controller._px4StableVersion, QStringLiteral("v1.15.2"));
    QVERIFY(controller._px4BetaVersion.isEmpty());
}

void FirmwareUpgradeControllerTest::_binImageSizeMustBeMultipleOf4()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const auto writeImage = [&tempDir](const QString& name, qsizetype size) {
        QFile file(tempDir.filePath(name));
        if (file.open(QIODevice::WriteOnly)) {
            file.write(QByteArray(size, '\xff'));
        }
        return file.fileName();
    };

    FirmwareImage image;
    QSignalSpy statusSpy(&image, &FirmwareImage::statusMessage);
    QVERIFY(statusSpy.isValid());

    // The bootloader would reject the final 2-byte chunk after the board was erased
    QVERIFY(!image.load(writeImage(QStringLiteral("unaligned.bin"), 70), 0));
    QCOMPARE(statusSpy.size(), 1);
    QVERIFY(statusSpy.first().first().toString().contains(QStringLiteral("multiple of 4")));
    QCOMPARE(image.imageSize(), 0U);

    QVERIFY(image.load(writeImage(QStringLiteral("aligned.bin"), 72), 0));
    QCOMPARE(image.imageSize(), 72U);
    QCOMPARE(statusSpy.size(), 1);
}

UT_REGISTER_TEST(FirmwareUpgradeControllerTest, TestLabel::Unit, TestLabel::Vehicle)

#include "FirmwareUpgradeControllerTest.moc"
