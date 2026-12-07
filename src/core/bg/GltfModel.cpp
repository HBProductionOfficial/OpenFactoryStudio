#include "core/bg/GltfModel.h"
#include "core/project/ContentPaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMatrix4x4>
#include <QQuaternion>
#include <QSet>
#include <QUrl>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <optional>

namespace OFS {

namespace {

struct GltfModelTexts
{
    Q_DECLARE_TR_FUNCTIONS(OFS::GltfModelTexts)
};

constexpr quint32 GlbMagic = 0x46546C67; // "glTF"
constexpr quint32 JsonChunk = 0x4E4F534A;
constexpr quint32 BinChunk = 0x004E4942;
constexpr int MaxDepth = 64;
// The most vertices a preview takes in all, so also the most values one accessor may give: about 160 MB.
constexpr qint64 MaxVertices = qint64(1) << 23;
constexpr qint64 MaxFileSize = qint64(1) << 30;

int componentSize(int type)
{
    switch (type) {
    case 5120: // byte
    case 5121: // unsigned byte
        return 1;
    case 5122: // short
    case 5123: // unsigned short
        return 2;
    case 5125: // unsigned int
    case 5126: // float
        return 4;
    default:
        return 0;
    }
}

int componentCount(const QString& type)
{
    static const QHash<QString, int> counts = {{QStringLiteral("SCALAR"), 1}, {QStringLiteral("VEC2"), 2},
                                               {QStringLiteral("VEC3"), 3},   {QStringLiteral("VEC4"), 4},
                                               {QStringLiteral("MAT2"), 4},   {QStringLiteral("MAT3"), 9},
                                               {QStringLiteral("MAT4"), 16}};
    return counts.value(type, 0);
}

// Only in the model's folder or below it. Other folders, other computers and devices are left alone.
QString localFile(const QString& folder, const QString& uri)
{
    const QString path = QUrl::fromPercentEncoding(uri.toUtf8());
    if (folder.isEmpty() || path.isEmpty() || isUnsafeName(path) || namesDriveOrStream(path) ||
        QDir::isAbsolutePath(path))
        return {};
    const QString file = QDir::cleanPath(QDir(folder).filePath(path));
    if (!isInsideFolder(file, folder) || !QFileInfo(file).isFile())
        return {};
    return file;
}

class Reader
{
public:
    Reader(QJsonObject root, QList<QByteArray> buffers, QString folder)
        : m_root(std::move(root))
        , m_buffers(std::move(buffers))
        , m_folder(std::move(folder))
    {}

    QJsonObject item(const char* list, int index) const
    {
        const QJsonArray array = m_root.value(QLatin1String(list)).toArray();
        return index >= 0 && index < array.size() ? array.at(index).toObject() : QJsonObject();
    }

    std::optional<QByteArrayView> view(int index) const
    {
        const QJsonObject v = item("bufferViews", index);
        const int buffer = v.value(QLatin1String("buffer")).toInt(-1);
        if (v.isEmpty() || buffer < 0 || buffer >= m_buffers.size())
            return std::nullopt;
        const QByteArray& data = m_buffers.at(buffer);
        const qint64 offset = v.value(QLatin1String("byteOffset")).toInteger(0);
        const qint64 length = v.value(QLatin1String("byteLength")).toInteger(-1);
        if (offset < 0 || length < 0 || offset + length > data.size())
            return std::nullopt;
        return QByteArrayView(data.constData() + offset, length);
    }

    qint64 count(int index) const { return item("accessors", index).value(QLatin1String("count")).toInteger(-1); }

    std::optional<std::vector<float>> floats(int index, int components) const
    {
        const std::optional<Layout> l = layout(index, components);
        if (!l)
            return std::nullopt;
        std::vector<float> out(std::size_t(l->count) * std::size_t(components), 0.0f);
        if (l->empty)
            return out;
        for (qint64 i = 0; i < l->count; ++i) {
            for (int c = 0; c < components; ++c) {
                const char* at = l->bytes.data() + l->offset + l->stride * i + qint64(l->size) * c;
                out[std::size_t(i) * std::size_t(components) + std::size_t(c)] = read(at, l->type, l->normalized);
            }
        }
        return out;
    }

