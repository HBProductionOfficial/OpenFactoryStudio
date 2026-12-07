#include "core/bg/GltfModel.h"

#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

using namespace OFS;

namespace {

QByteArray floats(std::initializer_list<float> values)
{
    QByteArray out;
    for (float f : values)
        out.append(reinterpret_cast<const char*>(&f), sizeof f);
    return out;
}

QByteArray shorts(std::initializer_list<quint16> values)
{
    QByteArray out;
    for (quint16 v : values)
        out.append(reinterpret_cast<const char*>(&v), sizeof v);
    return out;
}

QByteArray png(QColor color)
{
    QImage image(2, 2, QImage::Format_RGBA8888);
    image.fill(color);
    QByteArray out;
    QBuffer buffer(&out);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return out;
}

struct Square
{
    QByteArray bin;
    QJsonObject root;

    Square()
    {
        const QByteArray positions = floats({0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0});
        const QByteArray uvs = floats({0, 1, 1, 1, 1, 0, 0, 0});
        const QByteArray indices = shorts({0, 1, 2, 0, 2, 3});
        const QByteArray image = png(Qt::red);
        bin = positions + uvs + indices + image;
        while (bin.size() % 4)
            bin.append('\0');
        auto view = [](qsizetype offset, qsizetype length) {
            return QJsonObject{{"buffer", 0}, {"byteOffset", offset}, {"byteLength", length}};
        };
        const qsizetype uvAt = positions.size();
        const qsizetype indexAt = uvAt + uvs.size();
        const qsizetype imageAt = indexAt + indices.size();
        root = QJsonObject{
            {"asset", QJsonObject{{"version", "2.0"}}},
            {"scene", 0},
            {"scenes", QJsonArray{QJsonObject{{"nodes", QJsonArray{0}}}}},
            {"nodes", QJsonArray{QJsonObject{{"translation", QJsonArray{10, 0, 0}}, {"children", QJsonArray{1}}},
                                 QJsonObject{{"scale", QJsonArray{2, 2, 2}}, {"mesh", 0}}}},
            {"meshes",
             QJsonArray{QJsonObject{
                 {"primitives", QJsonArray{QJsonObject{{"attributes", QJsonObject{{"POSITION", 0}, {"TEXCOORD_0", 1}}},
                                                       {"indices", 2},
                                                       {"material", 0}}}}}}},
            {"materials", QJsonArray{QJsonObject{
                              {"pbrMetallicRoughness", QJsonObject{{"baseColorFactor", QJsonArray{1, 1, 1, 0.5}},
                                                                   {"baseColorTexture", QJsonObject{{"index", 0}}}}},
                              {"alphaMode", "MASK"},
                              {"doubleSided", true}}}},
            {"textures", QJsonArray{QJsonObject{{"source", 0}}}},
            {"images", QJsonArray{QJsonObject{{"bufferView", 3}, {"mimeType", "image/png"}}}},
            {"bufferViews", QJsonArray{view(0, positions.size()), view(uvAt, uvs.size()), view(indexAt, indices.size()),
                                       view(imageAt, image.size())}},
            {"accessors",
             QJsonArray{QJsonObject{{"bufferView", 0}, {"componentType", 5126}, {"count", 4}, {"type", "VEC3"}},
                        QJsonObject{{"bufferView", 1}, {"componentType", 5126}, {"count", 4}, {"type", "VEC2"}},
                        QJsonObject{{"bufferView", 2}, {"componentType", 5123}, {"count", 6}, {"type", "SCALAR"}}}},
            {"buffers", QJsonArray{QJsonObject{{"byteLength", bin.size()}}}},
        };
    }

    QByteArray glb() const
    {
        QByteArray json = QJsonDocument(root).toJson(QJsonDocument::Compact);
        while (json.size() % 4)
            json.append(' ');
        auto word = [](quint32 v) {
            QByteArray out(4, '\0');
            qToLittleEndian(v, out.data());
            return out;
        };
        const QByteArray body =
            word(quint32(json.size())) + word(0x4E4F534A) + json + word(quint32(bin.size())) + word(0x004E4942) + bin;
        return word(0x46546C67) + word(2) + word(quint32(12 + body.size())) + body;
    }

    QByteArray gltf() const
    {
        QJsonObject copy = root;
        copy["buffers"] = QJsonArray{QJsonObject{
            {"byteLength", bin.size()},
            {"uri", QString("data:application/octet-stream;base64," + QString::fromLatin1(bin.toBase64()))}}};
        return QJsonDocument(copy).toJson();
    }
};

} // namespace

class GltfModelTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void binaryModel()
    {
        GltfModel model;
        QString error;
        QVERIFY2(model.load(Square().glb(), QString(), &error), qPrintable(error));
        QCOMPARE(model.triangleCount(), 2);
        QCOMPARE(model.parts().size(), std::size_t(1));
        const GltfModel::Part& part = model.parts().front();
        // The child's scale, then the parent's move.
        QCOMPARE(part.triangles[2].x, 12.0f);
        QCOMPARE(part.triangles[2].y, 2.0f);
        QCOMPARE(part.triangles[0].u, 0.0f);
        QCOMPARE(part.triangles[0].v, 1.0f);
        QCOMPARE(model.minimum(), QVector3D(10, 0, 0));
        QCOMPARE(model.maximum(), QVector3D(12, 2, 0));
        QCOMPARE(part.color.alpha(), 128);
        QCOMPARE(part.alphaCutoff, 0.5f);
        QVERIFY(part.doubleSided);
        QCOMPARE(part.texture, 0);
        QCOMPARE(model.textures().size(), qsizetype(1));
        QCOMPARE(model.textures().front().pixelColor(0, 0), QColor(Qt::red));
    }

    void textModel()
    {
        QTemporaryDir dir;
        QFile file(dir.filePath("square.gltf"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(Square().gltf());
        file.close();
        GltfModel model;
        QString error;
        QVERIFY2(model.load(file.fileName(), &error), qPrintable(error));
        QCOMPARE(model.triangleCount(), 2);

        Square square;
        QFile bin(dir.filePath("square.bin"));
        QVERIFY(bin.open(QIODevice::WriteOnly));
        bin.write(square.bin);
        bin.close();
        QJsonObject root = square.root;
        root["buffers"] = QJsonArray{QJsonObject{{"byteLength", square.bin.size()}, {"uri", "square.bin"}}};
        GltfModel external;
        QVERIFY2(external.load(QJsonDocument(root).toJson(), dir.path(), &error), qPrintable(error));
        QCOMPARE(external.triangleCount(), 2);
        // Absolute paths and other computers are not read.
        root["buffers"] = QJsonArray{QJsonObject{{"byteLength", 4}, {"uri", "//server/share/x.bin"}}};
        QVERIFY(!external.load(QJsonDocument(root).toJson(), dir.path(), &error));
    }

    void strips()
    {
        Square square;
        QJsonObject mesh = square.root["meshes"].toArray().at(0).toObject();
        QJsonObject primitive = mesh["primitives"].toArray().at(0).toObject();
        primitive.remove("indices");
        primitive["mode"] = 5; // a strip of four points: two triangles
        mesh["primitives"] = QJsonArray{primitive};
        square.root["meshes"] = QJsonArray{mesh};
        GltfModel model;
        QVERIFY(model.load(square.glb(), QString()));
        QCOMPARE(model.triangleCount(), 2);
        primitive["mode"] = 1; // lines
        mesh["primitives"] = QJsonArray{primitive};
        square.root["meshes"] = QJsonArray{mesh};
        QString error;
        QVERIFY(!model.load(square.glb(), QString(), &error));
        QCOMPARE(error, QStringLiteral("The model has no triangles to show."));
    }

    void brokenFiles()
    {
        GltfModel model;
        QString error;
        QVERIFY(!model.load(QByteArray("not a model"), QString(), &error));
        QVERIFY(!model.load(Square().glb().left(100), QString(), &error));
        QCOMPARE(error, QStringLiteral("The model file is cut short."));

        Square old;
        old.root["asset"] = QJsonObject{{"version", "1.0"}};
        QVERIFY(!model.load(old.glb(), QString(), &error));
        QCOMPARE(error, QStringLiteral("Only glTF 2.0 models can be shown."));
        Square compressed;
        compressed.root["extensionsRequired"] = QJsonArray{"KHR_draco_mesh_compression"};
        QVERIFY(!model.load(compressed.glb(), QString(), &error));
        QVERIFY(error.contains("KHR_draco_mesh_compression"));

        Square big;
        QJsonArray accessors = big.root["accessors"].toArray();
        QJsonObject positions = accessors.at(0).toObject();
        positions["count"] = 2000000000;
        accessors[0] = positions;
        big.root["accessors"] = accessors;
        QVERIFY(!model.load(big.glb(), QString(), &error));
        Square loop;
        QJsonArray nodes = loop.root["nodes"].toArray();
        QJsonObject child = nodes.at(1).toObject();
        child["children"] = QJsonArray{1};
        nodes[1] = child;
        loop.root["nodes"] = nodes;
        QVERIFY(model.load(loop.glb(), QString(), &error));
        QCOMPARE(model.triangleCount(), 2); // the node it reaches again is skipped
    }

    void hostileFiles()
    {
        GltfModel model;
        QString error;
        // A node listed twice by each of 60 nodes would mean 2^60 visits. Each node counts once.
        Square doubled;
        QJsonArray nodes;
        for (int i = 0; i < 60; ++i)
            nodes << QJsonObject{{"children", QJsonArray{i + 1, i + 1}}};
        nodes << QJsonObject{{"mesh", 0}};
        doubled.root["nodes"] = nodes;
        QElapsedTimer clock;
        clock.start();
        QVERIFY(model.load(doubled.glb(), QString(), &error));
        QCOMPARE(model.triangleCount(), 2);
        QVERIFY(clock.elapsed() < 5000);

        Square huge;
        QJsonArray accessors = huge.root["accessors"].toArray();
        accessors << QJsonObject{{"componentType", 5125}, {"count", 4200000}, {"type", "SCALAR"}};
        huge.root["accessors"] = accessors;
        QJsonArray primitives;
        for (int i = 0; i < 100; ++i)
            primitives << QJsonObject{{"attributes", QJsonObject{{"POSITION", 0}}}, {"indices", 3}};
        huge.root["meshes"] = QJsonArray{QJsonObject{{"primitives", primitives}}};
        QVERIFY(!model.load(huge.glb(), QString(), &error));
        QVERIFY2(error.contains("too big"), qPrintable(error));
        QVERIFY(model.isEmpty());

        // Files outside the model's folder are not read, and a file is read only as far as the model says.
        QTemporaryDir dir;
        QDir(dir.path()).mkdir("model");
        Square square;
        QFile outside(dir.filePath("outside.bin"));
        QVERIFY(outside.open(QIODevice::WriteOnly));
        outside.write(square.bin);
        outside.close();
        QJsonObject root = square.root;
        root["buffers"] = QJsonArray{QJsonObject{{"byteLength", square.bin.size()}, {"uri", "../outside.bin"}}};
        QVERIFY(!model.load(QJsonDocument(root).toJson(), dir.filePath("model"), &error));
        QFile inside(dir.filePath("model/square.bin"));
        QVERIFY(inside.open(QIODevice::WriteOnly));
        inside.write(square.bin + QByteArray(1000, 'x'));
        inside.close();
        root["buffers"] = QJsonArray{QJsonObject{{"byteLength", square.bin.size()}, {"uri", "square.bin"}}};
        QVERIFY2(model.load(QJsonDocument(root).toJson(), dir.filePath("model"), &error), qPrintable(error));
        QCOMPARE(model.triangleCount(), 2);
    }

    void placement()
    {
        const GltfModel::Placement p = GltfModel::Placement::fromStage(
            "[Camera]\nstartx = 0\nfov = 30 ; field of view\n[BGdef]\nmodel = stage3d.glb\n"
            "[Model]\noffset = 0,-0.2,-0.9\nscale = 0.05, 0.05, 0.05\n");
        QCOMPARE(p.fov, 30.0f);
        QCOMPARE(p.nearPlane, 0.1f);
        QCOMPARE(p.offset, QVector3D(0, -0.2f, -0.9f));
        QCOMPARE(p.scale, QVector3D(0.05f, 0.05f, 0.05f));
        QCOMPARE(p.model().map(QVector3D(20, 0, 0)), QVector3D(1, -0.2f, -0.9f));
        QCOMPARE(GltfModel::Placement::fromStage(QString()).fov, 40.0f);
    }

    void ikemenStage()
    {
        const QString dir = qEnvironmentVariable("OFS_IKEMEN_DIR");
        if (dir.isEmpty())
            QSKIP("OFS_IKEMEN_DIR is not set");
        GltfModel model;
        QString error;
        QVERIFY2(model.load(QDir(dir).filePath("stages/stage3d.glb"), &error), qPrintable(error));
        QCOMPARE(model.triangleCount(), 7352);
        QCOMPARE(model.textures().size(), qsizetype(2));
    }
};

QTEST_GUILESS_MAIN(GltfModelTest)
#include "GltfModelTest.moc"
