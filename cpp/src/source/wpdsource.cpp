// INITGUID must precede Windows headers so WPD property keys / GUIDs are defined in this TU
// without linking PortableDeviceGuids.lib.
#define INITGUID

#include "source/wpdsource.h"

#include <vector>

#include <QByteArray>
#include <QDate>
#include <QDateTime>
#include <QSet>
#include <QTime>
#include <QTimeZone>

#include <objbase.h>
#include <oleauto.h>
#include <portabledevice.h>
#include <portabledeviceapi.h>
#include <portabledevicetypes.h>
#include <propvarutil.h>

namespace {

struct ComApartment {
    bool owned = false;

    ComApartment()
    {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        owned = SUCCEEDED(hr);
    }

    ~ComApartment()
    {
        if (owned)
            CoUninitialize();
    }

    ComApartment(const ComApartment &) = delete;
    ComApartment &operator=(const ComApartment &) = delete;
};

template <typename T>
void releaseCom(T *&ptr)
{
    if (ptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

QString hrString(HRESULT hr)
{
    return QStringLiteral("0x%1").arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
}

QString makeUri(const QString &pnpId)
{
    return QStringLiteral("wpd://") + QString::fromLatin1(pnpId.toUtf8().toPercentEncoding());
}

QString decodeUri(const QString &uri)
{
    return QString::fromUtf8(QByteArray::fromPercentEncoding(uri.mid(6).toUtf8()));
}

QString friendlyName(IPortableDeviceManager *manager, const QString &pnpId)
{
    const std::wstring wideId = pnpId.toStdWString();
    DWORD size = 0;
    manager->GetDeviceFriendlyName(wideId.c_str(), nullptr, &size);
    if (size == 0)
        return pnpId;
    std::vector<WCHAR> buffer(size + 1, 0);
    if (FAILED(manager->GetDeviceFriendlyName(wideId.c_str(), buffer.data(), &size)))
        return pnpId;
    const QString name = QString::fromWCharArray(buffer.data()).trimmed();
    return name.isEmpty() ? pnpId : name;
}

QString deviceStringProperty(IPortableDeviceValues *values, REFPROPERTYKEY key)
{
    LPWSTR raw = nullptr;
    if (FAILED(values->GetStringValue(key, &raw)) || !raw)
        return {};
    const QString result = QString::fromWCharArray(raw);
    CoTaskMemFree(raw);
    return result;
}

QDateTime variantToDateTime(const PROPVARIANT &pv)
{
    if (pv.vt == VT_DATE) {
        SYSTEMTIME st{};
        if (VariantTimeToSystemTime(pv.date, &st)) {
            return QDateTime(QDate(st.wYear, st.wMonth, st.wDay),
                             QTime(st.wHour, st.wMinute, st.wSecond, st.wMilliseconds));
        }
    } else if (pv.vt == VT_FILETIME) {
        ULARGE_INTEGER uli;
        uli.LowPart = pv.filetime.dwLowDateTime;
        uli.HighPart = pv.filetime.dwHighDateTime;
        constexpr quint64 kEpochDiff100ns = 116444736000000000ULL;
        if (uli.QuadPart >= kEpochDiff100ns) {
            const quint64 unix100ns = uli.QuadPart - kEpochDiff100ns;
            return QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(unix100ns / 10000),
                                                  QTimeZone::utc());
        }
    } else if (pv.vt == VT_BSTR && pv.bstrVal) {
        return QDateTime::fromString(QString::fromWCharArray(pv.bstrVal), Qt::ISODate);
    }
    return {};
}

bool isIgnoredFolderName(const QString &name, const ScanOptions &options)
{
    return isIgnoredPath(QString(), name, options);
}

QByteArray readStreamBytes(IStream *stream, qint64 maxBytes = 16 * 1024 * 1024)
{
    if (!stream)
        return {};
    LARGE_INTEGER zero;
    zero.QuadPart = 0;
    stream->Seek(zero, STREAM_SEEK_SET, nullptr);
    QByteArray out;
    QByteArray chunk(64 * 1024, Qt::Uninitialized);
    while (out.size() < maxBytes) {
        const ULONG want = static_cast<ULONG>(
            qMin<qint64>(chunk.size(), maxBytes - out.size()));
        ULONG got = 0;
        const HRESULT hr = stream->Read(chunk.data(), want, &got);
        if (got > 0)
            out.append(chunk.constData(), static_cast<qsizetype>(got));
        if (got == 0 || FAILED(hr))
            break;
    }
    return out;
}

void queryWpdStorage(IPortableDevice *device, IPortableDeviceContent *content,
                     IPortableDeviceProperties *properties, qint64 *capacity, qint64 *freeBytes)
{
    Q_UNUSED(device);
    if (!content || !properties)
        return;
    IPortableDeviceKeyCollection *keys = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_PortableDeviceKeyCollection, nullptr,
                                  CLSCTX_INPROC_SERVER, IID_IPortableDeviceKeyCollection,
                                  reinterpret_cast<LPVOID *>(&keys));
    if (FAILED(hr) || !keys)
        return;
    keys->Add(WPD_STORAGE_CAPACITY);
    keys->Add(WPD_STORAGE_FREE_SPACE_IN_BYTES);

    IEnumPortableDeviceObjectIDs *enumerator = nullptr;
    const std::wstring rootWide = QString::fromWCharArray(WPD_DEVICE_OBJECT_ID).toStdWString();
    hr = content->EnumObjects(0, rootWide.c_str(), nullptr, &enumerator);
    if (FAILED(hr) || !enumerator) {
        keys->Release();
        return;
    }

    qint64 total = 0;
    qint64 freeTotal = 0;
    for (;;) {
        LPWSTR ids[16] = {};
        ULONG fetched = 0;
        hr = enumerator->Next(16, ids, &fetched);
        if (FAILED(hr) || fetched == 0)
            break;
        for (ULONG i = 0; i < fetched; ++i) {
            const QString objectId = QString::fromWCharArray(ids[i]);
            CoTaskMemFree(ids[i]);
            IPortableDeviceValues *values = nullptr;
            const std::wstring wideId = objectId.toStdWString();
            if (FAILED(properties->GetValues(wideId.c_str(), keys, &values)) || !values)
                continue;
            ULONGLONG cap = 0;
            ULONGLONG freeBytesValue = 0;
            if (SUCCEEDED(values->GetUnsignedLargeIntegerValue(WPD_STORAGE_CAPACITY, &cap))
                && cap > 0) {
                total += static_cast<qint64>(cap);
                if (SUCCEEDED(values->GetUnsignedLargeIntegerValue(
                        WPD_STORAGE_FREE_SPACE_IN_BYTES, &freeBytesValue))) {
                    freeTotal += static_cast<qint64>(freeBytesValue);
                }
            }
            values->Release();
        }
    }
    enumerator->Release();
    keys->Release();
    if (capacity)
        *capacity = total > 0 ? total : -1;
    if (freeBytes)
        *freeBytes = total > 0 ? freeTotal : -1;
}

} // namespace

