#pragma once

#include "core/CoreExport.h"

#include <QColor>
#include <QImage>
#include <QList>
#include <QMatrix4x4>
#include <QString>
#include <QVector3D>

#include <vector>

namespace OFS {

// Animations, skins and morph targets are left out, so the model shows its rest pose.
class OFS_CORE_EXPORT GltfModel
{
public:
    struct Vertex
    {
        float x = 0;
        float y = 0;
        float z = 0;
        float u = 0;
        float v = 0;
    };

    struct Part
    {
        std::vector<Vertex> triangles; // three vertices each
        QColor color = Qt::white;
        int texture = -1; // in textures()
        bool doubleSided = false;
        float alphaCutoff = -1; // for a MASK material
        bool blend = false;
    };

    // How Ikemen GO shows a stage's model: [Model] offset and scale, seen with [Camera] fov, near and far.
    struct OFS_CORE_EXPORT Placement
    {
        QVector3D offset;
        QVector3D scale{1, 1, 1};
        float fov = 40;
        float nearPlane = 0.1f;
        float farPlane = 10000;

        static Placement fromStage(const QString& stageText);
        QMatrix4x4 model() const;
        QMatrix4x4 projection(float aspect) const;
    };

    bool load(const QString& path, QString* error = nullptr);
    // Files the model names are read from folder.
    bool load(const QByteArray& data, const QString& folder, QString* error = nullptr);

    const std::vector<Part>& parts() const { return m_parts; }
    const QList<QImage>& textures() const { return m_textures; }
    QVector3D minimum() const { return m_minimum; }
    QVector3D maximum() const { return m_maximum; }
    int triangleCount() const;
    bool isEmpty() const { return m_parts.empty(); }

private:
    std::vector<Part> m_parts;
    QList<QImage> m_textures;
    QVector3D m_minimum;
    QVector3D m_maximum;
};

} // namespace OFS
