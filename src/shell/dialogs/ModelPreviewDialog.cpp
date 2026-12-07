#include "shell/dialogs/ModelPreviewDialog.h"

#include "core/widgets/RenderSurface.h"

#include <QApplication>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QOpenGLBuffer>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLTexture>
#include <QOpenGLWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <functional>
#include <limits>
#include <memory>
#include <vector>

namespace OFS {

namespace {

// Unlit, like the unlit materials Ikemen GO stages use: the material's color times its texture.
const char* const kVertexShader = R"(
attribute vec3 position;
attribute vec2 uv;
uniform mat4 matrix;
varying vec2 texel;
void main()
{
    texel = uv;
    gl_Position = matrix * vec4(position, 1.0);
}
)";

const char* const kFragmentShader = R"(
uniform sampler2D image;
uniform vec4 color;
uniform bool textured;
uniform float cutoff;
varying vec2 texel;
void main()
{
    vec4 c = color;
    if (textured)
        c *= texture2D(image, texel);
    if (c.a < cutoff)
        discard;
    gl_FragColor = c;
}
)";

} // namespace

class ModelView : public QOpenGLWidget, protected QOpenGLFunctions
{
public:
    ModelView(std::shared_ptr<const GltfModel> model, const GltfModel::Placement& placement, QWidget* parent)
        : QOpenGLWidget(parent)
        , m_model(std::move(model))
        , m_placement(placement)
    {
        setMinimumSize(320, 200);
    }

    ~ModelView() override
    {
        // Everything made with OpenGL goes while its context is current.
        makeCurrent();
        m_buffers.clear();
        m_counts.clear();
        m_textures.clear();
        m_program.reset();
        doneCurrent();
    }

    void setEngineView(bool engineView)
    {
        m_engineView = engineView;
        update();
    }
    bool engineView() const { return m_engineView; }
    std::function<void()> failed;

protected:
    void initializeGL() override
    {
        // Qt calls this again with a new context when the view moves to another window.
        m_buffers.clear();
        m_counts.clear();
        m_textures.clear();
        initializeOpenGLFunctions();
        m_program = std::make_unique<QOpenGLShaderProgram>();
        m_program->bindAttributeLocation("position", 0);
        m_program->bindAttributeLocation("uv", 1);
        if (!m_program->addShaderFromSourceCode(QOpenGLShader::Vertex, kVertexShader) ||
            !m_program->addShaderFromSourceCode(QOpenGLShader::Fragment, kFragmentShader) || !m_program->link()) {
            if (failed)
                failed();
            return;
        }
        for (const GltfModel::Part& part : m_model->parts()) {
            auto buffer = std::make_unique<QOpenGLBuffer>(QOpenGLBuffer::VertexBuffer);
            buffer->create();
            buffer->bind();
            const std::size_t bytes = part.triangles.size() * sizeof(GltfModel::Vertex);
            // The reader keeps models far below this, but a part OpenGL cannot take is left out.
            const bool fits = bytes <= std::size_t(std::numeric_limits<int>::max());
            if (fits)
                buffer->allocate(part.triangles.data(), int(bytes));
            buffer->release();
            m_buffers.push_back(std::move(buffer));
            m_counts.push_back(fits ? int(part.triangles.size()) : 0);
        }
        for (const QImage& image : m_model->textures()) {
            auto texture = std::make_unique<QOpenGLTexture>(image.convertToFormat(QImage::Format_RGBA8888));
            texture->setMinificationFilter(QOpenGLTexture::LinearMipMapLinear);
            texture->setMagnificationFilter(QOpenGLTexture::Linear);
            texture->setWrapMode(QOpenGLTexture::Repeat);
            m_textures.push_back(std::move(texture));
        }
    }

    void paintGL() override
    {
        const QColor background = palette().color(QPalette::Window);
        glClearColor(background.redF(), background.greenF(), background.blueF(), 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (!m_program || !m_program->isLinked())
            return;
        glEnable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        m_program->bind();
        m_program->setUniformValue("matrix", matrix());
        m_program->setUniformValue("image", 0);
        const std::vector<GltfModel::Part>& parts = m_model->parts();
        // See-through parts go last, over what is behind them.
        for (bool blend : {false, true}) {
            if (blend) {
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                glDepthMask(GL_FALSE);
            }
            for (std::size_t i = 0; i < parts.size(); ++i) {
                const GltfModel::Part& part = parts[i];
                if (part.blend != blend || i >= m_counts.size() || m_counts[i] == 0)
                    continue;
                QOpenGLTexture* texture = part.texture >= 0 && std::size_t(part.texture) < m_textures.size()
                                              ? m_textures[std::size_t(part.texture)].get()
                                              : nullptr;
                if (texture)
                    texture->bind(0);
                m_program->setUniformValue("textured", texture != nullptr);
                m_program->setUniformValue("color", part.color);
                m_program->setUniformValue("cutoff", part.alphaCutoff);
                m_buffers[i]->bind();
                m_program->enableAttributeArray(0);
                m_program->enableAttributeArray(1);
                m_program->setAttributeBuffer(0, GL_FLOAT, 0, 3, int(sizeof(GltfModel::Vertex)));
                m_program->setAttributeBuffer(1, GL_FLOAT, int(3 * sizeof(float)), 2, int(sizeof(GltfModel::Vertex)));
                glDrawArrays(GL_TRIANGLES, 0, m_counts[i]);
                m_buffers[i]->release();
                if (texture)
                    texture->release(0);
            }
        }
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
        m_program->release();
    }

    void mousePressEvent(QMouseEvent* event) override { m_last = event->position().toPoint(); }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (m_engineView || !(event->buttons() & Qt::LeftButton))
            return;
        const QPoint at = event->position().toPoint();
        m_yaw += float(at.x() - m_last.x()) * 0.4f;
        m_pitch = std::clamp(m_pitch + float(at.y() - m_last.y()) * 0.4f, -89.0f, 89.0f);
        m_last = at;
        update();
    }