struct WpdSource::Impl {
    // ComApartment must be initialized before any COM interface is created and released after
    // all interfaces are released (member destruction order).
    ComApartment com;

    IPortableDevice *device = nullptr;
    IPortableDeviceContent *content = nullptr;
    IPortableDeviceProperties *properties = nullptr;
    IPortableDeviceResources *resources = nullptr;

    QString activeStreamId;
    IStream *activeStream = nullptr;

    ~Impl()
    {
        releaseCom(activeStream);
        releaseCom(resources);
        releaseCom(properties);
        releaseCom(content);
        releaseCom(device);
    }
};

WpdSource::WpdSource()
    : impl_(std::make_unique<Impl>())
{
}

WpdSource::~WpdSource() = default;

QVector<DeviceInfo> WpdSource::discover()
{
    QVector<DeviceInfo> devices;
    ComApartment com;

    IPortableDeviceManager *manager = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_PortableDeviceManager, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IPortableDeviceManager,
                                  reinterpret_cast<LPVOID *>(&manager));
    if (FAILED(hr) || !manager)
        return devices;

    manager->RefreshDeviceList();
    // Two-call WPD pattern: first get the count, then pass a caller-allocated array of strings.
    DWORD count = 0;
    hr = manager->GetDevices(nullptr, &count);
    if (SUCCEEDED(hr) && count > 0) {
        std::vector<LPWSTR> ids(count, nullptr);
        hr = manager->GetDevices(ids.data(), &count);
        if (SUCCEEDED(hr)) {
            for (DWORD i = 0; i < count; ++i) {
                if (!ids[i])
                    continue;
                const QString pnpId = QString::fromWCharArray(ids[i]);
                CoTaskMemFree(ids[i]);

                DeviceInfo info;
                info.uri = makeUri(pnpId);
                info.displayName = friendlyName(manager, pnpId);
                info.model = info.displayName;
                info.kind = DeviceKind::Camera;
                devices.push_back(std::move(info));
            }
        }
    }

    releaseCom(manager);
    return devices;
}

