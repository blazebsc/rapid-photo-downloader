#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QProcess>
#include <QString>
#include <QStringList>

// Cross-platform batch-mode ExifTool wrapper (port of metadata/exiftool.py).
// One process handles many commands using "-stay_open True -@ -" and JSON output.
class ExifToolProcess
{
public:
    explicit ExifToolProcess(const QString &executable = QStringLiteral("exiftool"));
    ~ExifToolProcess();

    ExifToolProcess(const ExifToolProcess &) = delete;
    ExifToolProcess &operator=(const ExifToolProcess &) = delete;

    bool start();
    void terminate();
    bool isRunning() const;

    // Returns metadata for one file using "-j -n" (numeric values).
    QJsonObject getMetadata(const QString &filePath);

    // Returns "-j -n" metadata restricted to the given tag names.
    QJsonObject getTags(const QStringList &tags, const QString &filePath);

    // Returns metadata with ExifTool's formatted string values (no "-n").
    QJsonObject getAllFormatted(const QString &filePath);

    // Extracts a binary tag value via "-b".
    QByteArray getBinary(const QString &tag, const QString &filePath);

    // Static helpers independent of a running process.
    static QString findExecutable();
    static QString version();

private:
    QByteArray execute(const QList<QByteArray> &params);
    QJsonObject parseSingleObject(const QByteArray &json) const;

    QString executable_;
    QProcess process_;
    bool running_ = false;
};
