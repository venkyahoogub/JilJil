#pragma once

#include <QString>

#include <filesystem>

namespace calibration {

class CalibrationSession final
{
public:
    // Reuses the current session when its device number matches.
    // Returns false if the device number is invalid or a different
    // session is already active.
    static bool beginOrReuse(
        const QString& deviceNumber,
        QString* errorMessage = nullptr);

    // Explicitly starts a new session, even if another is active.
    static bool startNew(
        const QString& deviceNumber,
        QString* errorMessage = nullptr);

    static bool isActive();
    static QString sessionId();
    static QString deviceNumber();
    static QString sessionRoot();
    static QString appsRoot();

    // Creates/returns <session>/apps/<stepFolder>, or an empty string
    // if there is no active session.
    static QString outputDirectory(const QString& stepFolder);

    // Uses the last component of an existing configured analysis path,
    // placing that folder under <session>/apps/.
    static std::filesystem::path scopedOutputDirectory(
        const std::filesystem::path& configuredPath);
};

} // namespace calibration