    std::optional<std::vector<quint32>> indices(int index) const
    {
        const std::optional<Layout> l = layout(index, 1);
        if (!l || (!l->empty && l->type != 5121 && l->type != 5123 && l->type != 5125))
            return std::nullopt;
        std::vector<quint32> out(std::size_t(l->count), 0u);
        if (l->empty)
            return out;
        for (qint64 i = 0; i < l->count; ++i) {
            const char* at = l->bytes.data() + l->offset + l->stride * i;
            out[std::size_t(i)] = l->type == 5121   ? quint32(static_cast<quint8>(*at))
                                  : l->type == 5123 ? quint32(qFromLittleEndian<quint16>(at))
                                                    : qFromLittleEndian<quint32>(at);
        }
        return out;
    }

    int texture(int index)
    {
        const QJsonObject t = item("textures", index);
        const int source = t.value(QLatin1String("source")).toInt(-1);
        if (t.isEmpty() || source < 0)
            return -1;
        if (const auto it = m_images.constFind(source); it != m_images.cend())
            return *it;
        const QJsonObject image = item("images", source);
        QImage decoded;
        if (image.contains(QLatin1String("bufferView"))) {
            if (const std::optional<QByteArrayView> bytes = view(image.value(QLatin1String("bufferView")).toInt(-1)))
                decoded = QImage::fromData(*bytes);
        } else {
            const QString uri = image.value(QLatin1String("uri")).toString();
            if (uri.startsWith(QLatin1String("data:"))) {
                decoded = QImage::fromData(QByteArray::fromBase64(uri.section(QLatin1Char(','), 1).toLatin1()));
            } else if (const QString file = localFile(m_folder, uri); !file.isEmpty()) {
                decoded = QImage(file);
            }
        }
        int result = -1;
        if (!decoded.isNull()) {
            result = int(m_textures.size());
            m_textures << decoded;
        }
        m_images.insert(source, result);
        return result;
    }

    const QJsonObject& root() const { return m_root; }
    QList<QImage> takeTextures() { return std::move(m_textures); }

private:
    struct Layout
    {
        QByteArrayView bytes;
        qint64 offset = 0;
        qint64 stride = 0;
        qint64 count = 0;
        int type = 0;
        int size = 0;
        bool normalized = false;
        bool empty = false; // no buffer view: all zeros
    };

    std::optional<Layout> layout(int index, int components) const
    {
        const QJsonObject a = item("accessors", index);
        Layout l;
        l.type = a.value(QLatin1String("componentType")).toInt();
        l.size = componentSize(l.type);
        l.count = a.value(QLatin1String("count")).toInteger(-1);
        const int given = componentCount(a.value(QLatin1String("type")).toString());
        if (a.isEmpty() || l.size == 0 || l.count < 0 || l.count > MaxVertices || given < components ||
            a.contains(QLatin1String("sparse")))
            return std::nullopt;
        l.normalized = a.value(QLatin1String("normalized")).toBool();
        if (!a.contains(QLatin1String("bufferView"))) {
            l.empty = true;
            return l;
        }
        const int viewIndex = a.value(QLatin1String("bufferView")).toInt(-1);
        const std::optional<QByteArrayView> bytes = view(viewIndex);
        if (!bytes)
            return std::nullopt;
        l.bytes = *bytes;
        l.offset = a.value(QLatin1String("byteOffset")).toInteger(0);
        const qint64 element = qint64(l.size) * given;
        l.stride = item("bufferViews", viewIndex).value(QLatin1String("byteStride")).toInteger(element);
        if (l.offset < 0 || l.stride < element || l.stride > 252 ||
            (l.count > 0 && l.offset + l.stride * (l.count - 1) + element > l.bytes.size()))
            return std::nullopt;
        return l;
    }