Result<std::unique_ptr<WpdSource>> WpdSource::createFromUri(const QString &uri)
{
    if (!uri.startsWith(QLatin1String("wpd://")))
        return Result<std::unique_ptr<WpdSource>>::failure(
            QStringLiteral("Not a wpd URI: %1").arg(uri));

    const QString pnpId = decodeUri(uri);
    if (pnpId.isEmpty())
        return Result<std::unique_ptr<WpdSource>>::failure(QStringLiteral("Empty WPD device id"));

    auto self = std::unique_ptr<WpdSource>(new WpdSource());
    Impl &impl = *self->impl_;

    HRESULT hr = CoCreateInstance(CLSID_PortableDevice, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IPortableDevice,
                                  reinterpret_cast<LPVOID *>(&impl.device));
    if (FAILED(hr) || !impl.device)
        return Result<std::unique_ptr<WpdSource>>::failure(
            QStringLiteral("Cannot create WPD device object: %1").arg(hrString(hr)));

    IPortableDeviceValues *clientInfo = nullptr;
    hr = CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER,
                          IID_IPortableDeviceValues,
                          reinterpret_cast<LPVOID *>(&clientInfo));
    if (FAILED(hr) || !clientInfo)
        return Result<std::unique_ptr<WpdSource>>::failure(
            QStringLiteral("Cannot create WPD client info: %1").arg(hrString(hr)));

    clientInfo->SetStringValue(WPD_CLIENT_NAME, L"Rapid Photo Downloader");
    clientInfo->SetUnsignedIntegerValue(WPD_CLIENT_MAJOR_VERSION, 1);
    clientInfo->SetUnsignedIntegerValue(WPD_CLIENT_MINOR_VERSION, 0);
    clientInfo->SetUnsignedIntegerValue(WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE,
                                        SECURITY_IMPERSONATION);

    const std::wstring wideId = pnpId.toStdWString();
    hr = impl.device->Open(wideId.c_str(), clientInfo);
    clientInfo->Release();
    if (FAILED(hr)) {
        return Result<std::unique_ptr<WpdSource>>::failure(
            QStringLiteral("Failed to open WPD device %1: %2").arg(pnpId, hrString(hr)));
    }

    hr = impl.device->Content(&impl.content);
    if (SUCCEEDED(hr) && impl.content)
        hr = impl.content->Properties(&impl.properties);
    if (SUCCEEDED(hr) && impl.content)
        hr = impl.content->Transfer(&impl.resources);
    if (FAILED(hr) || !impl.content || !impl.properties || !impl.resources) {
        return Result<std::unique_ptr<WpdSource>>::failure(
            QStringLiteral("Cannot query WPD device content: %1").arg(hrString(hr)));
    }

    QString displayName = pnpId;
    IPortableDeviceManager *manager = nullptr;
    hr = CoCreateInstance(CLSID_PortableDeviceManager, nullptr, CLSCTX_INPROC_SERVER,
                          IID_IPortableDeviceManager,
                          reinterpret_cast<LPVOID *>(&manager));
    if (SUCCEEDED(hr) && manager) {
        displayName = friendlyName(manager, pnpId);
        releaseCom(manager);
    }

    self->info_.uri = makeUri(pnpId);
    self->info_.displayName = displayName;
    self->info_.model = displayName;
    self->info_.kind = DeviceKind::Camera;
    qint64 capacity = -1;
    qint64 freeBytes = -1;
    queryWpdStorage(impl.device, impl.content, impl.properties, &capacity, &freeBytes);
    self->info_.capacityBytes = capacity;
    self->info_.freeBytes = freeBytes;
    return Result<std::unique_ptr<WpdSource>>::success(std::move(self));
}

