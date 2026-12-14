#include "SessionOutputMirror.h"

#include "CalibrationSession.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>

namespace calibration {
namespace {

bool isSafeRelativePath(const QString& path)
{
    if (path.isEmpty()) {
        return true;
    }

    const QString cleaned = QDir::cleanPath(path);

    return !QDir::isAbsolutePath(cleaned) &&
           cleaned != QStringLiteral("..") &&
           !cleaned.startsWith(QStringLiteral("../")) &&
           !cleaned.startsWith(QStringLiteral("..\\"));
}

bool copyFileReplacing(
    const QString& sourcePath,
    const QString& destinationPath)
{
    if (QFileInfo(sourcePath).isSymLink()) {
        qWarning() << "[SessionOutputMirror] Skipping symbolic link:"
                   << sourcePath;
        return false;
    }

    const QFileInfo destinationInfo(destinationPath);
    if (!QDir().mkpath(destinationInfo.absolutePath())) {
        qWarning() << "[SessionOutputMirror] Could not create destination folder:"
                   << destinationInfo.absolutePath();
        return false;
    }

    if (QFile::exists(destinationPath) && !QFile::remove(destinationPath)) {
        qWarning() << "[SessionOutputMirror] Could not replace destination:"
                   << destinationPath;
        return false;
    }

    if (!QFile::copy(sourcePath, destinationPath)) {
        qWarning() << "[SessionOutputMirror] Copy failed:"
                   << sourcePath << "->" << destinationPath;
        return false;
    }

    return true;
}

} // namespace

bool SessionOutputMirror::mirrorDirectory(
    const QString& sourceDirectory,
    const QString& stepFolder,
    const QString& relativeTargetDirectory)
{
    const QFileInfo sourceInfo(sourceDirectory);

    if (!sourceInfo.exists() || !sourceInfo.isDir()) {
        qWarning() << "[SessionOutputMirror] Source directory not found:"
                   << sourceDirectory;
        return false;
    }

    if (!isSafeRelativePath(relativeTargetDirectory)) {
        qWarning() << "[SessionOutputMirror] Unsafe relative destination:"
                   << relativeTargetDirectory;
        return false;
    }

    const QString sessionStepDirectory =
        CalibrationSession::outputDirectory(stepFolder);

    if (sessionStepDirectory.isEmpty()) {
        qWarning() << "[SessionOutputMirror] No active session for step:"
                   << stepFolder;
        return false;
    }

    QString destinationRoot = sessionStepDirectory;
    if (!relativeTargetDirectory.isEmpty()) {
        destinationRoot = QDir(destinationRoot).filePath(relativeTargetDirectory);
    }

    if (!QDir().mkpath(destinationRoot)) {
        qWarning() << "[SessionOutputMirror] Could not create destination:"
                   << destinationRoot;
        return false;
    }

    const QDir sourceRoot(sourceDirectory);
    QDirIterator iterator(
        sourceDirectory,
        QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
        QDirIterator::Subdirectories);

    bool allCopied = true;
    bool foundFile = false;

    while (iterator.hasNext()) {
        const QString sourcePath = iterator.next();
        const QString relativePath = sourceRoot.relativeFilePath(sourcePath);
        const QString destinationPath =
            QDir(destinationRoot).filePath(relativePath);

        foundFile = true;
        if (!copyFileReplacing(sourcePath, destinationPath)) {
            allCopied = false;
        }
    }

    if (!foundFile) {
        qWarning() << "[SessionOutputMirror] No files found in:"
                   << sourceDirectory;
        return false;
    }

    return allCopied;
}

bool SessionOutputMirror::mirrorFile(
    const QString& sourceFile,
    const QString& stepFolder,
    const QString& relativeTargetPath)
{
    const QFileInfo sourceInfo(sourceFile);

    if (!sourceInfo.exists() || !sourceInfo.isFile()) {
        qWarning() << "[SessionOutputMirror] Source file not found:"
                   << sourceFile;
        return false;
    }

    const QString relativePath =
        relativeTargetPath.isEmpty()
            ? sourceInfo.fileName()
            : relativeTargetPath;

    if (!isSafeRelativePath(relativePath)) {
        qWarning() << "[SessionOutputMirror] Unsafe relative destination:"
                   << relativePath;
        return false;
    }

    const QString sessionStepDirectory =
        CalibrationSession::outputDirectory(stepFolder);

    if (sessionStepDirectory.isEmpty()) {
        qWarning() << "[SessionOutputMirror] No active session for step:"
                   << stepFolder;
        return false;
    }

    const QString destinationPath =
        QDir(sessionStepDirectory).filePath(relativePath);

    return copyFileReplacing(sourceFile, destinationPath);
}

} // namespace calibration