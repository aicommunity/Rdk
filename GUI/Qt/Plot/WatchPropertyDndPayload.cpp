#include "WatchPropertyDndPayload.h"

#include <QMimeData>

namespace NMSDK
{
namespace Plot
{

namespace
{
constexpr char kMime[] = "application/x-nmsdk-watch-property";
}

const char* WatchPropertyDndPayload::mimeType()
{
    return kMime;
}

QByteArray WatchPropertyDndPayload::encode(const WatchPropertyDragRef& ref)
{
    return QStringLiteral("%1\n%2\n%3\n%4\n%5")
        .arg(ref.component, ref.property)
        .arg(ref.jx)
        .arg(ref.jy)
        .arg(ref.channel)
        .toUtf8();
}

bool WatchPropertyDndPayload::decode(const QMimeData* mime, WatchPropertyDragRef& out)
{
    if (!mime || !mime->hasFormat(kMime))
        return false;
    const QStringList parts = QString::fromUtf8(mime->data(kMime)).split(QLatin1Char('\n'));
    if (parts.size() < 2)
        return false;
    out.component = parts.at(0).trimmed();
    out.property = parts.at(1).trimmed();
    const auto address = [&parts](int field, int& value) {
        bool ok = false;
        value = parts.value(field).toInt(&ok);
        return ok && value >= 0;
    };
    if (!address(2, out.jx) || !address(3, out.jy) || !address(4, out.channel))
        return false;
    return !out.component.isEmpty() && !out.property.isEmpty();
}

} // namespace Plot
} // namespace NMSDK