Result<QVector<RemoteFile>> WpdSource::listFiles(const ScanOptions &options,
                                                 const std::atomic_bool &cancelled) const
{
    Impl &impl = *impl_;
    if (!impl.content || !impl.properties)
        return Result<QVector<RemoteFile>>::failure(QStringLiteral("WPD device is not open"));

    IPortableDeviceKeyCollection *keys = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_PortableDeviceKeyCollection, nullptr,
                                  CLSCTX_INPROC_SERVER, IID_IPortableDeviceKeyCollection,
                                  reinterpret_cast<LPVOID *>(&keys));
    if (FAILED(hr) || !keys) {
        return Result<QVector<RemoteFile>>::failure(
            QStringLiteral("Cannot create WPD property key collection: %1").arg(hrString(hr)));
    }
    keys->Add(WPD_OBJECT_NAME);
    keys->Add(WPD_OBJECT_ORIGINAL_FILE_NAME);
    keys->Add(WPD_OBJECT_SIZE);
    keys->Add(WPD_OBJECT_DATE_MODIFIED);
    keys->Add(WPD_OBJECT_CONTENT_TYPE);

    QVector<RemoteFile> out;
    QVector<QPair<QString, QString>> stack;
    stack.push_back({QString::fromWCharArray(WPD_DEVICE_OBJECT_ID), QString()});

    while (!stack.isEmpty()) {
        if (cancelled.load(std::memory_order_relaxed)) {
            keys->Release();
            return Result<QVector<RemoteFile>>::cancelled();
        }

        const auto [parentId, subfolder] = stack.takeLast();
        IEnumPortableDeviceObjectIDs *enumerator = nullptr;
        const std::wstring parentWide = parentId.toStdWString();
        hr = impl.content->EnumObjects(0, parentWide.c_str(), nullptr, &enumerator);
        if (FAILED(hr) || !enumerator)
            continue;

        for (;;) {
            if (cancelled.load(std::memory_order_relaxed)) {
                enumerator->Release();
                keys->Release();
                return Result<QVector<RemoteFile>>::cancelled();
            }

            LPWSTR childIds[16] = {};
            ULONG fetched = 0;
            hr = enumerator->Next(16, childIds, &fetched);
            if (FAILED(hr) || fetched == 0)
                break;

            for (ULONG i = 0; i < fetched; ++i) {
                const QString objectId = QString::fromWCharArray(childIds[i]);
                CoTaskMemFree(childIds[i]);

                IPortableDeviceValues *values = nullptr;
                const std::wstring objectWide = objectId.toStdWString();
                hr = impl.properties->GetValues(objectWide.c_str(), keys, &values);
                if (FAILED(hr) || !values)
                    continue;

                GUID contentType{};
                const bool haveType =
                    SUCCEEDED(values->GetGuidValue(WPD_OBJECT_CONTENT_TYPE, &contentType));
                const bool isFolder = haveType && IsEqualGUID(contentType, WPD_CONTENT_TYPE_FOLDER);

                if (isFolder) {
                    const QString name = deviceStringProperty(values, WPD_OBJECT_NAME);
                    values->Release();
                    if (name.isEmpty() || isIgnoredFolderName(name, options))
                        continue;
                    const QString childSub =
                        subfolder.isEmpty() ? name : subfolder + QLatin1Char('/') + name;
                    stack.push_back({objectId, childSub});
                    continue;
                }

                QString name = deviceStringProperty(values, WPD_OBJECT_ORIGINAL_FILE_NAME);
                if (name.isEmpty())
                    name = deviceStringProperty(values, WPD_OBJECT_NAME);
                if (name.isEmpty()) {
                    values->Release();
                    continue;
                }

                // Skip non-media/non-sidecar objects before doing any download/processing.
                const QString ext = extractExtension(name);
                if (!fileKindForExtension(ext).has_value()
                    && sidecarKindForExtension(ext) == SidecarKind::None) {
                    if (options.includeUnhandledFiles) {
                        RemoteFile entry;
                        entry.id = objectId;
                        entry.name = name;
                        entry.subfolder = subfolder;
                        entry.size = -1;
                        out.push_back(std::move(entry));
                    }
                    values->Release();
                    continue;
                }

                RemoteFile entry;
                entry.id = objectId;
                entry.name = name;
                entry.subfolder = subfolder;
                entry.size = -1;
                ULONGLONG size = 0;
                if (SUCCEEDED(values->GetUnsignedLargeIntegerValue(WPD_OBJECT_SIZE, &size)))
                    entry.size = static_cast<qint64>(size);

                PROPVARIANT pv;
                PropVariantInit(&pv);
                if (SUCCEEDED(values->GetValue(WPD_OBJECT_DATE_MODIFIED, &pv)))
                    entry.mtime = variantToDateTime(pv);
                PropVariantClear(&pv);

                values->Release();
                out.push_back(std::move(entry));
            }
        }
        enumerator->Release();
    }

    keys->Release();
    return Result<QVector<RemoteFile>>::success(std::move(out));
}

