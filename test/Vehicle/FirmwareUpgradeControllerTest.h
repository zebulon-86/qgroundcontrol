#pragma once

#include "UnitTest.h"

class FirmwareUpgradeControllerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _px4FirmwareUrlsForFMUv6_data();
    void _px4FirmwareUrlsForFMUv6();
    void _manifestCompleteErrorClearsDownloadingState();
    void _manifestCompleteBadJsonClearsDownloadingState();
    void _manifestCompleteValidJsonPopulatesManifestInfo();
    void _px4ReleasesCompleteParsesStableAndBeta();
    void _px4ReleasesCompleteBadJsonKeepsPreviousVersions();
    void _px4ReleasesCompleteNonArrayJsonKeepsPreviousVersions();
    void _px4ReleasesCompleteOnlyStableKeepsBetaEmpty();
    void _binImageSizeMustBeMultipleOf4();
};