    void wheelEvent(QWheelEvent* event) override
    {
        if (m_engineView)
            return;
        m_zoom = std::clamp(m_zoom * (event->angleDelta().y() > 0 ? 1.15f : 1 / 1.15f), 0.05f, 50.0f);
        update();
    }

private:
    QMatrix4x4 matrix() const
    {
        const QMatrix4x4 model = m_placement.model();
        const float aspect = height() > 0 ? float(width()) / float(height()) : 1.0f;
        if (m_engineView)
            return m_placement.projection(aspect) * model;
        const QVector3D low = m_model->minimum();
        const QVector3D high = m_model->maximum();
        QVector3D first = model.map(low);
        QVector3D last = first;
        for (int corner = 0; corner < 8; ++corner) {
            const QVector3D p = model.map(QVector3D(corner & 1 ? high.x() : low.x(), corner & 2 ? high.y() : low.y(),
                                                    corner & 4 ? high.z() : low.z()));
            first = QVector3D(std::min(first.x(), p.x()), std::min(first.y(), p.y()), std::min(first.z(), p.z()));
            last = QVector3D(std::max(last.x(), p.x()), std::max(last.y(), p.y()), std::max(last.z(), p.z()));
        }
        const QVector3D center = (first + last) / 2;
        const float radius = std::max((last - first).length() / 2, 0.001f);
        const float distance = radius * 2.5f / m_zoom;
        QMatrix4x4 projection;
        projection.perspective(45, aspect, std::max(distance - radius * 2, distance * 0.001f), distance + radius * 2);
        QMatrix4x4 view;
        view.translate(0, 0, -distance);
        view.rotate(m_pitch, 1, 0, 0);
        view.rotate(m_yaw, 0, 1, 0);
        view.translate(-center);
        return projection * view * model;
    }

    std::shared_ptr<const GltfModel> m_model;
    GltfModel::Placement m_placement;
    std::unique_ptr<QOpenGLShaderProgram> m_program;
    std::vector<std::unique_ptr<QOpenGLBuffer>> m_buffers;
    std::vector<int> m_counts;
    std::vector<std::unique_ptr<QOpenGLTexture>> m_textures;
    bool m_engineView = true;
    float m_yaw = 0;
    float m_pitch = 20;
    float m_zoom = 1;
    QPoint m_last;
};

ModelPreviewDialog::ModelPreviewDialog(const QString& modelFile, const GltfModel::Placement& placement, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("3D model - %1").arg(QFileInfo(modelFile).fileName()));
    auto model = std::make_shared<GltfModel>();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool loaded = model->load(modelFile, &m_error);
    QApplication::restoreOverrideCursor();
    auto* layout = new QVBoxLayout(this);
    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("modelStatus"));
    m_status->setWordWrap(true);
    layout->addWidget(m_status);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    if (loaded && Rendering::openGLFailed()) {
        m_error = tr("The 3D view needs OpenGL, which did not work when the program started.");
    } else if (loaded) {
        m_model = model;
    }
    if (!m_model) {
        m_status->setText(m_error);
        layout->addStretch();
        layout->addWidget(buttons);
        return;
    }
    const QLocale locale;
    m_status->setText(tr("%1 triangles, %2 textures. Animations are not played.")
                          .arg(locale.toString(model->triangleCount()))
                          .arg(model->textures().size()));
    m_view = new ModelView(m_model, placement, this);
    m_view->setObjectName(QStringLiteral("modelView"));
    m_view->failed = [this] {
        m_status->setText(tr("The 3D view needs OpenGL 2.0."));
    };
    layout->addWidget(m_view, 1);
    auto* row = new QHBoxLayout;
    auto* engine = new QRadioButton(tr("Engine's view when a round starts"), this);
    engine->setObjectName(QStringLiteral("engineView"));
    auto* free = new QRadioButton(tr("Free view: drag to turn it, wheel to zoom"), this);
    free->setObjectName(QStringLiteral("freeView"));
    engine->setChecked(true);
    connect(engine, &QRadioButton::toggled, this, [this](bool on) { setEngineView(on); });
    row->addWidget(engine);
    row->addWidget(free);
    row->addStretch();
    row->addWidget(buttons);
    layout->addLayout(row);
    resize(900, 600);
}

ModelPreviewDialog::~ModelPreviewDialog() = default;

void ModelPreviewDialog::setEngineView(bool engineView)
{
    if (m_view)
        m_view->setEngineView(engineView);
}

} // namespace OFS