    static float read(const char* at, int type, bool normalized)
    {
        switch (type) {
        case 5120: {
            const auto v = static_cast<qint8>(*at);
            return normalized ? std::max(float(v) / 127.0f, -1.0f) : float(v);
        }
        case 5121: {
            const auto v = static_cast<quint8>(*at);
            return normalized ? float(v) / 255.0f : float(v);
        }
        case 5122: {
            const auto v = qFromLittleEndian<qint16>(at);
            return normalized ? std::max(float(v) / 32767.0f, -1.0f) : float(v);
        }
        case 5123: {
            const auto v = qFromLittleEndian<quint16>(at);
            return normalized ? float(v) / 65535.0f : float(v);
        }
        case 5125:
            return float(qFromLittleEndian<quint32>(at));
        case 5126: {
            const quint32 bits = qFromLittleEndian<quint32>(at);
            float f = 0;
            std::memcpy(&f, &bits, sizeof f);
            return std::isfinite(f) ? f : 0.0f;
        }
        default:
            return 0;
        }
    }

    QJsonObject m_root;
    QList<QByteArray> m_buffers;
    QString m_folder;
    QList<QImage> m_textures;
    QHash<int, int> m_images;
};

QMatrix4x4 nodeMatrix(const QJsonObject& node)
{
    QMatrix4x4 m;
    const QJsonArray matrix = node.value(QLatin1String("matrix")).toArray();
    if (matrix.size() == 16) {
        float* data = m.data(); // column-major, like glTF's
        for (int i = 0; i < 16; ++i)
            data[i] = float(matrix.at(i).toDouble());
        return m;
    }
    const QJsonArray t = node.value(QLatin1String("translation")).toArray();
    const QJsonArray r = node.value(QLatin1String("rotation")).toArray();
    const QJsonArray s = node.value(QLatin1String("scale")).toArray();
    if (t.size() == 3)
        m.translate(float(t.at(0).toDouble()), float(t.at(1).toDouble()), float(t.at(2).toDouble()));
    if (r.size() == 4)
        m.rotate(QQuaternion(float(r.at(3).toDouble()), float(r.at(0).toDouble()), float(r.at(1).toDouble()),
                             float(r.at(2).toDouble())));
    if (s.size() == 3)
        m.scale(float(s.at(0).toDouble()), float(s.at(1).toDouble()), float(s.at(2).toDouble()));
    return m;
}

std::vector<quint32> triangles(int mode, std::vector<quint32> order)
{
    if (mode == 4) {
        order.resize(order.size() / 3 * 3);
        return order;
    }
    std::vector<quint32> out;
    if (mode != 5 && mode != 6)
        return out;
    for (std::size_t i = 2; i < order.size(); ++i) {
        // Every other triangle of a strip turns the other way round.
        const quint32 first = mode == 6 ? order[0] : i % 2 == 0 ? order[i - 2] : order[i - 1];
        const quint32 second = mode == 6 ? order[i - 1] : i % 2 == 0 ? order[i - 1] : order[i - 2];
        out.push_back(first);
        out.push_back(second);
        out.push_back(order[i]);
    }
    return out;
}

} // namespace

GltfModel::Placement GltfModel::Placement::fromStage(const QString& stageText)
{
    Placement out;
    QString section;
    auto numbers = [](const QString& value) {
        QList<float> list;
        for (const QString& part : value.split(QLatin1Char(','))) {
            bool ok = false;
            const float f = part.trimmed().toFloat(&ok);
            if (!ok)
                break;
            list << f;
        }
        return list;
    };
    for (QString line : stageText.split(QLatin1Char('\n'))) {
        line = line.section(QLatin1Char(';'), 0, 0).trimmed();
        if (line.startsWith(QLatin1Char('['))) {
            section = line.mid(1).section(QLatin1Char(']'), 0, 0).trimmed().toLower();
            continue;
        }
        const qsizetype equals = line.indexOf(QLatin1Char('='));
        if (equals < 0)
            continue;
        const QString key = line.left(equals).trimmed().toLower();
        const QList<float> values = numbers(line.mid(equals + 1));
        if (values.isEmpty())
            continue;
        if (section == QLatin1String("camera")) {
            if (key == QLatin1String("fov"))
                out.fov = values.at(0);
            else if (key == QLatin1String("near"))
                out.nearPlane = values.at(0);
            else if (key == QLatin1String("far"))
                out.farPlane = values.at(0);
        } else if (section == QLatin1String("model")) {
            QVector3D& target = key == QLatin1String("offset") ? out.offset : out.scale;
            if (key == QLatin1String("offset") || key == QLatin1String("scale")) {
                for (qsizetype i = 0; i < values.size() && i < 3; ++i)
                    target[int(i)] = values.at(i);
            }
        }
    }
    return out;
}

QMatrix4x4 GltfModel::Placement::model() const
{
    QMatrix4x4 m;
    m.translate(offset);
    m.scale(scale);
    return m;
}

QMatrix4x4 GltfModel::Placement::projection(float aspect) const
{
    QMatrix4x4 m;
    m.perspective(fov, aspect, std::max(nearPlane, 0.0001f), std::max(farPlane, nearPlane * 2));
    return m;
}

bool GltfModel::load(const QString& path, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    if (file.size() > MaxFileSize) {
        if (error)
            *error = GltfModelTexts::tr("The model file is too big to show here.");
        return false;
    }
    return load(file.readAll(), QFileInfo(path).absolutePath(), error);
}

bool GltfModel::load(const QByteArray& data, const QString& folder, QString* error)
{
    m_parts.clear();
    m_textures.clear();
    auto fail = [error](const QString& message) {
        if (error)
            *error = message;
        return false;
    };
    QByteArray json;
    QByteArray bin;
    bool glb = false;
    if (data.size() >= 12 && qFromLittleEndian<quint32>(data.constData()) == GlbMagic) {
        glb = true;
        if (qFromLittleEndian<quint32>(data.constData() + 4) != 2)
            return fail(GltfModelTexts::tr("Only glTF 2.0 models can be shown."));
        qint64 at = 12;
        while (at + 8 <= data.size()) {
            const qint64 length = qFromLittleEndian<quint32>(data.constData() + at);
            const quint32 type = qFromLittleEndian<quint32>(data.constData() + at + 4);
            if (at + 8 + length > data.size())
                return fail(GltfModelTexts::tr("The model file is cut short."));
            if (type == JsonChunk && json.isEmpty())
                json = data.mid(at + 8, length);
            else if (type == BinChunk && bin.isEmpty())
                bin = data.mid(at + 8, length);
            at += 8 + ((length + 3) & ~qint64(3));
        }
    } else {
        json = data;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (!document.isObject())
        return fail(GltfModelTexts::tr("The model is not a glTF file: %1").arg(parseError.errorString()));
    const QJsonObject root = document.object();
    if (!root.value(QLatin1String("asset"))
             .toObject()
             .value(QLatin1String("version"))
             .toString()
             .startsWith(QLatin1Char('2')))
        return fail(GltfModelTexts::tr("Only glTF 2.0 models can be shown."));
    const QJsonArray required = root.value(QLatin1String("extensionsRequired")).toArray();
    if (!required.isEmpty())
        return fail(
            GltfModelTexts::tr("The model needs %1, which the preview cannot read.").arg(required.at(0).toString()));

    QList<QByteArray> buffers;
    const QJsonArray bufferList = root.value(QLatin1String("buffers")).toArray();
    for (qsizetype i = 0; i < bufferList.size(); ++i) {
        const QJsonObject buffer = bufferList.at(i).toObject();
        const QString uri = buffer.value(QLatin1String("uri")).toString();
        QByteArray bytes;
        if (uri.isEmpty() && glb && i == 0) {
            bytes = bin;
        } else if (uri.startsWith(QLatin1String("data:"))) {
            bytes = QByteArray::fromBase64(uri.section(QLatin1Char(','), 1).toLatin1());
        } else if (const QString file = localFile(folder, uri); !file.isEmpty()) {
            QFile f(file);
            if (!f.open(QIODevice::ReadOnly))
                return fail(
                    GltfModelTexts::tr("Cannot read %1: %2").arg(QDir::toNativeSeparators(file), f.errorString()));
            bytes = f.read(std::clamp(buffer.value(QLatin1String("byteLength")).toInteger(0), qint64(0), MaxFileSize));
        }
        buffers << bytes;
    }
    Reader reader(root, buffers, folder);

    QHash<int, std::size_t> partOf;
    auto partFor = [&](int material) -> Part& {
        if (const auto it = partOf.constFind(material); it != partOf.cend())
            return m_parts[*it];
        Part part;
        const QJsonObject m = reader.item("materials", material);
        const QJsonObject pbr = m.value(QLatin1String("pbrMetallicRoughness")).toObject();
        const QJsonArray factor = pbr.value(QLatin1String("baseColorFactor")).toArray();
        if (factor.size() == 4)
            part.color = QColor::fromRgbF(float(factor.at(0).toDouble()), float(factor.at(1).toDouble()),
                                          float(factor.at(2).toDouble()), float(factor.at(3).toDouble()));
        if (pbr.contains(QLatin1String("baseColorTexture")))
            part.texture = reader.texture(
                pbr.value(QLatin1String("baseColorTexture")).toObject().value(QLatin1String("index")).toInt(-1));
        part.doubleSided = m.value(QLatin1String("doubleSided")).toBool();
        const QString mode = m.value(QLatin1String("alphaMode")).toString();
        if (mode == QLatin1String("MASK"))
            part.alphaCutoff = float(m.value(QLatin1String("alphaCutoff")).toDouble(0.5));
        part.blend = mode == QLatin1String("BLEND");
        partOf.insert(material, m_parts.size());
        m_parts.push_back(part);
        return m_parts.back();
    };

    // Vertices and decoded values are capped: a file of a few kilobytes can otherwise ask for gigabytes.
    qint64 vertices = 0;
    qint64 decoded = 0;
    bool tooBig = false;
    QHash<qint64, std::shared_ptr<const std::vector<float>>> decodedAccessors;
    auto values = [&](int index, int components) -> std::shared_ptr<const std::vector<float>> {
        const qint64 key = qint64(index) * 4 + components;
        if (const auto it = decodedAccessors.constFind(key); it != decodedAccessors.cend())
            return *it;
        const qint64 n = reader.count(index);
        if (n < 0)
            return nullptr;
        if (decoded + n > MaxVertices * 2) {
            tooBig = true;
            return nullptr;
        }
        std::optional<std::vector<float>> fresh = reader.floats(index, components);
        std::shared_ptr<const std::vector<float>> out;
        if (fresh) {
            out = std::make_shared<const std::vector<float>>(std::move(*fresh));
            decoded += n;
        }
        decodedAccessors.insert(key, out);
        return out;
    };

    auto addMesh = [&](int index, const QMatrix4x4& matrix) {
        const QJsonArray primitives = reader.item("meshes", index).value(QLatin1String("primitives")).toArray();
        for (const QJsonValue& value : primitives) {
            if (tooBig)
                return;
            const QJsonObject p = value.toObject();
            const QJsonObject attributes = p.value(QLatin1String("attributes")).toObject();
            const int mode = p.value(QLatin1String("mode")).toInt(4);
            const int positionIndex = attributes.value(QLatin1String("POSITION")).toInt(-1);
            const qint64 given = reader.count(
                p.contains(QLatin1String("indices")) ? p.value(QLatin1String("indices")).toInt(-1) : positionIndex);
            // A strip or a fan makes up to three vertices of each index.
            if (vertices + std::max(given, qint64(0)) * (mode == 4 ? 1 : 3) > MaxVertices) {
                tooBig = true;
                return;
            }
            const std::shared_ptr<const std::vector<float>> positions = values(positionIndex, 3);
            if (!positions)
                continue;
            const std::size_t count = positions->size() / 3;
            std::shared_ptr<const std::vector<float>> uvs;
            if (attributes.contains(QLatin1String("TEXCOORD_0")))
                uvs = values(attributes.value(QLatin1String("TEXCOORD_0")).toInt(-1), 2);
            if (uvs && uvs->size() != count * 2)
                uvs.reset();
            std::vector<quint32> order;
            if (p.contains(QLatin1String("indices"))) {
                std::optional<std::vector<quint32>> indices =
                    reader.indices(p.value(QLatin1String("indices")).toInt(-1));
                if (!indices)
                    continue;
                order = std::move(*indices);
            } else {
                order.resize(count);
                for (std::size_t i = 0; i < count; ++i)
                    order[i] = quint32(i);
            }
            Part& part = partFor(p.value(QLatin1String("material")).toInt(-1));
            const std::size_t before = part.triangles.size();
            for (quint32 i : triangles(mode, std::move(order))) {
                if (i >= count)
                    continue;
                const QVector3D at =
                    matrix.map(QVector3D((*positions)[i * 3], (*positions)[i * 3 + 1], (*positions)[i * 3 + 2]));
                Vertex v{at.x(), at.y(), at.z(), uvs ? (*uvs)[i * 2] : 0.0f, uvs ? (*uvs)[i * 2 + 1] : 0.0f};
                part.triangles.push_back(v);
            }
            // Indices out of range leave a triangle short; drop what is left over.
            part.triangles.resize(part.triangles.size() / 3 * 3);
            vertices += qint64(part.triangles.size() - std::min(before, part.triangles.size()));
        }
    };

    // glTF's nodes make trees, so a node seen before is a mistake in the file and is skipped.
    const QJsonArray nodes = root.value(QLatin1String("nodes")).toArray();
    QSet<int> visited;
    std::function<void(int, const QMatrix4x4&, int)> visit = [&](int index, const QMatrix4x4& parent, int depth) {
        if (index < 0 || index >= nodes.size() || depth > MaxDepth || visited.contains(index) || tooBig)
            return;
        visited.insert(index);
        const QJsonObject node = nodes.at(index).toObject();
        const QMatrix4x4 matrix = parent * nodeMatrix(node);
        if (node.contains(QLatin1String("mesh")))
            addMesh(node.value(QLatin1String("mesh")).toInt(-1), matrix);
        for (const QJsonValue& child : node.value(QLatin1String("children")).toArray())
            visit(child.toInt(-1), matrix, depth + 1);
    };
    const QJsonArray scenes = root.value(QLatin1String("scenes")).toArray();
    const QJsonObject scene = scenes.at(root.value(QLatin1String("scene")).toInt(0)).toObject();
    if (scene.contains(QLatin1String("nodes"))) {
        for (const QJsonValue& node : scene.value(QLatin1String("nodes")).toArray())
            visit(node.toInt(-1), QMatrix4x4(), 0);
    } else {
        QSet<int> children;
        for (const QJsonValue& node : nodes) {
            for (const QJsonValue& child : node.toObject().value(QLatin1String("children")).toArray())
                children.insert(child.toInt(-1));
        }
        for (int i = 0; i < nodes.size(); ++i) {
            if (!children.contains(i))
                visit(i, QMatrix4x4(), 0);
        }
    }
    if (tooBig) {
        m_parts.clear();
        return fail(GltfModelTexts::tr("The model is too big to show here: it has more than %1 vertices.")
                        .arg(QLocale().toString(MaxVertices)));
    }
    std::erase_if(m_parts, [](const Part& part) { return part.triangles.empty(); });
    m_textures = reader.takeTextures();
    if (m_parts.empty())
        return fail(GltfModelTexts::tr("The model has no triangles to show."));

    constexpr float inf = std::numeric_limits<float>::infinity();
    m_minimum = QVector3D(inf, inf, inf);
    m_maximum = QVector3D(-inf, -inf, -inf);
    for (const Part& part : m_parts) {
        for (const Vertex& v : part.triangles) {
            m_minimum =
                QVector3D(std::min(m_minimum.x(), v.x), std::min(m_minimum.y(), v.y), std::min(m_minimum.z(), v.z));
            m_maximum =
                QVector3D(std::max(m_maximum.x(), v.x), std::max(m_maximum.y(), v.y), std::max(m_maximum.z(), v.z));
        }
    }
    return true;
}

int GltfModel::triangleCount() const
{
    std::size_t count = 0;
    for (const Part& part : m_parts)
        count += part.triangles.size() / 3;
    return int(count);
}

} // namespace OFS
