#pragma once

#include <QString>

namespace calibration {

class SessionOutputMirror final
{
public:
    // Copies the contents of sourceDirectory into:
    // <active session>/apps/<stepFolder>/<relativeTargetDirectory>
    static bool mirrorDirectory(
        const QString& sourceDirectory,
        const QString& stepFolder,
        const QString& relativeTargetDirectory = {});

    // Copies sourceFile into:
    // <active session>/apps/<stepFolder>/<relativeTargetPath>
    // If relativeTargetPath is empty, the source filename is used.
    static bool mirrorFile(
        const QString& sourceFile,
        const QString& stepFolder,
        const QString& relativeTargetPath = {});
};

} // namespace calibration