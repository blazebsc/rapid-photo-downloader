#include "core/exiftoolprocess.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QStandardPaths>

namespace {
constexpr int kCommandTimeoutMs = 30000;
const QByteArray kSentinel = QByteArrayLiteral("{ready}");
} // namespace

ExifToolProcess::ExifToolProcess(const QString &executable)
    : executable_(executable)
{
}

ExifToolProcess::~ExifToolProcess()
{
    terminate();
}

QString ExifToolProcess::findExecutable()
{
    const QString found = QStandardPaths::findExecutable(QStringLiteral("exiftool"));
    return found.isEmpty() ? QStringLiteral("exiftool") : found;
}

QString ExifToolProcess::version()
{
    QProcess p;
    p.start(findExecutable(), {QStringLiteral("-ver")});
    if (!p.waitForStarted(3000) || !p.waitForFinished(5000)) {
        p.kill();
        return {};
    }
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0)
        return {};
    return QString::fromUtf8(p.readAllStandardOutput()).trimmed();
}

bool ExifToolProcess::start()
{
    if (running_)
        return true;

    const QString exe = QStandardPaths::findExecutable(executable_);
    if (exe.isEmpty())
        return false;

    process_.setProgram(exe);
    process_.setArguments({
        QStringLiteral("-stay_open"), QStringLiteral("True"),
        QStringLiteral("-@"), QStringLiteral("-"),
    });
    process_.setProcessChannelMode(QProcess::SeparateChannels);
    process_.start();
    if (!process_.waitForStarted(5000)) {
        process_.kill();
        return false;
    }
    running_ = true;
    return true;
}

void ExifToolProcess::terminate()
{
    if (!running_)
        return;
    if (process_.state() == QProcess::Running) {
        process_.write("-stay_open\nFalse\n");
        process_.waitForBytesWritten(1000);
        process_.closeWriteChannel();
        if (!process_.waitForFinished(3000)) {
            process_.kill();
            process_.waitForFinished(1000);
        }
    }
    running_ = false;
}

bool ExifToolProcess::isRunning() const
{
    return running_ && process_.state() == QProcess::Running;
}

QByteArray ExifToolProcess::execute(const QList<QByteArray> &params)
{
    if (!isRunning())
        return {};

    QByteArray request;
    for (const QByteArray &param : params) {
        request += param;
        request += '\n';
    }
    request += QByteArrayLiteral("-execute\n");

    process_.write(request);
    if (!process_.waitForBytesWritten(5000))
        return {};

    QByteArray output;
    output.reserve(4096);
    QElapsedTimer timer;
    timer.start();

    while (timer.elapsed() < kCommandTimeoutMs) {
        if (output.trimmed().endsWith(kSentinel)) {
            const qsizetype idx = output.lastIndexOf(kSentinel);
            return output.left(idx).trimmed();
        }
        if (process_.bytesAvailable() == 0) {
            if (!process_.waitForReadyRead(200)) {
                if (process_.state() != QProcess::Running) {
                    running_ = false;
                    return {};
                }
                continue;
            }
        }
        output += process_.readAllStandardOutput();
    }

    // Timed out or protocol error; reset the batch process so the next call starts clean.
    process_.kill();
    process_.waitForFinished(1000);
    running_ = false;
    return {};
}

QJsonObject ExifToolProcess::parseSingleObject(const QByteArray &json) const
{
    if (json.isEmpty())
        return {};
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (doc.isArray()) {
        const QJsonArray arr = doc.array();
        if (!arr.isEmpty() && arr.at(0).isObject())
            return arr.at(0).toObject();
        return {};
    }
    return doc.object();
}

QJsonObject ExifToolProcess::getMetadata(const QString &filePath)
{
    return parseSingleObject(
        execute({"-j", "-n", filePath.toUtf8()}));
}

QJsonObject ExifToolProcess::getTags(const QStringList &tags, const QString &filePath)
{
    QList<QByteArray> params{"-j", "-n"};
    for (const QString &tag : tags)
        params.append(("-" + tag).toUtf8());
    params.append(filePath.toUtf8());
    return parseSingleObject(execute(params));
}

QJsonObject ExifToolProcess::getAllFormatted(const QString &filePath)
{
    return parseSingleObject(execute({"-j", filePath.toUtf8()}));
}

QByteArray ExifToolProcess::getBinary(const QString &tag, const QString &filePath)
{
    return execute({"-b", ("-" + tag).toUtf8(), filePath.toUtf8()});
}