Result<qint64> WpdSource::readChunk(const QString &fileId,
                                    qint64 offset,
                                    char *buffer,
                                    qint64 maxBytes) const
{
    Impl &impl = *impl_;
    if (!impl.resources)
        return Result<qint64>::failure(QStringLiteral("WPD device is not open"));
    if (offset < 0 || maxBytes <= 0)
        return Result<qint64>::failure(QStringLiteral("Invalid WPD read offset/size"));

    if (impl.activeStreamId != fileId || !impl.activeStream) {
        releaseCom(impl.activeStream);
        impl.activeStreamId.clear();

        const std::wstring objectWide = fileId.toStdWString();
        DWORD optimalBufferSize = 0;
        HRESULT hr = impl.resources->GetStream(objectWide.c_str(), WPD_RESOURCE_DEFAULT, STGM_READ,
                                               &optimalBufferSize, &impl.activeStream);
        if (FAILED(hr) || !impl.activeStream) {
            return Result<qint64>::failure(
                QStringLiteral("Cannot open WPD stream for %1: %2").arg(fileId, hrString(hr)));
        }
        impl.activeStreamId = fileId;
    }

    LARGE_INTEGER position;
    position.QuadPart = offset;
    HRESULT hr = impl.activeStream->Seek(position, STREAM_SEEK_SET, nullptr);
    if (FAILED(hr)) {
        releaseCom(impl.activeStream);
        impl.activeStreamId.clear();
        return Result<qint64>::failure(
            QStringLiteral("WPD seek failed for %1: %2").arg(fileId, hrString(hr)));
    }

    // IStream::Read takes ULONG; the default downloader passes 1 MiB chunks.
    const ULONG toRead = static_cast<ULONG>(qMin<qint64>(maxBytes, 16 * 1024 * 1024));
    ULONG bytesRead = 0;
    hr = impl.activeStream->Read(buffer, toRead, &bytesRead);
    if (FAILED(hr)) {
        releaseCom(impl.activeStream);
        impl.activeStreamId.clear();
        return Result<qint64>::failure(
            QStringLiteral("WPD read failed for %1: %2").arg(fileId, hrString(hr)));
    }
    return Result<qint64>::success(static_cast<qint64>(bytesRead));
}

Result<QByteArray> WpdSource::thumbnailData(const RemoteFile &file,
                                            const std::atomic_bool &cancelled) const
{
    if (cancelled.load(std::memory_order_relaxed))
        return Result<QByteArray>::cancelled();
    Impl &impl = *impl_;
    if (!impl.resources || !impl.content)
        return Result<QByteArray>::failure(QStringLiteral("WPD device is not open"));

    IStream *stream = nullptr;
    DWORD optimalBufferSize = 0;
    const std::wstring objectWide = file.id.toStdWString();
    HRESULT hr = impl.resources->GetStream(objectWide.c_str(), WPD_RESOURCE_THUMBNAIL,
                                           STGM_READ, &optimalBufferSize, &stream);
    if (FAILED(hr) || !stream) {
        return Result<QByteArray>::failure(
            QStringLiteral("No thumbnail available for %1: %2").arg(file.name, hrString(hr)));
    }
    QByteArray data = readStreamBytes(stream);
    releaseCom(stream);
    if (data.isEmpty())
        return Result<QByteArray>::failure(
            QStringLiteral("Empty thumbnail stream for %1").arg(file.name));
    return Result<QByteArray>::success(std::move(data));
}

Status WpdSource::removeFile(const RemoteFile &file)
{
    Impl &impl = *impl_;
    if (!impl.content)
        return Status::failure(QStringLiteral("WPD device is not open"));
    IPortableDevicePropVariantCollection *ids = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_PortableDevicePropVariantCollection, nullptr,
                                  CLSCTX_INPROC_SERVER,
                                  IID_IPortableDevicePropVariantCollection,
                                  reinterpret_cast<LPVOID *>(&ids));
    if (FAILED(hr) || !ids)
        return Status::failure(QStringLiteral("Cannot create WPD object id list"));
    PROPVARIANT pv;
    PropVariantInit(&pv);
    const std::wstring objectWide = file.id.toStdWString();
    InitPropVariantFromString(objectWide.c_str(), &pv);
    ids->Add(&pv);
    IPortableDevicePropVariantCollection *results = nullptr;
    hr = impl.content->Delete(0, ids, &results);
    if (results)
        results->Release();
    PropVariantClear(&pv);
    ids->Release();
    if (FAILED(hr))
        return Status::failure(
            QStringLiteral("Cannot delete %1 from WPD device: %2").arg(file.name, hrString(hr)));
    return Status::success();
}
