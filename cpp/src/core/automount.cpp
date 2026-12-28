#include "core/automount.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

namespace {
bool isCandidateFs(const QString &fstype)
{
    if (fstype.isEmpty())
        return false;
    const QString lower = fstype.toLower();
    return lower != QLatin1String("swap") && lower != QLatin1String("crypto_luks")
           && !lower.startsWith(QLatin1String("linux_raid")) && lower != QLatin1String("lvm2_member")
           && lower != QLatin1String("zfs_member");
}

QString stringOrNull(const QJsonObject &obj, const QString &key)
{
    const QJsonValue v = obj.value(key);
    return v.isString() ? v.toString() : QString();
}

bool isTrue(const QJsonValue &v)
{
    if (v.isBool())
        return v.toBool();
    if (v.isDouble())
        return v.toInt() != 0;
    if (v.isString())
        return v.toString() == QLatin1String("1") || v.toString().compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
    return false;
}

void collectVolumes(const QJsonArray &devices, QVector<UnmountedVolume> &out)
{
    for (const QJsonValue &value : devices) {
        const QJsonObject obj = value.toObject();
        const QJsonArray children = obj.value(QStringLiteral("children")).toArray();
        const QString type = stringOrNull(obj, QStringLiteral("type"));
        const QString fstype = stringOrNull(obj, QStringLiteral("fstype"));
        const QString mountpoint = stringOrNull(obj, QStringLiteral("mountpoint"));
        const bool removable = isTrue(obj.value(QStringLiteral("rm")))
                               || isTrue(obj.value(QStringLiteral("hotplug")))
                               || stringOrNull(obj, QStringLiteral("tran")).compare(
                                      QLatin1String("usb"), Qt::CaseInsensitive)
                                      == 0;
        if (children.isEmpty() && (type == QLatin1String("part") || type == QLatin1String("disk"))
            && mountpoint.isEmpty() && isCandidateFs(fstype) && removable) {
            UnmountedVolume volume;
            volume.name = stringOrNull(obj, QStringLiteral("name"));
            volume.path = stringOrNull(obj, QStringLiteral("path"));
            if (volume.path.isEmpty() && !volume.name.isEmpty())
                volume.path = QStringLiteral("/dev/") + volume.name;
            volume.label = stringOrNull(obj, QStringLiteral("label"));
            volume.fstype = fstype;
            if (!volume.path.isEmpty())
                out.push_back(std::move(volume));
        }
        if (!children.isEmpty())
            collectVolumes(children, out);
    }
}
} // namespace

QVector<UnmountedVolume> parseLsblkJson(const QByteArray &json)
{
    QVector<UnmountedVolume> out;
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isObject())
        return out;
    collectVolumes(doc.object().value(QStringLiteral("blockdevices")).toArray(), out);
    return out;
}

QVector<UnmountedVolume> discoverUnmountedRemovableVolumes()
{
#if defined(Q_OS_LINUX)
    const QString lsblk = QStandardPaths::findExecutable(QStringLiteral("lsblk"));
    if (lsblk.isEmpty())
        return {};
    QProcess process;
    process.start(lsblk,
                  {QStringLiteral("-J"), QStringLiteral("-o"),
                   QStringLiteral("NAME,PATH,TYPE,RM,HOTPLUG,TRAN,FSTYPE,MOUNTPOINT,LABEL")});
    if (!process.waitForStarted(2000) || !process.waitForFinished(5000)) {
        process.kill();
        process.waitForFinished(500);
        return {};
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return {};
    return parseLsblkJson(process.readAllStandardOutput());
#else
    return {};
#endif
}

QString parseUdisksMountOutput(const QString &output)
{
    const QRegularExpression re(QStringLiteral(R"(Mounted\s+.+?\s+at\s+(.+?)\s*$)"),
                                QRegularExpression::MultilineOption);
    const QRegularExpressionMatch match = re.match(output);
    return match.hasMatch() ? match.captured(1).trimmed() : QString();
}

bool autoMountVolume(const UnmountedVolume &volume, QString *mountPoint, QString *error)
{
#if defined(Q_OS_LINUX)
    const QString udisksctl = QStandardPaths::findExecutable(QStringLiteral("udisksctl"));
    if (udisksctl.isEmpty()) {
        if (error)
            *error = QStringLiteral("udisksctl is not installed");
        return false;
    }
    QProcess process;
    process.start(udisksctl,
                  {QStringLiteral("mount"), QStringLiteral("-b"), volume.path});
    if (!process.waitForStarted(3000)) {
        if (error)
            *error = QStringLiteral("Could not run udisksctl");
        return false;
    }
    if (!process.waitForFinished(15000)) {
        process.kill();
        process.waitForFinished(1000);
        if (error)
            *error = QStringLiteral("Timed out mounting %1").arg(volume.path);
        return false;
    }
    const QString out = QString::fromLocal8Bit(process.readAllStandardOutput());
    const QString err = QString::fromLocal8Bit(process.readAllStandardError());
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        if (error)
            *error = (err.trimmed().isEmpty() ? out.trimmed() : err.trimmed());
        return false;
    }
    const QString mountedAt = parseUdisksMountOutput(out);
    if (mountPoint)
        *mountPoint = mountedAt;
    return true;
#else
    Q_UNUSED(volume);
    Q_UNUSED(mountPoint);
    if (error)
        *error = QStringLiteral("Automatic mounting is only supported on Linux");
    return false;
#endif
}
