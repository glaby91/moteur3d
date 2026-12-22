#include <QAction>
#include <QApplication>
#include <QHash>
#include <QKeySequence>
#include <QLineEdit>
#include <QIcon>
#include <QSet>
#include <QStringList>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QColorDialog>
#include <QCheckBox>
#include <QFutureWatcher>
#include <QPixmap>
#include <QPen>
#include <QPainter>
#include <QElapsedTimer>
#include <QSizePolicy>
#include <QSpinBox>
#include <QTabWidget>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include "moteur3d_v17_render.h"
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLabel>
#include <QMainWindow>
#include <QMessageBox>
#include <QMenu>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStatusBar>
#include <QTreeWidget>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>
#include <QWheelEvent>
#include <QVector>
#include <functional>
#include <algorithm>
#include <array>
#include <utility>
#include <cmath>

namespace {
struct ResourceDocument {
    QString sector;
    QString kind;
    QString relativePath;
    QJsonObject data;
    bool modified = false;
};

struct InstanceLocation {
    int resource = -1;
    int index = -1;
};

QString arrayKeyForKind(const QString& kind) {
    if (kind == QStringLiteral("geometry")) return QStringLiteral("meshes");
    if (kind == QStringLiteral("instances")) return QStringLiteral("instances");
    if (kind == QStringLiteral("materials")) return QStringLiteral("materials");
    if (kind == QStringLiteral("pbr")) return QStringLiteral("sets");
    if (kind == QStringLiteral("lighting")) return QStringLiteral("lights");
    if (kind == QStringLiteral("cameras")) return QStringLiteral("cameras");
    return {};
}

enum class PreviewMode { Triangles = 0, Color = 1, Textured = 2 };

struct PreviewSettings {
    PreviewMode mode = PreviewMode::Textured;
    QString selectedObjectId;
    bool isolateSelected = false;
    float orbitYaw = 0.0f;
    float orbitPitch = 0.0f;
    float zoom = 1.0f;
};

struct PreviewOutcome {
    quint64 generation = 0;
    QImage image;
    QString renderer;
    QString viewDescription;
    QString error;
    double milliseconds = 0.0;
};

class PreviewCanvas final : public QWidget {
public:
    using OrbitHandler = std::function<void(int, int)>;
    using ZoomHandler = std::function<void(float)>;

    explicit PreviewCanvas(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumSize(520, 300);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setCursor(Qt::OpenHandCursor);
        setFocusPolicy(Qt::StrongFocus);
    }
    void setImage(QImage image) { image_ = std::move(image); update(); }
    void setPlaceholder(QString text) { placeholder_ = std::move(text); image_ = {}; update(); }
    void setOrbitHandler(OrbitHandler handler) { orbitHandler_ = std::move(handler); }
    void setZoomHandler(ZoomHandler handler) { zoomHandler_ = std::move(handler); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(7, 11, 16));
        if (image_.isNull()) {
            const qreal horizon = height() * 0.39;
            const qreal centerX = width() * 0.5;
            painter.setRenderHint(QPainter::Antialiasing, true);
            painter.setPen(QPen(QColor(48, 62, 74), 1.0));
            for (int i = -18; i <= 18; ++i) {
                const qreal x = centerX + qreal(i) * width() / 18.0;
                painter.drawLine(QPointF(centerX, horizon), QPointF(x, height()));
            }
            for (int row = 1; row <= 13; ++row) {
                const qreal t = qreal(row) / 13.0;
                const qreal y = horizon + (height() - horizon) * t * t;
                painter.drawLine(QPointF(0, y), QPointF(width(), y));
            }
            painter.setPen(QPen(QColor(171, 71, 72, 180), 1.4));
            painter.drawLine(QPointF(centerX, horizon), QPointF(width() * 0.93, height() * 0.82));
            painter.setPen(QPen(QColor(82, 150, 112, 180), 1.4));
            painter.drawLine(QPointF(centerX, horizon), QPointF(width() * 0.08, height() * 0.78));
            painter.setPen(QColor(160, 177, 191));
            painter.drawText(rect().adjusted(28, 20, -28, -20),
                             Qt::AlignCenter | Qt::TextWordWrap,
                             placeholder_.isEmpty()
                                 ? QStringLiteral("Grille 3D · créez une scène ou ouvrez un projet")
                                 : placeholder_);
            return;
        }
        QSize target = image_.size();
        target.scale(size(), Qt::KeepAspectRatio);
        const QRect destination(QPoint((width() - target.width()) / 2,
                                       (height() - target.height()) / 2), target);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(destination, image_);
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            dragging_ = true;
            lastMouse_ = event->position().toPoint();
            setCursor(Qt::ClosedHandCursor);
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (dragging_) {
            const QPoint current = event->position().toPoint();
            const QPoint delta = current - lastMouse_;
            lastMouse_ = current;
            if (orbitHandler_ && (!delta.isNull()))
                orbitHandler_(delta.x(), delta.y());
            event->accept();
            return;
        }
        QWidget::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && dragging_) {
            dragging_ = false;
            setCursor(Qt::OpenHandCursor);
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }
    void wheelEvent(QWheelEvent* event) override {
        if (zoomHandler_) zoomHandler_(float(event->angleDelta().y()) / 120.0f);
        event->accept();
    }
private:
    QImage image_;
    QString placeholder_;
    QPoint lastMouse_;
    bool dragging_ = false;
    OrbitHandler orbitHandler_;
    ZoomHandler zoomHandler_;
};

void flattenMaterialTextures(m3d::Scene& scene) {
    for (auto& material : scene.mat) {
        uint32_t color = 0x00808080u;
        if (!material.colorMip.empty() && !material.colorMip.back().p.empty())
            color = material.colorMip.back().p.front();

        const uint8_t red = uint8_t((color >> 16) & 0xffu);
        const uint8_t green = uint8_t((color >> 8) & 0xffu);
        const uint8_t blue = uint8_t(color & 0xffu);
        const uint16_t color565 = uint16_t(((uint16_t(red) >> 3) << 11) |
                                           ((uint16_t(green) >> 2) << 5) |
                                           (uint16_t(blue) >> 3));

        for (auto& level : material.colorMip)
            std::fill(level.p.begin(), level.p.end(), color);
        for (auto& level : material.mip)
            std::fill(level.p.begin(), level.p.end(), color565);
        for (auto& level : material.normalMip)
            std::fill(level.p.begin(), level.p.end(), uint16_t(0x841fu));

        if (!material.roughnessMip.empty() && !material.roughnessMip.back().p.empty()) {
            const uint16_t roughness = material.roughnessMip.back().p.front();
            for (auto& level : material.roughnessMip)
                std::fill(level.p.begin(), level.p.end(), roughness);
        }
    }
}

QImage renderWireframePreview(const m3d::v16::Runtime& runtime,
                              const m3d::v16::CameraPreset& pose,
                              int width, int height) {
    QImage image(width, height, QImage::Format_ARGB32);
    if (image.isNull()) return {};
    image.fill(QColor(15, 22, 30));
    const auto camera = m3d::v16::makeCamera(pose, width, height);
    if (camera.tanHalf <= 0.0f || camera.aspect <= 0.0f) return image;

    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing, true);
        for (const auto& triangle : runtime.renderScene.obj) {
            if (triangle.kind != m3d::Kind::Triangle) continue;
            const m3d::V vertices[] = {triangle.a, triangle.b, triangle.c};
            QPointF points[3];
            bool visible = true;
            for (int corner = 0; corner < 3; ++corner) {
                const m3d::V relative = vertices[corner] - camera.eye;
                const float depth = m3d::dot(relative, camera.f);
                if (depth <= 0.025f) { visible = false; break; }
                const float nx = m3d::dot(relative, camera.r) /
                    (depth * camera.tanHalf * camera.aspect);
                const float ny = m3d::dot(relative, camera.u) /
                    (depth * camera.tanHalf);
                const float x = (nx * 0.5f + 0.5f) * float(width);
                const float y = (0.5f - ny * 0.5f) * float(height);
                if (!std::isfinite(x) || !std::isfinite(y)) { visible = false; break; }
                points[corner] = QPointF(x, y);
            }
            if (!visible) continue;
            const qreal left = std::min({points[0].x(), points[1].x(), points[2].x()});
            const qreal right = std::max({points[0].x(), points[1].x(), points[2].x()});
            const qreal top = std::min({points[0].y(), points[1].y(), points[2].y()});
            const qreal bottom = std::max({points[0].y(), points[1].y(), points[2].y()});
            if (right < -2 || left > width + 2 || bottom < -2 || top > height + 2) continue;

            QColor line(135, 205, 235, 210);
            const size_t materialIndex = size_t(triangle.mat);
            if (materialIndex < runtime.renderScene.mat.size()) {
                const auto& material = runtime.renderScene.mat[materialIndex];
                if (!material.colorMip.empty() && !material.colorMip.front().p.empty()) {
                    const uint32_t color = material.colorMip.front().p.front();
                    line = QColor((color >> 16) & 0xffu, (color >> 8) & 0xffu,
                                  color & 0xffu).lighter(140);
                    line.setAlpha(220);
                }
            }
            painter.setPen(QPen(line, 0.7));
            painter.drawLine(points[0], points[1]);
            painter.drawLine(points[1], points[2]);
            painter.drawLine(points[2], points[0]);
        }
    }
    return image;
}

PreviewOutcome renderScenePreview(m3d::v16::SceneDatabase database,
                                  quint64 generation, QSize requestedSize,
                                  const PreviewSettings& settings) {
    PreviewOutcome outcome;
    outcome.generation = generation;
    QElapsedTimer timer;
    timer.start();

    if (settings.isolateSelected) {
        bool selectedFound = false;
        for (auto& sector : database.sectors) {
            auto instances = sector.resources.value(QStringLiteral("instances"));
            for (auto& resource : instances) {
                QJsonArray filtered;
                for (const auto& value : resource.data.value(QStringLiteral("instances")).toArray()) {
                    const QJsonObject object = value.toObject();
                    if (object.value(QStringLiteral("id")).toString() == settings.selectedObjectId) {
                        filtered.append(value);
                        selectedFound = true;
                    }
                }
                resource.data.insert(QStringLiteral("instances"), filtered);
            }
            if (!instances.isEmpty())
                sector.resources.insert(QStringLiteral("instances"), instances);

            auto lighting = sector.resources.value(QStringLiteral("lighting"));
            for (auto& resource : lighting) {
                QJsonArray filtered;
                for (const auto& value : resource.data.value(QStringLiteral("lights")).toArray()) {
                    const QString owner = value.toObject().value(QStringLiteral("owner")).toString();
                    if (owner.isEmpty() || owner == settings.selectedObjectId)
                        filtered.append(value);
                }
                resource.data.insert(QStringLiteral("lights"), filtered);
            }
            if (!lighting.isEmpty())
                sector.resources.insert(QStringLiteral("lighting"), lighting);
        }
        if (!selectedFound) {
            outcome.error = QStringLiteral("L'objet sélectionné est introuvable dans la scène.");
            return outcome;
        }
    }

    auto built = m3d::v16::buildRuntime(database, 256);
    if (!built) {
        outcome.error = built.error;
        return outcome;
    }
    auto runtime = std::make_shared<m3d::v16::Runtime>(std::move(built.runtime));
    auto databasePointer =
        std::make_shared<m3d::v16::SceneDatabase>(std::move(database));

    const int width = std::max(320, requestedSize.width());
    const int height = std::max(180, requestedSize.height());
    const auto& objects = runtime->renderScene.obj;
    m3d::V minimum{m3d::INF, m3d::INF, m3d::INF};
    m3d::V maximum{-m3d::INF, -m3d::INF, -m3d::INF};
    for (const auto& object : objects) {
        minimum.x = std::min(minimum.x, object.mn.x);
        minimum.y = std::min(minimum.y, object.mn.y);
        minimum.z = std::min(minimum.z, object.mn.z);
        maximum.x = std::max(maximum.x, object.mx.x);
        maximum.y = std::max(maximum.y, object.mx.y);
        maximum.z = std::max(maximum.z, object.mx.z);
    }
    if (!std::isfinite(minimum.x) || !std::isfinite(maximum.x)) {
        outcome.error = QStringLiteral("La scène ne contient aucun maillage affichable.");
        return outcome;
    }

    m3d::v16::CameraPreset camera;
    if (settings.isolateSelected || runtime->cameras.isEmpty()) {
        const m3d::V center = (minimum + maximum) * 0.5f;
        const float span = std::max({maximum.x - minimum.x, maximum.y - minimum.y,
                                     maximum.z - minimum.z, 0.25f});
        camera.id = QStringLiteral("editor-auto");
        camera.name = settings.isolateSelected
            ? QStringLiteral("Objet sélectionné") : QStringLiteral("Vue automatique");
        camera.target = center;
        camera.eye = center + m3d::V{span * 0.22f, span * 0.18f, span * 2.0f};
        camera.fov = 55.f;
    } else {
        camera = runtime->cameras.front();
    }

    m3d::V offset = camera.eye - camera.target;
    float distance = std::max(0.1f, m3d::length(offset));
    const float yaw = std::atan2(offset.x, offset.z) + settings.orbitYaw;
    const float initialPitch = std::asin(std::clamp(offset.y / distance, -0.99f, 0.99f));
    const float pitch = std::clamp(initialPitch + settings.orbitPitch, -1.48f, 1.48f);
    distance = std::clamp(distance * settings.zoom, 0.05f, 1000000.0f);
    const float horizontalDistance = distance * std::cos(pitch);
    camera.eye = camera.target + m3d::V{
        std::sin(yaw) * horizontalDistance,
        std::sin(pitch) * distance,
        std::cos(yaw) * horizontalDistance};

    if (settings.mode == PreviewMode::Triangles) {
        outcome.image = renderWireframePreview(*runtime, camera, width, height);
        outcome.renderer = QStringLiteral("Maillage triangulé");
        outcome.viewDescription = settings.isolateSelected
            ? QStringLiteral("Triangles · objet isolé") : QStringLiteral("Triangles · scène");
        outcome.milliseconds = timer.elapsed();
        if (outcome.image.isNull())
            outcome.error = QStringLiteral("Impossible de créer l'image filaire.");
        return outcome;
    }

    if (settings.mode == PreviewMode::Color)
        flattenMaterialTextures(runtime->renderScene);

    cse::v17render::Request request;
    request.scene = std::move(runtime);
    request.sceneDatabase = std::move(databasePointer);
    request.serial = std::make_shared<std::atomic<uint64_t>>(generation);
    request.generation = generation;
    request.cameraPose = camera;
    request.width = width;
    request.height = height;
#if defined(Q_OS_WIN)
    request.backend = 4;
    request.backendKey = "d3d11_raster";
    outcome.viewDescription = settings.mode == PreviewMode::Color
        ? QStringLiteral("Couleur · DirectX 11")
        : QStringLiteral("Texturé · DirectX 11");
#else
    request.backend = 0;
    request.backendKey = "cpu";
    outcome.viewDescription = settings.mode == PreviewMode::Color
        ? QStringLiteral("Couleur · CPU")
        : QStringLiteral("Texturé · CPU");
#endif
    request.renderHour = request.scene->daylightHour;
    request.shadowHour = request.scene->daylightHour;
    request.shadowCache = std::make_shared<cse::v17render::CpuShadowCache>();
    const auto rendered = cse::v17render::execute(request);
    outcome.image = rendered.image;
    outcome.renderer = rendered.renderer;
    outcome.error = rendered.error;
    outcome.milliseconds = timer.elapsed();
    if (outcome.image.isNull() && outcome.error.isEmpty())
        outcome.error = QStringLiteral("Le moteur n'a pas produit d'image.");
    return outcome;
}

bool readObjectFile(const QString& path, QJsonObject& object, QString& error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Impossible de lire %1 : %2").arg(path, file.errorString());
        return false;
    }
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        error = QStringLiteral("JSON invalide dans %1 : %2")
                    .arg(path, parseError.errorString());
        return false;
    }
    object = document.object();
    return true;
}

bool writeObjectFile(const QString& path, const QJsonObject& object, QString& error) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = QStringLiteral("Impossible d'écrire %1 : %2").arg(path, file.errorString());
        return false;
    }
    const QByteArray bytes = QJsonDocument(object).toJson(QJsonDocument::Indented);
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        error = QStringLiteral("Échec de l'enregistrement de %1 : %2")
                    .arg(path, file.errorString());
        return false;
    }
    return true;
}

QJsonArray setVectorComponent(QJsonArray values, int component, double value) {
    while (values.size() < 3) values.append(0.0);
    values[component] = value;
    return values;
}

QWidget* makeVectorEditor(QWidget* parent, std::array<QDoubleSpinBox*, 3>& fields,
                          double minimum, double maximum, double step) {
    auto* row = new QWidget(parent);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    const char* axes[] = {"X", "Y", "Z"};
    for (int axis = 0; axis < 3; ++axis) {
        auto* label = new QLabel(QString::fromLatin1(axes[axis]), row);
        fields[size_t(axis)] = new QDoubleSpinBox(row);
        fields[size_t(axis)]->setRange(minimum, maximum);
        fields[size_t(axis)]->setDecimals(3);
        fields[size_t(axis)]->setSingleStep(step);
        fields[size_t(axis)]->setKeyboardTracking(false);
        fields[size_t(axis)]->setMinimumWidth(96);
        layout->addWidget(label);
        layout->addWidget(fields[size_t(axis)], 1);
    }
    return row;
}

bool copyDirectoryTree(const QString& sourcePath, const QString& destinationPath,
                       QString& error) {
    const QDir source(sourcePath);
    if (!source.exists()) {
        error = QStringLiteral("Le dossier source n'existe plus.");
        return false;
    }
    if (QFileInfo::exists(destinationPath)) {
        error = QStringLiteral("Le dossier de destination existe déjà.");
        return false;
    }
    const QString sourceCanonical = source.canonicalPath();
    const QString destinationAbsolute = QDir::cleanPath(QFileInfo(destinationPath).absoluteFilePath());
    const QString sourcePrefix = sourceCanonical + QDir::separator();
    if (destinationAbsolute == sourceCanonical ||
        destinationAbsolute.startsWith(sourcePrefix, Qt::CaseInsensitive)) {
        error = QStringLiteral("La copie doit être créée en dehors du dossier source.");
        return false;
    }
    if (!QDir().mkpath(destinationPath)) {
        error = QStringLiteral("Impossible de créer le dossier de destination.");
        return false;
    }
    QDirIterator iterator(source.absolutePath(),
                          QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot,
                          QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        const QString sourceEntry = iterator.next();
        const QFileInfo info(sourceEntry);
        if (info.isSymLink()) {
            error = QStringLiteral("La copie de scène refuse un lien symbolique : %1")
                        .arg(source.relativeFilePath(sourceEntry));
            QDir(destinationPath).removeRecursively();
            return false;
        }
        const QString relative = source.relativeFilePath(sourceEntry);
        const QString destinationEntry = QDir(destinationPath).filePath(relative);
        if (info.isDir()) {
            if (!QDir().mkpath(destinationEntry)) {
                error = QStringLiteral("Impossible de créer %1").arg(destinationEntry);
                QDir(destinationPath).removeRecursively();
                return false;
            }
        } else {
            const QString parent = QFileInfo(destinationEntry).absolutePath();
            if (!QDir().mkpath(parent) || !QFile::copy(sourceEntry, destinationEntry)) {
                error = QStringLiteral("Impossible de copier %1").arg(relative);
                QDir(destinationPath).removeRecursively();
                return false;
            }
        }
    }
    return true;
}

class SceneEditorWindow final : public QMainWindow {
public:
    explicit SceneEditorWindow() {
        setWindowTitle(QStringLiteral("CSE WARP — Éditeur de scène"));
        resize(1280, 820);
        setMinimumSize(980, 650);
        buildInterface();
        connect(engineProcess_, &QProcess::readyReadStandardOutput, this, [this] {
            appendEngineOutput(engineProcess_->readAllStandardOutput());
        });
        connect(engineProcess_, &QProcess::readyReadStandardError, this, [this] {
            appendEngineOutput(engineProcess_->readAllStandardError());
        });
        connect(engineProcess_,
                QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, [this](int code, QProcess::ExitStatus) {
            engineState_->setText(QStringLiteral("Moteur arrêté (code %1)").arg(code));
            previewAction_->setText(QStringLiteral("Lancer dans le moteur"));
        });
        connect(engineProcess_, &QProcess::errorOccurred, this,
                [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                engineState_->setText(QStringLiteral("Démarrage du moteur impossible"));
                appendEngineOutput(engineProcess_->errorString().toUtf8());
            }
        });
        updateWindowTitle();
        const QStringList args = QCoreApplication::arguments();
        if (args.size() > 1) loadScene(args[1]);
    }

    ~SceneEditorWindow() override {
        stopEngine();
    }

protected:
    void closeEvent(QCloseEvent* event) override {
        if (!confirmDiscardOrSave()) {
            event->ignore();
            return;
        }
        stopEngine();
        event->accept();
    }

private:
    QTreeWidget* tree_ = nullptr;
    PreviewCanvas* previewCanvas_ = nullptr;
    QComboBox* previewModeChoice_ = nullptr;
    QCheckBox* isolateSelectedCheck_ = nullptr;
    QLabel* sceneLabel_ = nullptr;
    QLabel* objectLabel_ = nullptr;
    QLabel* meshInfo_ = nullptr;
    QLabel* materialInfo_ = nullptr;
    QWidget* materialWindow_ = nullptr;
    QTreeWidget* materialTree_ = nullptr;
    QLabel* previewState_ = nullptr;
    QLabel* engineState_ = nullptr;
    QPlainTextEdit* engineLog_ = nullptr;
    QTabWidget* inspectorTabs_ = nullptr;
    QComboBox* geometryChoice_ = nullptr;
    QComboBox* materialChoice_ = nullptr;
    QSpinBox* vertexIndex_ = nullptr;
    QSpinBox* faceIndex_ = nullptr;
    std::array<QDoubleSpinBox*, 3> positionFields_{};
    std::array<QDoubleSpinBox*, 3> sizeFields_{};
    std::array<QDoubleSpinBox*, 3> vertexFields_{};
    std::array<QDoubleSpinBox*, 3> emissionColorFields_{};
    std::array<QSpinBox*, 3> faceFields_{};
    QDoubleSpinBox* rotationField_ = nullptr;
    QDoubleSpinBox* roughnessField_ = nullptr;
    QDoubleSpinBox* metallicField_ = nullptr;
    QDoubleSpinBox* transmissionField_ = nullptr;
    QDoubleSpinBox* reflectivityField_ = nullptr;
    QDoubleSpinBox* iorField_ = nullptr;
    QDoubleSpinBox* emissionIntensityField_ = nullptr;
    QCheckBox* emissionEnabled_ = nullptr;
    QPushButton* baseColorButton_ = nullptr;
    QColor baseColor_{180, 180, 180};
    QAction* previewAction_ = nullptr;
    QProcess* engineProcess_ = nullptr;
    QFutureWatcher<PreviewOutcome>* previewWatcher_ = nullptr;
    QTimer* previewTimer_ = nullptr;

    QString manifestPath_;
    QString sceneRoot_;
    QString rootCanonical_;
    QString enginePath_;
    QJsonObject manifest_;
    QVector<ResourceDocument> resources_;
    QHash<QString, InstanceLocation> locations_;
    bool loadingControls_ = false;
    bool previewPending_ = false;
    int materialResourceIndex_ = -1;
    int materialEntryIndex_ = -1;
    quint64 previewGeneration_ = 0;
    float previewOrbitYaw_ = 0.0f;
    float previewOrbitPitch_ = 0.0f;
    float previewZoom_ = 1.0f;

    void buildInterface() {
        auto* openAction = new QAction(QStringLiteral("Ouvrir"), this);
        auto* newAction = new QAction(QStringLiteral("Nouveau"), this);
        auto* saveAction = new QAction(QStringLiteral("Enregistrer"), this);
        auto* saveCopyAction = new QAction(QStringLiteral("Enregistrer une copie…"), this);
        auto* duplicateAction = new QAction(QStringLiteral("Dupliquer l'objet"), this);
        auto* removeAction = new QAction(QStringLiteral("Supprimer l'objet"), this);
        auto* refreshAction = new QAction(QStringLiteral("Actualiser l'aperçu"), this);
        previewAction_ = new QAction(QStringLiteral("Lancer dans le moteur"), this);
        auto* engineAction = new QAction(QStringLiteral("Choisir moteur…"), this);
        auto* materialAction = new QAction(QStringLiteral("Matériaux…"), this);
        openAction->setShortcut(QKeySequence::Open);
        saveAction->setShortcut(QKeySequence::Save);
        addAction(openAction);
        addAction(saveAction);

        auto* toolbar = addToolBar(QStringLiteral("Scène"));
        toolbar->setMovable(false);
        toolbar->addAction(openAction);
        toolbar->addAction(newAction);
        auto* addMenu = new QMenu(QStringLiteral("Ajouter"), toolbar);
        toolbar->addAction(addMenu->menuAction());
        addMenu->addAction(QStringLiteral("Cube"), this, [this] { addPrimitive(QStringLiteral("cube")); });
        addMenu->addAction(QStringLiteral("Sphère"), this, [this] { addPrimitive(QStringLiteral("sphere")); });
        addMenu->addAction(QStringLiteral("Cylindre"), this, [this] { addPrimitive(QStringLiteral("cylinder")); });
        addMenu->addAction(QStringLiteral("Tore"), this, [this] { addPrimitive(QStringLiteral("torus")); });
        toolbar->addAction(saveAction);
        toolbar->addAction(saveCopyAction);
        toolbar->addSeparator();
        toolbar->addAction(duplicateAction);
        toolbar->addAction(removeAction);
        toolbar->addSeparator();
        toolbar->addAction(refreshAction);
        toolbar->addAction(previewAction_);
        toolbar->addAction(engineAction);
        toolbar->addAction(materialAction);

        connect(openAction, &QAction::triggered, this, [this] { chooseScene(); });
        connect(newAction, &QAction::triggered, this, [this] { createNewScene(); });
        connect(saveAction, &QAction::triggered, this, [this] { saveScene(); });
        connect(saveCopyAction, &QAction::triggered, this, [this] { saveSceneCopy(); });
        connect(duplicateAction, &QAction::triggered, this, [this] { duplicateSelected(); });
        connect(removeAction, &QAction::triggered, this, [this] { removeSelected(); });
        connect(refreshAction, &QAction::triggered, this, [this] { renderPreviewNow(); });
        connect(previewAction_, &QAction::triggered, this, [this] { launchPreview(); });
        connect(engineAction, &QAction::triggered, this, [this] { chooseEngine(); });
        connect(materialAction, &QAction::triggered, this, [this] { showMaterialEditor(); });

        auto* splitter = new QSplitter(Qt::Horizontal, this);
        tree_ = new QTreeWidget(splitter);
        tree_->setHeaderLabels({QStringLiteral("Scène")});
        tree_->setMinimumWidth(225);
        tree_->setUniformRowHeights(true);

        auto* previewPane = new QWidget(splitter);
        auto* previewLayout = new QVBoxLayout(previewPane);
        previewLayout->setContentsMargins(10, 10, 10, 10);
        auto* previewHeading = new QLabel(QStringLiteral("VUE DE LA SCÈNE"), previewPane);
        previewHeading->setObjectName(QStringLiteral("sectionHeading"));
        previewLayout->addWidget(previewHeading);

        auto* previewControls = new QWidget(previewPane);
        auto* previewControlsLayout = new QHBoxLayout(previewControls);
        previewControlsLayout->setContentsMargins(0, 0, 0, 0);
        previewModeChoice_ = new QComboBox(previewControls);
        previewModeChoice_->addItem(QStringLiteral("Triangles"), int(PreviewMode::Triangles));
        previewModeChoice_->addItem(QStringLiteral("Couleur"), int(PreviewMode::Color));
#if defined(Q_OS_WIN)
        previewModeChoice_->addItem(QStringLiteral("Texturé · DirectX 11"), int(PreviewMode::Textured));
#else
        previewModeChoice_->addItem(QStringLiteral("Texturé · CPU"), int(PreviewMode::Textured));
#endif
        previewModeChoice_->setCurrentIndex(2);
        previewModeChoice_->setToolTip(QStringLiteral(
            "Triangles : arêtes du maillage · Couleur : matériaux sans textures · Texturé : rendu du moteur."));
        previewControlsLayout->addWidget(new QLabel(QStringLiteral("Affichage"), previewControls));
        previewControlsLayout->addWidget(previewModeChoice_);
        isolateSelectedCheck_ = new QCheckBox(QStringLiteral("Objet sélectionné seul"), previewControls);
        isolateSelectedCheck_->setEnabled(false);
        isolateSelectedCheck_->setToolTip(QStringLiteral(
            "Isole l'objet sélectionné dans l'aperçu. Sélectionnez un objet dans l'arbre à gauche."));
        previewControlsLayout->addWidget(isolateSelectedCheck_);
        auto* frameViewButton = new QPushButton(QStringLiteral("Recentrer"), previewControls);
        frameViewButton->setToolTip(QStringLiteral("Réinitialiser la rotation et le zoom de la vue."));
        previewControlsLayout->addWidget(frameViewButton);
        previewControlsLayout->addStretch(1);
        previewLayout->addWidget(previewControls);

        connect(previewModeChoice_, qOverload<int>(&QComboBox::currentIndexChanged),
                this, [this] { schedulePreview(); });
        connect(isolateSelectedCheck_, &QCheckBox::toggled,
                this, [this] { schedulePreview(); });
        connect(frameViewButton, &QPushButton::clicked, this, [this] {
            previewOrbitYaw_ = 0.0f;
            previewOrbitPitch_ = 0.0f;
            previewZoom_ = 1.0f;
            schedulePreview();
        });

        previewCanvas_ = new PreviewCanvas(previewPane);
        previewCanvas_->setObjectName(QStringLiteral("previewCanvas"));
        previewCanvas_->setPlaceholder(QStringLiteral(
            "Grille 3D prête · créez ou ouvrez une scène pour commencer."));
        previewCanvas_->setOrbitHandler([this](int dx, int dy) {
            previewOrbitYaw_ += float(dx) * 0.009f;
            previewOrbitPitch_ = std::clamp(previewOrbitPitch_ - float(dy) * 0.009f,
                                            -1.35f, 1.35f);
            schedulePreview();
        });
        previewCanvas_->setZoomHandler([this](float steps) {
            previewZoom_ = std::clamp(previewZoom_ * std::pow(0.88f, steps),
                                      0.1f, 10.0f);
            schedulePreview();
        });
        previewLayout->addWidget(previewCanvas_, 1);
        previewState_ = new QLabel(QStringLiteral("En attente d'une scène"), previewPane);
        previewState_->setObjectName(QStringLiteral("previewState"));
        previewLayout->addWidget(previewState_);

        auto* inspector = new QWidget(splitter);
        auto* inspectorLayout = new QVBoxLayout(inspector);
        inspectorLayout->setContentsMargins(10, 10, 10, 10);
        sceneLabel_ = new QLabel(QStringLiteral("Aucune scène ouverte"), inspector);
        sceneLabel_->setObjectName(QStringLiteral("sceneHeading"));
        sceneLabel_->setWordWrap(true);
        inspectorLayout->addWidget(sceneLabel_);
        inspectorTabs_ = new QTabWidget(inspector);

        auto* objectPage = new QWidget(inspectorTabs_);
        auto* objectLayout = new QVBoxLayout(objectPage);
        objectLabel_ = new QLabel(QStringLiteral("Sélectionnez un objet dans la liste."), objectPage);
        objectLabel_->setWordWrap(true);
        objectLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        objectLayout->addWidget(objectLabel_);
        auto* transformBox = new QGroupBox(QStringLiteral("Transformations"), objectPage);
        auto* transformForm = new QFormLayout(transformBox);
        transformForm->addRow(QStringLiteral("Position (m)"),
            makeVectorEditor(transformBox, positionFields_, -1000000.0, 1000000.0, 0.1));
        transformForm->addRow(QStringLiteral("Dimensions (m)"),
            makeVectorEditor(transformBox, sizeFields_, 0.001, 1000000.0, 0.1));
        rotationField_ = new QDoubleSpinBox(transformBox);
        rotationField_->setRange(-360000.0, 360000.0);
        rotationField_->setDecimals(2);
        rotationField_->setSingleStep(5.0);
        rotationField_->setSuffix(QStringLiteral("°"));
        rotationField_->setKeyboardTracking(false);
        transformForm->addRow(QStringLiteral("Rotation verticale"), rotationField_);
        objectLayout->addWidget(transformBox);
        auto* referenceBox = new QGroupBox(QStringLiteral("Ressources utilisées"), objectPage);
        auto* referenceForm = new QFormLayout(referenceBox);
        geometryChoice_ = new QComboBox(referenceBox);
        materialChoice_ = new QComboBox(referenceBox);
        referenceForm->addRow(QStringLiteral("Maillage"), geometryChoice_);
        referenceForm->addRow(QStringLiteral("Matériau"), materialChoice_);
        objectLayout->addWidget(referenceBox);
        objectLayout->addStretch(1);
        inspectorTabs_->addTab(objectPage, QStringLiteral("Objet"));

        auto* meshPage = new QWidget(inspectorTabs_);
        auto* meshLayout = new QVBoxLayout(meshPage);
        meshInfo_ = new QLabel(QStringLiteral("Sélectionnez un maillage dans la scène."), meshPage);
        meshInfo_->setWordWrap(true);
        meshLayout->addWidget(meshInfo_);
        auto* vertexBox = new QGroupBox(QStringLiteral("Modifier un sommet"), meshPage);
        auto* vertexForm = new QFormLayout(vertexBox);
        vertexIndex_ = new QSpinBox(vertexBox);
        vertexIndex_->setRange(0, 0);
        vertexForm->addRow(QStringLiteral("Numéro du sommet"), vertexIndex_);
        vertexForm->addRow(QStringLiteral("Position locale (m)"),
            makeVectorEditor(vertexBox, vertexFields_, -1000000.0, 1000000.0, 0.05));
        auto* applyVertexButton = new QPushButton(QStringLiteral("Appliquer le sommet"), vertexBox);
        vertexForm->addRow(applyVertexButton);
        meshLayout->addWidget(vertexBox);
        auto* faceBox = new QGroupBox(QStringLiteral("Modifier un triangle"), meshPage);
        auto* faceForm = new QFormLayout(faceBox);
        faceIndex_ = new QSpinBox(faceBox);
        faceIndex_->setRange(0, 0);
        faceForm->addRow(QStringLiteral("Numéro du triangle"), faceIndex_);
        auto* faceVertices = new QWidget(faceBox);
        auto* faceRow = new QHBoxLayout(faceVertices);
        faceRow->setContentsMargins(0, 0, 0, 0);
        for (int corner = 0; corner < 3; ++corner) {
            faceFields_[size_t(corner)] = new QSpinBox(faceVertices);
            faceFields_[size_t(corner)]->setRange(0, 0);
            faceRow->addWidget(new QLabel(QStringLiteral("V%1").arg(corner + 1), faceVertices));
            faceRow->addWidget(faceFields_[size_t(corner)]);
        }
        faceForm->addRow(QStringLiteral("Indices des sommets"), faceVertices);
        auto* applyFaceButton = new QPushButton(QStringLiteral("Appliquer le triangle"), faceBox);
        faceForm->addRow(applyFaceButton);
        meshLayout->addWidget(faceBox);
        auto* meshHelp = new QLabel(
            QStringLiteral("Vous pouvez déplacer un sommet ou changer les trois sommets d'un "
                           "triangle. Les modifications du maillage s'appliquent à tous les objets "
                           "qui le partagent. Les dimensions des boîtes se règlent dans l'onglet Objet."),
            meshPage);
        meshHelp->setWordWrap(true);
        meshLayout->addWidget(meshHelp);
        meshLayout->addStretch(1);
        inspectorTabs_->addTab(meshPage, QStringLiteral("Maillage"));

        auto* materialPage = new QWidget(this);
        materialPage->setWindowFlags(Qt::Window);
        materialPage->setWindowTitle(QStringLiteral("WARP — Éditeur de matériaux"));
        materialPage->resize(760, 560);
        materialPage->setMinimumSize(620, 420);
        materialWindow_ = materialPage;
        auto* materialLayout = new QVBoxLayout(materialPage);
        auto* materialSplit = new QSplitter(Qt::Horizontal, materialPage);
        materialTree_ = new QTreeWidget(materialSplit);
        materialTree_->setHeaderLabel(QStringLiteral("Matériaux"));
        materialTree_->setMinimumWidth(180);
        auto* materialDetails = new QWidget(materialSplit);
        auto* detailsLayout = new QVBoxLayout(materialDetails);
        materialInfo_ = new QLabel(QStringLiteral("Sélectionnez un matériau dans la liste."), materialDetails);
        materialInfo_->setWordWrap(true);
        detailsLayout->addWidget(materialInfo_);
        auto* materialBox = new QGroupBox(QStringLiteral("Surface PBR"), materialDetails);
        auto* materialForm = new QFormLayout(materialBox);
        baseColorButton_ = new QPushButton(QStringLiteral("Choisir la couleur…"), materialBox);
        materialForm->addRow(QStringLiteral("Couleur de base"), baseColorButton_);
        const auto makeScalar = [materialBox](double minimum, double maximum, double step) {
            auto* field = new QDoubleSpinBox(materialBox);
            field->setRange(minimum, maximum);
            field->setDecimals(3);
            field->setSingleStep(step);
            field->setKeyboardTracking(false);
            return field;
        };
        roughnessField_ = makeScalar(0.0, 1.0, 0.05);
        metallicField_ = makeScalar(0.0, 1.0, 0.05);
        transmissionField_ = makeScalar(0.0, 1.0, 0.05);
        reflectivityField_ = makeScalar(0.0, 1.0, 0.05);
        iorField_ = makeScalar(1.0, 3.0, 0.05);
        materialForm->addRow(QStringLiteral("Rugosité"), roughnessField_);
        materialForm->addRow(QStringLiteral("Métallicité"), metallicField_);
        materialForm->addRow(QStringLiteral("Transmission"), transmissionField_);
        materialForm->addRow(QStringLiteral("Réflectivité"), reflectivityField_);
        materialForm->addRow(QStringLiteral("Indice optique"), iorField_);
        emissionEnabled_ = new QCheckBox(QStringLiteral("Émission explicite activée"), materialBox);
        materialForm->addRow(emissionEnabled_);
        materialForm->addRow(QStringLiteral("Couleur d'émission (linéaire)"),
            makeVectorEditor(materialBox, emissionColorFields_, 0.0, 1.0, 0.05));
        emissionIntensityField_ = makeScalar(0.0, 100.0, 0.5);
        materialForm->addRow(QStringLiteral("Intensité d'émission"), emissionIntensityField_);
        detailsLayout->addWidget(materialBox);
        detailsLayout->addStretch(1);
        materialLayout->addWidget(materialSplit);
        materialSplit->setStretchFactor(0, 1);
        materialSplit->setStretchFactor(1, 2);
        materialPage->setStyleSheet(QStringLiteral(
            "QWidget { background: #111820; color: #e8edf2; }"
            "QTreeWidget { background: #0c1218; color: #dce5ed; border: 1px solid #2c3944; }"
            "QGroupBox { border: 1px solid #394957; border-radius: 5px; margin-top: 10px; padding: 9px; font-weight: bold; }"
            "QDoubleSpinBox { background: #0b1117; color: #f0f4f8; padding: 5px; border: 1px solid #384b5a; }"
            "QPushButton { background: #203140; color: #eef4f7; border: 1px solid #3c5262; padding: 7px; border-radius: 4px; }"));
        connect(materialTree_, &QTreeWidget::currentItemChanged, this,
                [this](QTreeWidgetItem* current, QTreeWidgetItem*) {
            if (!current) return;
            const int resource = current->data(0, Qt::UserRole).toInt();
            const int entry = current->data(0, Qt::UserRole + 1).toInt();
            loadMaterial(resource, entry);
        });

        inspectorLayout->addWidget(inspectorTabs_, 1);
        engineState_ = new QLabel(QStringLiteral("Moteur non lancé"), inspector);
        engineState_->setObjectName(QStringLiteral("previewState"));
        inspectorLayout->addWidget(engineState_);
        engineLog_ = new QPlainTextEdit(inspector);
        engineLog_->setReadOnly(true);
        engineLog_->setMaximumBlockCount(120);
        engineLog_->setPlaceholderText(QStringLiteral("Journal du moteur lancé"));
        engineLog_->setMaximumHeight(110);
        inspectorLayout->addWidget(engineLog_);

        splitter->addWidget(tree_);
        splitter->addWidget(previewPane);
        splitter->addWidget(inspector);
        splitter->setStretchFactor(0, 1);
        splitter->setStretchFactor(1, 4);
        splitter->setStretchFactor(2, 2);
        splitter->setSizes({220, 1000, 280});
        setCentralWidget(splitter);

        connect(tree_, &QTreeWidget::currentItemChanged, this,
                [this](QTreeWidgetItem* current, QTreeWidgetItem*) {
            displaySelection(current);
            const bool objectSelected = current &&
                selectedKind() == QStringLiteral("instances");
            isolateSelectedCheck_->setEnabled(objectSelected);
            if (!objectSelected && isolateSelectedCheck_->isChecked())
                isolateSelectedCheck_->setChecked(false);
            schedulePreview();
        });
        for (auto* field : positionFields_)
            connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged),
                    this, [this] { updateSelectedTransform(); });
        for (auto* field : sizeFields_)
            connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged),
                    this, [this] { updateSelectedTransform(); });
        connect(rotationField_, qOverload<double>(&QDoubleSpinBox::valueChanged),
                this, [this] { updateSelectedTransform(); });
        connect(geometryChoice_, qOverload<int>(&QComboBox::currentIndexChanged),
                this, [this] { updateSelectedReference(QStringLiteral("geometry"), geometryChoice_); });
        connect(materialChoice_, qOverload<int>(&QComboBox::currentIndexChanged),
                this, [this] { updateSelectedReference(QStringLiteral("material"), materialChoice_); });
        connect(vertexIndex_, qOverload<int>(&QSpinBox::valueChanged),
                this, [this] { displaySelectedVertex(); });
        connect(faceIndex_, qOverload<int>(&QSpinBox::valueChanged),
                this, [this] { displaySelectedFace(); });
        connect(applyFaceButton, &QPushButton::clicked,
                this, [this] { applyFaceEdit(); });
        for (auto* field : vertexFields_)
            connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged),
                    this, [this] { });
        connect(applyVertexButton, &QPushButton::clicked,
                this, [this] { applyVertexEdit(); });
        for (auto* field : {roughnessField_, metallicField_, transmissionField_,
                            reflectivityField_, iorField_, emissionIntensityField_})
            connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged),
                    this, [this] { applyMaterialEditor(); });
        for (auto* field : emissionColorFields_)
            connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged),
                    this, [this] { applyMaterialEditor(); });
        connect(emissionEnabled_, &QCheckBox::toggled,
                this, [this] { updateEmissionControls(); applyMaterialEditor(); });
        connect(baseColorButton_, &QPushButton::clicked, this, [this] {
            const QColor chosen = QColorDialog::getColor(baseColor_, this,
                                                          QStringLiteral("Couleur de base"));
            if (!chosen.isValid()) return;
            baseColor_ = chosen;
            updateColorButton();
            applyMaterialEditor();
        });

        previewTimer_ = new QTimer(this);
        previewTimer_->setSingleShot(true);
        previewTimer_->setInterval(180);
        connect(previewTimer_, &QTimer::timeout, this, [this] { renderPreviewNow(); });
        previewWatcher_ = new QFutureWatcher<PreviewOutcome>(this);
        connect(previewWatcher_, &QFutureWatcher<PreviewOutcome>::finished, this, [this] {
            const PreviewOutcome outcome = previewWatcher_->result();
            if (outcome.generation == previewGeneration_) {
                if (outcome.image.isNull()) {
                    previewCanvas_->setPlaceholder(
                        outcome.error.isEmpty() ? QStringLiteral("Aucun rendu disponible.")
                                                : outcome.error);
                    previewState_->setText(QStringLiteral("Aperçu impossible"));
                } else {
                    previewCanvas_->setImage(outcome.image);
                    previewState_->setText(QStringLiteral("%1 · %2 ms · %3")
                        .arg(outcome.renderer.isEmpty() ? QStringLiteral("WARP V17") : outcome.renderer)
                        .arg(outcome.milliseconds, 0, 'f', 0)
                        .arg(outcome.viewDescription));
                }
            }
            if (previewPending_) renderPreviewNow();
        });

        setStyleSheet(QStringLiteral(
            "QMainWindow { background: #111820; color: #e8edf2; }"
            "QToolBar { background: #1b2631; border: 0; spacing: 5px; padding: 4px; }"
            "QToolButton { color: #e8edf2; padding: 6px 8px; border-radius: 4px; }"
            "QToolButton:hover { background: #2e4355; }"
            "QTreeWidget, QPlainTextEdit { background: #0c1218; color: #dce5ed; "
            "border: 1px solid #2c3944; border-radius: 4px; }"
            "QGroupBox { border: 1px solid #394957; border-radius: 5px; margin-top: 10px; "
            "padding: 9px; font-weight: bold; }"
            "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 5px; }"
            "QDoubleSpinBox, QSpinBox, QComboBox { background: #0b1117; color: #f0f4f8; "
            "padding: 5px; border: 1px solid #384b5a; border-radius: 3px; }"
            "QPushButton { background: #203140; color: #eef4f7; border: 1px solid #3c5262; "
            "padding: 7px; border-radius: 4px; }"
            "QPushButton:hover { background: #2e4c60; }"
            "QTabWidget::pane { border: 1px solid #334453; }"
            "QLabel#sceneHeading { color: #91ddff; font-size: 13pt; font-weight: bold; }"
            "QLabel#sectionHeading { color: #91ddff; font-size: 11pt; font-weight: bold; }"
            "QLabel#previewState { color: #a9bac8; }"
            "QWidget#previewCanvas { border: 1px solid #2c3944; }"
            "QStatusBar { background: #1b2631; color: #cbd6df; }"));
        engineProcess_ = new QProcess(this);
        resize(1540, 900);
        setMinimumSize(1180, 720);
        statusBar()->showMessage(QStringLiteral(
            "Grille 3D prête — créez une scène ou ouvrez un projet."));
    }

    void chooseScene() {
        if (!confirmDiscardOrSave()) return;
        const QString path = QFileDialog::getOpenFileName(
            this, QStringLiteral("Ouvrir une scène"), sceneRoot_,
            QStringLiteral("Manifeste de scène (scene.json);;Fichiers JSON (*.json)"));
        if (!path.isEmpty()) loadScene(path);
    }

    void createNewScene() {
        if (!confirmDiscardOrSave()) return;
        const QString path = QFileDialog::getSaveFileName(
            this, QStringLiteral("Créer une scène WARP"),
            QDir(QDir::homePath()).filePath(QStringLiteral("Nouvelle-scene/scene.json")),
            QStringLiteral("Scène WARP (scene.json);;Fichier JSON (*.json)"));
        if (path.isEmpty()) return;
        const QString absolute = QFileInfo(path).absoluteFilePath();
        const QString root = QFileInfo(absolute).absolutePath();
        if (QFileInfo::exists(absolute)) {
            QMessageBox::warning(this, QStringLiteral("Scène déjà présente"),
                QStringLiteral("Ce fichier existe déjà. Choisissez un nouveau dossier de scène."));
            return;
        }

        const QStringList relativeFiles{
            QStringLiteral("geometry/scene.json"), QStringLiteral("instances/objects.json"),
            QStringLiteral("materials/materials.json"), QStringLiteral("pbr/sets.json"),
            QStringLiteral("lighting/day.json"), QStringLiteral("cameras/views.json"),
            QStringLiteral("environment/site.json")};
        for (const QString& relative : relativeFiles) {
            if (QFileInfo::exists(QDir(root).filePath(relative))) {
                QMessageBox::warning(this, QStringLiteral("Dossier non vide"),
                    QStringLiteral("Le dossier contient déjà des ressources de scène. "
                                   "Choisissez un dossier vide pour éviter de les remplacer."));
                return;
            }
        }
        if (!QDir().mkpath(root)) {
            QMessageBox::critical(this, QStringLiteral("Création impossible"),
                                  QStringLiteral("Impossible de créer le dossier de scène."));
            return;
        }

        const QJsonObject geometry{{QStringLiteral("format"), QStringLiteral("m3d-geometry-v1")},
            {QStringLiteral("units"), QStringLiteral("m")}, {QStringLiteral("meshes"), QJsonArray{}}};
        const QJsonObject instances{{QStringLiteral("format"), QStringLiteral("m3d-instances-v1")},
            {QStringLiteral("instances"), QJsonArray{}}};
        const auto makeMaterial = [](const QString& id, const QJsonArray& color,
                                     double roughness, double metallic = 0.0,
                                     double transmission = 0.0, double ior = 1.5) {
            return QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("baseColor"), color},
                {QStringLiteral("roughness"), roughness}, {QStringLiteral("metallic"), metallic},
                {QStringLiteral("transmission"), transmission},
                {QStringLiteral("reflectivity"), 0.04 + metallic * 0.8},
                {QStringLiteral("ior"), ior}};
        };
        QJsonArray defaultMaterials{
            makeMaterial(QStringLiteral("Béton clair"), QJsonArray{0.68, 0.67, 0.63}, 0.82),
            makeMaterial(QStringLiteral("Brique"), QJsonArray{0.62, 0.25, 0.17}, 0.88),
            makeMaterial(QStringLiteral("Tuile"), QJsonArray{0.58, 0.24, 0.16}, 0.78),
            makeMaterial(QStringLiteral("Bois"), QJsonArray{0.38, 0.24, 0.12}, 0.76),
            makeMaterial(QStringLiteral("Verre"), QJsonArray{0.72, 0.84, 0.90}, 0.08, 0.0, 0.92, 1.5),
            makeMaterial(QStringLiteral("Matériau par défaut"), QJsonArray{0.68, 0.72, 0.76}, 0.72)};
        const QString cataloguePath = QDir(QCoreApplication::applicationDirPath()).filePath(
            QStringLiteral("materials/shared_material_catalogue.json"));
        QJsonObject catalogue;
        QString catalogueError;
        if (readObjectFile(cataloguePath, catalogue, catalogueError)) {
            const auto appearanceFor = [](const QString& category) {
                if (category == QStringLiteral("structure"))
                    return QPair<QJsonArray, double>{QJsonArray{0.68, 0.67, 0.63}, 0.84};
                if (category == QStringLiteral("masonry"))
                    return QPair<QJsonArray, double>{QJsonArray{0.62, 0.30, 0.22}, 0.88};
                if (category == QStringLiteral("insulation"))
                    return QPair<QJsonArray, double>{QJsonArray{0.78, 0.70, 0.48}, 0.96};
                if (category == QStringLiteral("roof"))
                    return QPair<QJsonArray, double>{QJsonArray{0.48, 0.20, 0.16}, 0.78};
                if (category == QStringLiteral("wood"))
                    return QPair<QJsonArray, double>{QJsonArray{0.40, 0.25, 0.13}, 0.76};
                if (category == QStringLiteral("metal"))
                    return QPair<QJsonArray, double>{QJsonArray{0.48, 0.52, 0.55}, 0.34};
                return QPair<QJsonArray, double>{QJsonArray{0.66, 0.68, 0.70}, 0.78};
            };
            const auto appendLibraryMaterial = [&](const QJsonObject& item, const QString& kind) {
                const QString id = item.value(QStringLiteral("id")).toString();
                const QString name = item.value(QStringLiteral("name")).toString();
                const QString category = item.value(QStringLiteral("category")).toString();
                if (id.isEmpty() || name.isEmpty()) return;
                const auto appearance = appearanceFor(category);
                QJsonObject material = makeMaterial(name, appearance.first, appearance.second);
                material.insert(QStringLiteral("libraryId"), id);
                material.insert(QStringLiteral("libraryKind"), kind);
                material.insert(QStringLiteral("category"), category);
                if (item.contains(QStringLiteral("thermal")))
                    material.insert(QStringLiteral("thermal"), item.value(QStringLiteral("thermal")));
                if (item.contains(QStringLiteral("sourceSection")))
                    material.insert(QStringLiteral("sourceSection"), item.value(QStringLiteral("sourceSection")));
                if (item.contains(QStringLiteral("manufacturer")))
                    material.insert(QStringLiteral("manufacturer"), item.value(QStringLiteral("manufacturer")));
                if (item.contains(QStringLiteral("distributors")))
                    material.insert(QStringLiteral("distributors"), item.value(QStringLiteral("distributors")));
                if (item.contains(QStringLiteral("nominalSize_mm")))
                    material.insert(QStringLiteral("nominalSize_mm"), item.value(QStringLiteral("nominalSize_mm")));
                if (item.contains(QStringLiteral("declaredProperties")))
                    material.insert(QStringLiteral("declaredProperties"), item.value(QStringLiteral("declaredProperties")));
                if (item.contains(QStringLiteral("documents")))
                    material.insert(QStringLiteral("documents"), item.value(QStringLiteral("documents")));
                defaultMaterials.append(material);
            };
            for (const QJsonValue& value : catalogue.value(QStringLiteral("profiles")).toArray())
                appendLibraryMaterial(value.toObject(), QStringLiteral("profile"));
            for (const QJsonValue& value : catalogue.value(QStringLiteral("verifiedProducts")).toArray())
                appendLibraryMaterial(value.toObject(), QStringLiteral("product"));
        }
        QJsonArray pbrSets;
        for (int i = 0; i < defaultMaterials.size(); ++i) {
            QJsonObject material = defaultMaterials[i].toObject();
            const QString category = material.value(QStringLiteral("category")).toString();
            const QString name = material.value(QStringLiteral("id")).toString().toLower();
            QString pattern = QStringLiteral("plaster");
            if (category == QStringLiteral("structure") || category == QStringLiteral("mortar-and-cement") ||
                name.contains(QStringLiteral("béton"))) pattern = QStringLiteral("concrete");
            else if (category == QStringLiteral("masonry") || name.contains(QStringLiteral("brique")))
                pattern = QStringLiteral("brick");
            else if (category == QStringLiteral("roof") || category == QStringLiteral("roof-finish") ||
                     category == QStringLiteral("roofing") || name.contains(QStringLiteral("tuile")))
                pattern = QStringLiteral("roof");
            else if (category == QStringLiteral("wood") || name.contains(QStringLiteral("bois")))
                pattern = QStringLiteral("wood");
            else if (category == QStringLiteral("metal")) pattern = QStringLiteral("metal");
            else if (category == QStringLiteral("glass") || name.contains(QStringLiteral("verre")))
                pattern = QStringLiteral("glass");

            const QString textureSetId = QStringLiteral("editor_pbr_%1").arg(i);
            material.insert(QStringLiteral("textureSet"), textureSetId);
            defaultMaterials[i] = material;
            pbrSets.append(QJsonObject{
                {QStringLiteral("id"), textureSetId},
                {QStringLiteral("material"), material.value(QStringLiteral("id"))},
                {QStringLiteral("pattern"), pattern},
                {QStringLiteral("recipe"), pattern},
                {QStringLiteral("resolution"), 512}});
        }
        const QJsonObject materials{{QStringLiteral("format"), QStringLiteral("m3d-materials-v1")},
            {QStringLiteral("materials"), defaultMaterials}};
        const QJsonObject pbr{{QStringLiteral("format"), QStringLiteral("m3d-pbr-v1")},
            {QStringLiteral("sets"), pbrSets}};
        const QJsonObject lighting{{QStringLiteral("format"), QStringLiteral("m3d-lighting-v1")},
            {QStringLiteral("hour"), 14.75}, {QStringLiteral("lights"), QJsonArray{}}};
        const QJsonObject cameras{{QStringLiteral("format"), QStringLiteral("m3d-cameras-v1")},
            {QStringLiteral("cameras"), QJsonArray{}}};
        const QJsonObject environment{{QStringLiteral("format"), QStringLiteral("m3d-environment-v1")},
            {QStringLiteral("terrain"), QStringLiteral("finite")}, {QStringLiteral("units"), QStringLiteral("m")}};
        const QJsonObject sector{{QStringLiteral("id"), QStringLiteral("scene")},
            {QStringLiteral("geometry"), QJsonArray{QStringLiteral("geometry/scene.json")}},
            {QStringLiteral("instances"), QJsonArray{QStringLiteral("instances/objects.json")}},
            {QStringLiteral("materials"), QJsonArray{QStringLiteral("materials/materials.json")}},
            {QStringLiteral("pbr"), QJsonArray{QStringLiteral("pbr/sets.json")}},
            {QStringLiteral("lighting"), QJsonArray{QStringLiteral("lighting/day.json")}},
            {QStringLiteral("cameras"), QJsonArray{QStringLiteral("cameras/views.json")}},
            {QStringLiteral("environment"), QJsonArray{QStringLiteral("environment/site.json")}}};
        const QJsonObject manifest{{QStringLiteral("format"), QStringLiteral("m3d-scene-v16")},
            {QStringLiteral("name"), QFileInfo(root).fileName()},
            {QStringLiteral("revision"), QStringLiteral("WARP-Editor-1")},
            {QStringLiteral("sceneVersion"), QStringLiteral("V17")},
            {QStringLiteral("version"), 1}, {QStringLiteral("units"), QStringLiteral("m")},
            {QStringLiteral("source"), QStringLiteral("CSE WARP Scene Editor")},
            {QStringLiteral("sectors"), QJsonArray{sector}}};

        const QVector<QPair<QString, QJsonObject>> files{
            {relativeFiles[0], geometry}, {relativeFiles[1], instances},
            {relativeFiles[2], materials}, {relativeFiles[3], pbr},
            {relativeFiles[4], lighting}, {relativeFiles[5], cameras},
            {relativeFiles[6], environment}};
        QString error;
        for (const auto& file : files) {
            const QString fullPath = QDir(root).filePath(file.first);
            if (!QDir().mkpath(QFileInfo(fullPath).absolutePath()) ||
                !writeObjectFile(fullPath, file.second, error)) {
                QMessageBox::critical(this, QStringLiteral("Création impossible"),
                    error.isEmpty() ? QStringLiteral("Impossible de créer les ressources de scène.") : error);
                return;
            }
        }
        if (!writeObjectFile(absolute, manifest, error)) {
            QMessageBox::critical(this, QStringLiteral("Création impossible"), error);
            return;
        }
        loadScene(absolute);
        statusBar()->showMessage(QStringLiteral("Scène vide créée sur la grille 3D."), 6000);
    }

    void addPrimitive(const QString& primitive) {
        if (manifestPath_.isEmpty() || resources_.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("Aucune scène"),
                QStringLiteral("Créez ou ouvrez une scène avant d'ajouter un objet."));
            return;
        }
        int geometryIndex = -1, instancesIndex = -1;
        QString materialId = QStringLiteral("Matériau par défaut");
        for (int i = 0; i < resources_.size(); ++i) {
            if (resources_[i].kind == QStringLiteral("geometry") && geometryIndex < 0) geometryIndex = i;
            if (resources_[i].kind == QStringLiteral("instances") && instancesIndex < 0) instancesIndex = i;
            if (resources_[i].kind == QStringLiteral("materials") &&
                !resources_[i].data.value(QStringLiteral("materials")).toArray().isEmpty())
                materialId = resources_[i].data.value(QStringLiteral("materials")).toArray()
                    .first().toObject().value(QStringLiteral("id")).toString();
        }
        if (geometryIndex < 0 || instancesIndex < 0) {
            QMessageBox::warning(this, QStringLiteral("Scène non modifiable"),
                QStringLiteral("La scène ne contient pas les ressources de géométrie et d'objets requises."));
            return;
        }
        QString baseId = primitive;
        if (primitive == QStringLiteral("sphere")) baseId = QStringLiteral("sphere");
        QString geometryId = QStringLiteral("editeur_%1").arg(baseId);
        QJsonObject geometry;
        if (primitive == QStringLiteral("cube")) {
            geometry = {{QStringLiteral("id"), geometryId}, {QStringLiteral("type"), QStringLiteral("box")},
                        {QStringLiteral("size"), QJsonArray{1, 1, 1}}};
        } else if (primitive == QStringLiteral("sphere")) {
            geometry = {{QStringLiteral("id"), geometryId}, {QStringLiteral("type"), QStringLiteral("uv_sphere")},
                        {QStringLiteral("segments"), 24}, {QStringLiteral("rings"), 16}};
        } else {
            QJsonArray vertices, faces, uv;
            const int around = primitive == QStringLiteral("torus") ? 32 : 32;
            const int rings = primitive == QStringLiteral("torus") ? 16 : 1;
            if (primitive == QStringLiteral("torus")) {
                const double majorRadius = 0.36, minorRadius = 0.14;
                for (int i = 0; i < around; ++i) {
                    const double u = 2.0 * 3.141592653589793 * i / around;
                    for (int j = 0; j < rings; ++j) {
                        const double v = 2.0 * 3.141592653589793 * j / rings;
                        const double radial = majorRadius + minorRadius * std::cos(v);
                        vertices.append(QJsonArray{radial * std::cos(u), minorRadius * std::sin(v), radial * std::sin(u)});
                        uv.append(QJsonArray{double(i) / around, double(j) / rings});
                    }
                }
                for (int i = 0; i < around; ++i) for (int j = 0; j < rings; ++j) {
                    const int a = i * rings + j;
                    const int b = ((i + 1) % around) * rings + j;
                    const int c = ((i + 1) % around) * rings + (j + 1) % rings;
                    const int d = i * rings + (j + 1) % rings;
                    faces.append(QJsonArray{a, b, d}); faces.append(QJsonArray{b, c, d});
                }
            } else {
                for (int y = 0; y < 2; ++y) for (int i = 0; i < around; ++i) {
                    const double angle = 2.0 * 3.141592653589793 * i / around;
                    vertices.append(QJsonArray{0.5 * std::cos(angle), y ? 0.5 : -0.5, 0.5 * std::sin(angle)});
                    uv.append(QJsonArray{double(i) / around, double(y)});
                }
                const int bottomCenter = vertices.size();
                vertices.append(QJsonArray{0, -0.5, 0});
                uv.append(QJsonArray{0.5, 0.5});
                const int topCenter = vertices.size();
                vertices.append(QJsonArray{0, 0.5, 0});
                uv.append(QJsonArray{0.5, 0.5});
                for (int i = 0; i < around; ++i) {
                    const int next = (i + 1) % around;
                    faces.append(QJsonArray{i, next, around + i});
                    faces.append(QJsonArray{next, around + next, around + i});
                    faces.append(QJsonArray{bottomCenter, next, i});
                    faces.append(QJsonArray{topCenter, around + i, around + next});
                }
            }
            geometry = {{QStringLiteral("id"), geometryId}, {QStringLiteral("type"), QStringLiteral("triangle_mesh")},
                        {QStringLiteral("vertices"), vertices}, {QStringLiteral("faces"), faces},
                        {QStringLiteral("uv"), uv}};
        }
        auto& geometryResource = resources_[geometryIndex];
        QJsonArray meshes = geometryResource.data.value(QStringLiteral("meshes")).toArray();
        int suffix = 2;
        const QString originalId = geometryId;
        while (std::any_of(meshes.begin(), meshes.end(), [&geometryId](const QJsonValue& value) {
            return value.toObject().value(QStringLiteral("id")).toString() == geometryId;
        })) geometryId = originalId + QString::number(suffix++);
        geometry.insert(QStringLiteral("id"), geometryId);
        meshes.append(geometry);
        geometryResource.data.insert(QStringLiteral("meshes"), meshes);
        geometryResource.modified = true;

        auto& instanceResource = resources_[instancesIndex];
        QJsonArray instances = instanceResource.data.value(QStringLiteral("instances")).toArray();
        const QString label = primitive == QStringLiteral("cube") ? QStringLiteral("Cube") :
            primitive == QStringLiteral("sphere") ? QStringLiteral("Sphère") :
            primitive == QStringLiteral("cylinder") ? QStringLiteral("Cylindre") : QStringLiteral("Tore");
        QString id = label.toLower();
        suffix = 2;
        while (locations_.contains(id)) id = label.toLower() + QStringLiteral("_%1").arg(suffix++);
        instances.append(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("geometry"), geometryId},
            {QStringLiteral("material"), materialId}, {QStringLiteral("position"), QJsonArray{0, 0.5, 0}},
            {QStringLiteral("size"), QJsonArray{1, 1, 1}}, {QStringLiteral("rotationY"), 0}});
        instanceResource.data.insert(QStringLiteral("instances"), instances);
        instanceResource.modified = true;
        rebuildLocations();
        rebuildTree(id);
        updateWindowTitle();
        schedulePreview();
        statusBar()->showMessage(QStringLiteral("Objet ajouté : %1").arg(label), 4000);
    }

    bool confirmDiscardOrSave() {
        if (!hasUnsavedChanges()) return true;
        QMessageBox box(QMessageBox::Warning, QStringLiteral("Modifications non enregistrées"),
                        QStringLiteral("La scène contient des modifications non enregistrées."),
                        QMessageBox::NoButton, this);
        auto* saveButton = box.addButton(QStringLiteral("Enregistrer"), QMessageBox::AcceptRole);
        auto* discardButton = box.addButton(QStringLiteral("Ignorer"), QMessageBox::DestructiveRole);
        auto* cancelButton = box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(saveButton);
        box.exec();
        if (box.clickedButton() == saveButton) return saveScene();
        if (box.clickedButton() == discardButton) return true;
        Q_UNUSED(cancelButton);
        return false;
    }

    bool hasUnsavedChanges() const {
        for (const auto& resource : resources_)
            if (resource.modified) return true;
        return false;
    }

    QString checkedResourcePath(const QString& relativePath, QString& error) const {
        const QString clean = QDir::cleanPath(relativePath);
        if (QDir::isAbsolutePath(relativePath) || clean == QStringLiteral("..") ||
            clean.startsWith(QStringLiteral("../")) || clean.startsWith(QStringLiteral("..\\"))) {
            error = QStringLiteral("Référence de ressource invalide : %1").arg(relativePath);
            return {};
        }
        const QString absolute = QDir(sceneRoot_).absoluteFilePath(clean);
        const QString canonical = QFileInfo(absolute).canonicalFilePath();
        if (canonical.isEmpty()) {
            error = QStringLiteral("Ressource introuvable : %1").arg(relativePath);
            return {};
        }
        const QString relative = QDir(rootCanonical_).relativeFilePath(canonical);
        if (relative == QStringLiteral("..") || relative.startsWith(QStringLiteral("../")) ||
            relative.startsWith(QStringLiteral("..\\"))) {
            error = QStringLiteral("La ressource sort du dossier de scène : %1").arg(relativePath);
            return {};
        }
        return canonical;
    }

    void loadScene(const QString& path) {
        QJsonObject nextManifest;
        QString error;
        const QString absoluteManifest = QFileInfo(path).canonicalFilePath();
        if (absoluteManifest.isEmpty()) error = QStringLiteral("Le fichier de scène est introuvable.");
        if (absoluteManifest.isEmpty() || !readObjectFile(absoluteManifest, nextManifest, error)) {
            QMessageBox::critical(this, QStringLiteral("Ouverture de scène"), error);
            return;
        }
        if (nextManifest.value(QStringLiteral("format")).toString() !=
                QStringLiteral("m3d-scene-v16") ||
            !nextManifest.value(QStringLiteral("sectors")).isArray()) {
            QMessageBox::warning(this, QStringLiteral("Format incompatible"),
                QStringLiteral("Ce fichier n'est pas un manifeste de scène V16/V17 "
                               "(m3d-scene-v16 avec sectors)."));
            return;
        }

        const QString nextRoot = QFileInfo(absoluteManifest).absolutePath();
        const QString nextCanonical = QFileInfo(nextRoot).canonicalFilePath();
        QVector<ResourceDocument> nextResources;
        QHash<QString, InstanceLocation> nextLocations;
        const auto resolveResource = [&nextRoot, &nextCanonical](const QString& reference,
                                                                 QString& message) {
            const QString clean = QDir::cleanPath(reference);
            if (QDir::isAbsolutePath(reference) || clean == QStringLiteral("..") ||
                clean.startsWith(QStringLiteral("../")) ||
                clean.startsWith(QStringLiteral("..\\"))) {
                message = QStringLiteral("Référence de ressource invalide : %1").arg(reference);
                return QString{};
            }
            const QString absolute = QDir(nextRoot).absoluteFilePath(clean);
            const QString canonical = QFileInfo(absolute).canonicalFilePath();
            if (canonical.isEmpty()) {
                message = QStringLiteral("Ressource introuvable : %1").arg(reference);
                return QString{};
            }
            const QString relative = QDir(nextCanonical).relativeFilePath(canonical);
            if (relative == QStringLiteral("..") || relative.startsWith(QStringLiteral("../")) ||
                relative.startsWith(QStringLiteral("..\\"))) {
                message = QStringLiteral("La ressource sort du dossier de scène : %1").arg(reference);
                return QString{};
            }
            return canonical;
        };

        const QJsonArray sectors = nextManifest.value(QStringLiteral("sectors")).toArray();
        for (const auto& sectorValue : sectors) {
            const QJsonObject sector = sectorValue.toObject();
            const QString sectorId = sector.value(QStringLiteral("id")).toString();
            if (sectorId.isEmpty()) {
                error = QStringLiteral("Un secteur ne possède pas d'identifiant.");
                break;
            }
            for (const QString& kind : {QStringLiteral("geometry"), QStringLiteral("instances"),
                                        QStringLiteral("materials"), QStringLiteral("pbr"),
                                        QStringLiteral("lighting"), QStringLiteral("cameras"),
                                        QStringLiteral("environment")}) {
                const QJsonValue references = sector.value(kind);
                if (references.isUndefined()) continue;
                if (!references.isArray()) {
                    error = QStringLiteral("%1.%2 doit être une liste de fichiers.")
                                .arg(sectorId, kind);
                    break;
                }
                for (const auto& referenceValue : references.toArray()) {
                    const QString relativePath = referenceValue.toString();
                    if (relativePath.isEmpty()) {
                        error = QStringLiteral("Référence de ressource vide dans %1.").arg(sectorId);
                        break;
                    }
                    const QString resourcePath = resolveResource(relativePath, error);
                    if (resourcePath.isEmpty()) break;
                    ResourceDocument resource;
                    resource.sector = sectorId;
                    resource.kind = kind;
                    resource.relativePath = relativePath;
                    if (!readObjectFile(resourcePath, resource.data, error)) break;
                    const QString arrayName = arrayKeyForKind(kind);
                    if (!arrayName.isEmpty() && !resource.data.value(arrayName).isArray()) {
                        error = QStringLiteral("%1 doit contenir un tableau « %2 ».")
                                    .arg(relativePath, arrayName);
                        break;
                    }
                    nextResources.append(resource);
                }
                if (!error.isEmpty()) break;
            }
            if (!error.isEmpty()) break;
        }

        if (error.isEmpty()) {
            QSet<QString> ids;
            for (int resourceIndex = 0; resourceIndex < nextResources.size(); ++resourceIndex) {
                const auto& resource = nextResources[resourceIndex];
                if (resource.kind != QStringLiteral("instances")) continue;
                const QJsonArray instances = resource.data.value(QStringLiteral("instances")).toArray();
                for (int itemIndex = 0; itemIndex < instances.size(); ++itemIndex) {
                    const QString id = instances[itemIndex].toObject()
                                           .value(QStringLiteral("id")).toString();
                    if (id.isEmpty() || ids.contains(id)) {
                        error = QStringLiteral("Identifiant d'objet vide ou dupliqué : %1").arg(id);
                        break;
                    }
                    ids.insert(id);
                    nextLocations.insert(id, {resourceIndex, itemIndex});
                }
                if (!error.isEmpty()) break;
            }
        }
        if (!error.isEmpty()) {
            QMessageBox::critical(this, QStringLiteral("Scène illisible"), error);
            return;
        }

        stopEngine();
        previewOrbitYaw_ = 0.0f;
        previewOrbitPitch_ = 0.0f;
        previewZoom_ = 1.0f;
        {
            const QSignalBlocker blocker(isolateSelectedCheck_);
            isolateSelectedCheck_->setChecked(false);
            isolateSelectedCheck_->setEnabled(false);
        }
        sceneRoot_ = nextRoot;
        rootCanonical_ = nextCanonical;
        manifestPath_ = absoluteManifest;
        manifest_ = nextManifest;
        resources_ = std::move(nextResources);
        locations_ = std::move(nextLocations);
        populateMaterialTree();
        rebuildTree();
        sceneLabel_->setText(QStringLiteral("%1\n%2")
            .arg(manifest_.value(QStringLiteral("name")).toString(QFileInfo(sceneRoot_).fileName()),
                 manifestPath_));
        statusBar()->showMessage(QStringLiteral("Scène chargée — %1 objets")
                                     .arg(locations_.size()), 8000);
        updateWindowTitle();
        schedulePreview();
    }

    void rebuildTree(const QString& selectId = {},
                     const QString& selectKind = QStringLiteral("instances")) {
        tree_->blockSignals(true);
        tree_->clear();
        QHash<QString, QTreeWidgetItem*> categories;
        QHash<QString, QTreeWidgetItem*> sectors;
        QTreeWidgetItem* wanted = nullptr;
        const auto categoryFor = [](const QString& kind) {
            if (kind == QStringLiteral("instances")) return QStringLiteral("Objets");
            if (kind == QStringLiteral("geometry")) return QStringLiteral("Maillages");
            if (kind == QStringLiteral("materials")) return QString{};
            if (kind == QStringLiteral("cameras")) return QStringLiteral("Caméras");
            if (kind == QStringLiteral("lighting")) return QStringLiteral("Lumières");
            return QString{};
        };
        for (int resourceIndex = 0; resourceIndex < resources_.size(); ++resourceIndex) {
            const auto& resource = resources_[resourceIndex];
            const QString categoryName = categoryFor(resource.kind);
            const QString arrayName = arrayKeyForKind(resource.kind);
            if (categoryName.isEmpty() || arrayName.isEmpty()) continue;
            auto* category = categories.value(categoryName, nullptr);
            if (!category) {
                category = new QTreeWidgetItem(tree_, {categoryName});
                category->setExpanded(true);
                categories.insert(categoryName, category);
            }
            const QString sectorKey = categoryName + QLatin1Char('\n') + resource.sector;
            auto* sectorItem = sectors.value(sectorKey, nullptr);
            if (!sectorItem) {
                sectorItem = new QTreeWidgetItem(category, {resource.sector});
                sectorItem->setExpanded(true);
                sectors.insert(sectorKey, sectorItem);
            }
            const QJsonArray entries = resource.data.value(arrayName).toArray();
            for (int itemIndex = 0; itemIndex < entries.size(); ++itemIndex) {
                const QJsonObject object = entries[itemIndex].toObject();
                QString id = object.value(QStringLiteral("id")).toString();
                if (id.isEmpty()) id = QStringLiteral("%1 · %2").arg(resource.relativePath).arg(itemIndex + 1);
                QString label = id;
                if (resource.kind == QStringLiteral("instances")) {
                    const QString geometry = object.value(QStringLiteral("geometry")).toString();
                    if (!geometry.isEmpty()) label += QStringLiteral("  ·  ") + geometry;
                } else if (resource.kind == QStringLiteral("geometry")) {
                    label += QStringLiteral("  ·  ") + object.value(QStringLiteral("type")).toString();
                }
                if (resource.modified) label.prepend(QStringLiteral("● "));
                auto* item = new QTreeWidgetItem(sectorItem, {label});
                item->setData(0, Qt::UserRole, resourceIndex);
                item->setData(0, Qt::UserRole + 1, itemIndex);
                item->setData(0, Qt::UserRole + 2, id);
                item->setData(0, Qt::UserRole + 3, resource.kind);
                if (resource.kind == selectKind && id == selectId) wanted = item;
            }
        }
        tree_->blockSignals(false);
        if (wanted) {
            tree_->setCurrentItem(wanted);
        } else {
            const auto objects = categories.value(QStringLiteral("Objets"));
            if (objects && objects->childCount() > 0 && objects->child(0)->childCount() > 0)
                tree_->setCurrentItem(objects->child(0)->child(0));
            else if (tree_->topLevelItemCount() > 0) {
                auto* firstCategory = tree_->topLevelItem(0);
                if (firstCategory->childCount() > 0 && firstCategory->child(0)->childCount() > 0)
                    tree_->setCurrentItem(firstCategory->child(0)->child(0));
                else displaySelection(nullptr);
            } else displaySelection(nullptr);
        }
    }

    QString selectedKind() const {
        const auto* item = tree_->currentItem();
        return item ? item->data(0, Qt::UserRole + 3).toString() : QString{};
    }

    int selectedResourceIndex() const {
        const auto* item = tree_->currentItem();
        return item && !selectedKind().isEmpty()
            ? item->data(0, Qt::UserRole).toInt() : -1;
    }

    int selectedEntryIndex() const {
        const auto* item = tree_->currentItem();
        return item && !selectedKind().isEmpty()
            ? item->data(0, Qt::UserRole + 1).toInt() : -1;
    }

    QJsonObject selectedResourceItemObject() const {
        const int resourceIndex = selectedResourceIndex();
        const int entryIndex = selectedEntryIndex();
        if (resourceIndex < 0 || resourceIndex >= resources_.size()) return {};
        const QString arrayName = arrayKeyForKind(resources_[resourceIndex].kind);
        if (arrayName.isEmpty()) return {};
        const QJsonArray entries = resources_[resourceIndex].data.value(arrayName).toArray();
        if (entryIndex < 0 || entryIndex >= entries.size()) return {};
        return entries[entryIndex].toObject();
    }

    QJsonObject selectedObject() const {
        return selectedKind() == QStringLiteral("instances")
            ? selectedResourceItemObject() : QJsonObject{};
    }

    void markResourceModified(int resourceIndex) {
        if (resourceIndex < 0 || resourceIndex >= resources_.size()) return;
        resources_[resourceIndex].modified = true;
        auto* item = tree_->currentItem();
        if (item && item->parent() && item->data(0, Qt::UserRole).toInt() == resourceIndex &&
            !item->text(0).startsWith(QStringLiteral("● ")))
            item->setText(0, QStringLiteral("● ") + item->text(0));
        updateWindowTitle();
        schedulePreview();
    }

    bool storeSelectedResourceItem(const QJsonObject& updated) {
        const int resourceIndex = selectedResourceIndex();
        const int entryIndex = selectedEntryIndex();
        if (resourceIndex < 0 || resourceIndex >= resources_.size()) return false;
        auto& resource = resources_[resourceIndex];
        const QString arrayName = arrayKeyForKind(resource.kind);
        QJsonArray entries = resource.data.value(arrayName).toArray();
        if (arrayName.isEmpty() || entryIndex < 0 || entryIndex >= entries.size()) return false;
        entries[entryIndex] = updated;
        resource.data.insert(arrayName, entries);
        markResourceModified(resourceIndex);
        return true;
    }

    void populateReferenceCombo(QComboBox* combo, const QString& kind,
                                const QString& currentId) {
        combo->clear();
        for (const auto& resource : resources_) {
            if (resource.kind != kind) continue;
            const QJsonArray entries = resource.data.value(arrayKeyForKind(kind)).toArray();
            for (const auto& entry : entries) {
                const QString id = entry.toObject().value(QStringLiteral("id")).toString();
                if (!id.isEmpty()) combo->addItem(id, id);
            }
        }
        if (!currentId.isEmpty() && combo->findData(currentId) < 0)
            combo->addItem(currentId + QStringLiteral(" (introuvable)"), currentId);
        const int selected = combo->findData(currentId);
        if (selected >= 0) combo->setCurrentIndex(selected);
    }

    void displaySelection(QTreeWidgetItem* item) {
        loadingControls_ = true;
        const QString kind = item ? item->data(0, Qt::UserRole + 3).toString() : QString{};
        const bool validObject = kind == QStringLiteral("instances");
        for (auto* field : positionFields_) field->setEnabled(validObject);
        for (auto* field : sizeFields_) field->setEnabled(validObject);
        rotationField_->setEnabled(validObject);
        geometryChoice_->setEnabled(validObject);
        materialChoice_->setEnabled(validObject);
        vertexIndex_->setEnabled(false);
        faceIndex_->setEnabled(false);
        for (auto* field : vertexFields_) field->setEnabled(false);
        for (auto* field : faceFields_) field->setEnabled(false);
        for (auto* field : {roughnessField_, metallicField_, transmissionField_,
                            reflectivityField_, iorField_, emissionIntensityField_})
            field->setEnabled(false);
        for (auto* field : emissionColorFields_) field->setEnabled(false);
        emissionEnabled_->setEnabled(false);
        baseColorButton_->setEnabled(false);

        if (validObject) {
            const auto object = selectedObject();
            objectLabel_->setText(QStringLiteral("%1\nMaillage : %2\nMatériau : %3")
                .arg(object.value(QStringLiteral("id")).toString(),
                     object.value(QStringLiteral("geometry")).toString(),
                     object.value(QStringLiteral("material")).toString()));
            const auto vector = [](const QJsonValue& value, int axis, double fallback) {
                const QJsonArray values = value.toArray();
                return axis < values.size() && values[axis].isDouble()
                    ? values[axis].toDouble() : fallback;
            };
            for (int axis = 0; axis < 3; ++axis) {
                const QSignalBlocker blockPosition(positionFields_[size_t(axis)]);
                const QSignalBlocker blockSize(sizeFields_[size_t(axis)]);
                positionFields_[size_t(axis)]->setValue(
                    vector(object.value(QStringLiteral("position")), axis, 0.0));
                sizeFields_[size_t(axis)]->setValue(std::max(
                    0.001, vector(object.value(QStringLiteral("size")), axis, 1.0)));
            }
            {
                const QSignalBlocker blocker(rotationField_);
                rotationField_->setValue(object.value(QStringLiteral("rotationY")).toDouble(0.0));
            }
            populateReferenceCombo(geometryChoice_, QStringLiteral("geometry"),
                                   object.value(QStringLiteral("geometry")).toString());
            populateReferenceCombo(materialChoice_, QStringLiteral("materials"),
                                   object.value(QStringLiteral("material")).toString());
            inspectorTabs_->setCurrentIndex(0);
        } else {
            for (auto* field : positionFields_) field->setEnabled(false);
            for (auto* field : sizeFields_) field->setEnabled(false);
            objectLabel_->setText(QStringLiteral("Sélectionnez un objet pour modifier sa position, "
                                                  "ses dimensions, son maillage ou son matériau."));
            geometryChoice_->clear();
            materialChoice_->clear();
            if (kind == QStringLiteral("geometry")) {
                inspectorTabs_->setCurrentIndex(1);
                loadSelectedGeometry();
            } else if (!kind.isEmpty()) {
                inspectorTabs_->setCurrentIndex(0);
                objectLabel_->setText(QStringLiteral("%1 sélectionné.").arg(kind));
            }
        }
        loadingControls_ = false;
    }

    void loadSelectedGeometry() {
        const QJsonObject geometry = selectedResourceItemObject();
        const QString id = geometry.value(QStringLiteral("id")).toString();
        const QString type = geometry.value(QStringLiteral("type")).toString();
        const QJsonArray vertices = geometry.value(QStringLiteral("vertices")).toArray();
        const QJsonArray faces = geometry.value(QStringLiteral("faces")).toArray();
        if (type == QStringLiteral("triangle_mesh") && !vertices.isEmpty()) {
            meshInfo_->setText(QStringLiteral("%1\nMaillage triangulé · %2 sommets · %3 faces")
                .arg(id).arg(vertices.size()).arg(faces.size()));
            vertexIndex_->setRange(0, int(vertices.size()) - 1);
            vertexIndex_->setEnabled(true);
            for (auto* field : vertexFields_) field->setEnabled(true);
            faceIndex_->setRange(0, std::max(0, int(faces.size()) - 1));
            const bool hasFaces = !faces.isEmpty();
            faceIndex_->setEnabled(hasFaces);
            for (auto* field : faceFields_) field->setEnabled(hasFaces);
            displaySelectedVertex();
            displaySelectedFace();
        } else {
            meshInfo_->setText(QStringLiteral("%1\nMaillage primitif : %2\n"
                                               "Ses dimensions se règlent depuis l'onglet Objet.")
                .arg(id, type.isEmpty() ? QStringLiteral("type inconnu") : type));
            vertexIndex_->setRange(0, 0);
            faceIndex_->setRange(0, 0);
            faceIndex_->setEnabled(false);
            for (auto* field : vertexFields_) field->setEnabled(false);
            for (auto* field : faceFields_) field->setEnabled(false);
        }
    }

    void displaySelectedVertex() {
        if (selectedKind() != QStringLiteral("geometry")) return;
        const QJsonObject geometry = selectedResourceItemObject();
        const QJsonArray vertices = geometry.value(QStringLiteral("vertices")).toArray();
        const int index = vertexIndex_->value();
        if (index < 0 || index >= vertices.size()) return;
        const QJsonArray position = vertices[index].toArray();
        loadingControls_ = true;
        for (int axis = 0; axis < 3; ++axis) {
            const QSignalBlocker blocker(vertexFields_[size_t(axis)]);
            vertexFields_[size_t(axis)]->setValue(
                axis < position.size() ? position[axis].toDouble() : 0.0);
        }
        loadingControls_ = false;
    }

    void applyVertexEdit() {
        if (selectedKind() != QStringLiteral("geometry")) return;
        QJsonObject geometry = selectedResourceItemObject();
        if (geometry.value(QStringLiteral("type")).toString() != QStringLiteral("triangle_mesh")) {
            statusBar()->showMessage(QStringLiteral("Ce maillage primitif n'a pas de sommets éditables."), 5000);
            return;
        }
        QJsonArray vertices = geometry.value(QStringLiteral("vertices")).toArray();
        const int index = vertexIndex_->value();
        if (index < 0 || index >= vertices.size()) return;
        QJsonArray position;
        for (auto* field : vertexFields_) position.append(field->value());
        vertices[index] = position;
        geometry.insert(QStringLiteral("vertices"), vertices);
        geometry.remove(QStringLiteral("normals"));
        if (!storeSelectedResourceItem(geometry)) return;
        meshInfo_->setText(QStringLiteral("%1\nSommet %2 modifié · %3 sommets · %4 faces")
            .arg(geometry.value(QStringLiteral("id")).toString())
            .arg(index).arg(vertices.size())
            .arg(geometry.value(QStringLiteral("faces")).toArray().size()));
        statusBar()->showMessage(QStringLiteral("Maillage modifié — l'aperçu va être recalculé."), 5000);
    }

    void displaySelectedFace() {
        if (selectedKind() != QStringLiteral("geometry")) return;
        const QJsonObject geometry = selectedResourceItemObject();
        const QJsonArray faces = geometry.value(QStringLiteral("faces")).toArray();
        const int index = faceIndex_->value();
        if (index < 0 || index >= faces.size()) return;
        const QJsonArray corners = faces[index].toArray();
        loadingControls_ = true;
        for (int corner = 0; corner < 3; ++corner) {
            const QSignalBlocker blocker(faceFields_[size_t(corner)]);
            faceFields_[size_t(corner)]->setRange(0, std::max(
                0, int(geometry.value(QStringLiteral("vertices")).toArray().size()) - 1));
            faceFields_[size_t(corner)]->setValue(
                corner < corners.size() ? corners[corner].toInt() : 0);
        }
        loadingControls_ = false;
    }

    void applyFaceEdit() {
        if (selectedKind() != QStringLiteral("geometry")) return;
        QJsonObject geometry = selectedResourceItemObject();
        if (geometry.value(QStringLiteral("type")).toString() != QStringLiteral("triangle_mesh"))
            return;
        QJsonArray faces = geometry.value(QStringLiteral("faces")).toArray();
        const QJsonArray vertices = geometry.value(QStringLiteral("vertices")).toArray();
        const int index = faceIndex_->value();
        if (index < 0 || index >= faces.size() || vertices.isEmpty()) return;
        QJsonArray corners;
        for (auto* field : faceFields_) {
            if (field->value() < 0 || field->value() >= vertices.size()) {
                statusBar()->showMessage(QStringLiteral("Un indice de sommet dépasse le maillage."), 5000);
                return;
            }
            corners.append(field->value());
        }
        faces[index] = corners;
        geometry.insert(QStringLiteral("faces"), faces);
        geometry.remove(QStringLiteral("normals"));
        if (!storeSelectedResourceItem(geometry)) return;
        meshInfo_->setText(QStringLiteral("%1\nTriangle %2 modifié · %3 sommets · %4 faces")
            .arg(geometry.value(QStringLiteral("id")).toString())
            .arg(index).arg(vertices.size()).arg(faces.size()));
        statusBar()->showMessage(QStringLiteral("Triangle modifié — l'aperçu va être recalculé."), 5000);
    }

    void populateMaterialTree() {
        if (!materialTree_) return;
        materialTree_->clear();
        bool hasSceneMaterials = false;
        for (int resourceIndex = 0; resourceIndex < resources_.size(); ++resourceIndex) {
            const auto& resource = resources_[resourceIndex];
            if (resource.kind != QStringLiteral("materials")) continue;
            const QJsonArray materials = resource.data.value(QStringLiteral("materials")).toArray();
            for (int entryIndex = 0; entryIndex < materials.size(); ++entryIndex) {
                const QJsonObject material = materials[entryIndex].toObject();
                const QString id = material.value(QStringLiteral("id")).toString();
                if (id.isEmpty()) continue;
                auto* item = new QTreeWidgetItem(materialTree_, {id});
                item->setData(0, Qt::UserRole, resourceIndex);
                item->setData(0, Qt::UserRole + 1, entryIndex);
                hasSceneMaterials = true;
            }
        }
        if (!hasSceneMaterials) {
            QJsonObject catalogue;
            QString error;
            const QString path = QDir(QCoreApplication::applicationDirPath()).filePath(
                QStringLiteral("materials/shared_material_catalogue.json"));
            if (readObjectFile(path, catalogue, error)) {
                QJsonArray entries = catalogue.value(QStringLiteral("profiles")).toArray();
                for (const QJsonValue& value : catalogue.value(QStringLiteral("verifiedProducts")).toArray())
                    entries.append(value);
                for (int i = 0; i < entries.size(); ++i) {
                    const QJsonObject material = entries[i].toObject();
                    const QString name = material.value(QStringLiteral("name")).toString();
                    if (name.isEmpty()) continue;
                    auto* item = new QTreeWidgetItem(materialTree_, {name});
                    item->setData(0, Qt::UserRole, -2);
                    item->setData(0, Qt::UserRole + 1, i);
                }
            }
        }
        if (materialTree_->topLevelItemCount() > 0) {
            materialTree_->setCurrentItem(materialTree_->topLevelItem(0));
        } else {
            materialResourceIndex_ = -1;
            materialEntryIndex_ = -1;
            materialInfo_->setText(QStringLiteral("Cette scène ne contient aucun matériau."));
            for (auto* field : {roughnessField_, metallicField_, transmissionField_,
                                reflectivityField_, iorField_, emissionIntensityField_})
                field->setEnabled(false);
            for (auto* field : emissionColorFields_) field->setEnabled(false);
            emissionEnabled_->setEnabled(false);
            baseColorButton_->setEnabled(false);
        }
    }

    void showMaterialEditor() {
        if (!materialWindow_) return;
        populateMaterialTree();
        materialWindow_->show();
        materialWindow_->raise();
        materialWindow_->activateWindow();
    }

    void loadMaterial(int resourceIndex, int entryIndex) {
        if (resourceIndex == -2) {
            QJsonObject catalogue;
            QString error;
            const QString path = QDir(QCoreApplication::applicationDirPath()).filePath(
                QStringLiteral("materials/shared_material_catalogue.json"));
            if (!readObjectFile(path, catalogue, error)) return;
            QJsonArray entries = catalogue.value(QStringLiteral("profiles")).toArray();
            for (const QJsonValue& value : catalogue.value(QStringLiteral("verifiedProducts")).toArray())
                entries.append(value);
            if (entryIndex < 0 || entryIndex >= entries.size()) return;
            const QJsonObject item = entries[entryIndex].toObject();
            const QString category = item.value(QStringLiteral("category")).toString();
            const QString manufacturer = item.value(QStringLiteral("manufacturer")).toString();
            QString details = QStringLiteral("Bibliothèque commune WARP · %1")
                .arg(category.isEmpty() ? QStringLiteral("matériau") : category);
            if (!manufacturer.isEmpty()) details += QStringLiteral("\nFabricant : %1").arg(manufacturer);
            const QJsonObject thermal = item.value(QStringLiteral("thermal")).toObject();
            if (!thermal.isEmpty()) {
                details += QStringLiteral("\nConductivité : %1 W/(m·K)")
                    .arg(thermal.value(QStringLiteral("conductivity_W_mK")).toDouble(), 0, 'g', 4);
                details += QStringLiteral("\nChaleur massique : %1 J/(kg·K)")
                    .arg(thermal.value(QStringLiteral("specificHeat_J_kgK")).toDouble(), 0, 'g', 5);
            }
            const QJsonObject declared = item.value(QStringLiteral("declaredProperties")).toObject();
            if (!declared.isEmpty()) {
                details += QStringLiteral("\nDonnées produit : %1")
                    .arg(QString::fromUtf8(QJsonDocument(declared).toJson(QJsonDocument::Compact)));
            }
            details += QStringLiteral("\n\nCréez une scène pour obtenir ces matériaux dans son éditeur.");
            materialInfo_->setText(details);
            for (auto* field : {roughnessField_, metallicField_, transmissionField_,
                                reflectivityField_, iorField_, emissionIntensityField_})
                field->setEnabled(false);
            for (auto* field : emissionColorFields_) field->setEnabled(false);
            emissionEnabled_->setEnabled(false);
            baseColorButton_->setEnabled(false);
            materialResourceIndex_ = -1;
            materialEntryIndex_ = -1;
            return;
        }
        if (resourceIndex < 0 || resourceIndex >= resources_.size()) return;
        const auto& resource = resources_[resourceIndex];
        if (resource.kind != QStringLiteral("materials")) return;
        const QJsonArray materials = resource.data.value(QStringLiteral("materials")).toArray();
        if (entryIndex < 0 || entryIndex >= materials.size()) return;
        materialResourceIndex_ = resourceIndex;
        materialEntryIndex_ = entryIndex;
        const QJsonObject material = materials[entryIndex].toObject();
        const QString id = material.value(QStringLiteral("id")).toString();
        materialInfo_->setText(QStringLiteral("%1\nLes changements mettent à jour les objets qui utilisent ce matériau.")
                                   .arg(id));
        const QJsonArray color = material.value(QStringLiteral("baseColor")).toArray();
        baseColor_ = QColor::fromRgbF(
            color.size() > 0 ? color[0].toDouble(0.7) : 0.7,
            color.size() > 1 ? color[1].toDouble(0.7) : 0.7,
            color.size() > 2 ? color[2].toDouble(0.7) : 0.7);
        updateColorButton();
        const double metal = material.value(QStringLiteral("metallic")).toDouble(0.0);
        const auto setField = [](QDoubleSpinBox* field, double value) {
            const QSignalBlocker blocker(field);
            field->setValue(value);
            field->setEnabled(true);
        };
        setField(roughnessField_, material.value(QStringLiteral("roughness")).toDouble(0.72));
        setField(metallicField_, metal);
        setField(transmissionField_, material.value(QStringLiteral("transmission")).toDouble(0.0));
        setField(reflectivityField_, material.value(QStringLiteral("reflectivity"))
            .toDouble(0.04 + metal * 0.80));
        setField(iorField_, material.value(QStringLiteral("ior")).toDouble(1.5));
        const QJsonObject emission = material.value(QStringLiteral("emission")).toObject();
        const QJsonArray emissionColor = emission.value(QStringLiteral("color")).toArray();
        for (int axis = 0; axis < 3; ++axis) {
            const QSignalBlocker blocker(emissionColorFields_[size_t(axis)]);
            emissionColorFields_[size_t(axis)]->setValue(
                axis < emissionColor.size() ? emissionColor[axis].toDouble(1.0) : 1.0);
        }
        setField(emissionIntensityField_,
                 emission.value(QStringLiteral("intensity")).toDouble(0.0));
        {
            const QSignalBlocker blocker(emissionEnabled_);
            emissionEnabled_->setChecked(material.contains(QStringLiteral("emission")));
        }
        emissionEnabled_->setEnabled(true);
        updateEmissionControls();
        baseColorButton_->setEnabled(true);
    }

    void updateColorButton() {
        baseColorButton_->setStyleSheet(QStringLiteral(
            "QPushButton { background-color: %1; color: %2; }")
            .arg(baseColor_.name())
            .arg(baseColor_.lightness() > 140 ? QStringLiteral("#111820")
                                               : QStringLiteral("#f1f5f8")));
    }

    void updateEmissionControls() {
        const bool enabled = emissionEnabled_->isEnabled() && emissionEnabled_->isChecked();
        emissionIntensityField_->setEnabled(enabled);
        for (auto* field : emissionColorFields_) field->setEnabled(enabled);
    }

    void applyMaterialEditor() {
        if (loadingControls_ || materialResourceIndex_ < 0 ||
            materialResourceIndex_ >= resources_.size()) return;
        auto& resource = resources_[materialResourceIndex_];
        if (resource.kind != QStringLiteral("materials")) return;
        QJsonArray materials = resource.data.value(QStringLiteral("materials")).toArray();
        if (materialEntryIndex_ < 0 || materialEntryIndex_ >= materials.size()) return;
        QJsonObject material = materials[materialEntryIndex_].toObject();
        QJsonArray color{baseColor_.redF(), baseColor_.greenF(), baseColor_.blueF()};
        material.insert(QStringLiteral("baseColor"), color);
        material.insert(QStringLiteral("roughness"), roughnessField_->value());
        material.insert(QStringLiteral("metallic"), metallicField_->value());
        material.insert(QStringLiteral("transmission"), transmissionField_->value());
        material.insert(QStringLiteral("reflectivity"), reflectivityField_->value());
        material.insert(QStringLiteral("ior"), iorField_->value());
        if (emissionEnabled_->isChecked()) {
            QJsonArray emissionColor;
            for (auto* field : emissionColorFields_) emissionColor.append(field->value());
            QJsonObject emission;
            emission.insert(QStringLiteral("color"), emissionColor);
            emission.insert(QStringLiteral("intensity"), emissionIntensityField_->value());
            material.insert(QStringLiteral("emission"), emission);
        } else {
            material.remove(QStringLiteral("emission"));
        }
        materials[materialEntryIndex_] = material;
        resource.data.insert(QStringLiteral("materials"), materials);
        resource.modified = true;
        updateWindowTitle();
        if (materialTree_) {
            for (int i = 0; i < materialTree_->topLevelItemCount(); ++i) {
                auto* item = materialTree_->topLevelItem(i);
                if (item->data(0, Qt::UserRole).toInt() == materialResourceIndex_ &&
                    item->data(0, Qt::UserRole + 1).toInt() == materialEntryIndex_) {
                    const QString label = material.value(QStringLiteral("id")).toString();
                    if (!item->text(0).startsWith(QStringLiteral("● ")))
                        item->setText(0, QStringLiteral("● %1").arg(label));
                    break;
                }
            }
        }
        schedulePreview();
        statusBar()->showMessage(QStringLiteral("Matériau modifié — aperçu programmé."), 4000);
    }

    void updateSelectedTransform() {
        if (loadingControls_ || selectedKind() != QStringLiteral("instances")) return;
        QJsonObject object = selectedObject();
        QJsonArray position = object.value(QStringLiteral("position")).toArray();
        QJsonArray size = object.value(QStringLiteral("size")).toArray();
        for (int axis = 0; axis < 3; ++axis) {
            position = setVectorComponent(position, axis, positionFields_[size_t(axis)]->value());
            size = setVectorComponent(size, axis, sizeFields_[size_t(axis)]->value());
        }
        object.insert(QStringLiteral("position"), position);
        object.insert(QStringLiteral("size"), size);
        object.insert(QStringLiteral("rotationY"), rotationField_->value());
        storeSelectedResourceItem(object);
        const auto* item = tree_->currentItem();
        if (item) {
            auto* mutableItem = const_cast<QTreeWidgetItem*>(item);
            mutableItem->setText(0, QStringLiteral("● %1  ·  %2")
                .arg(object.value(QStringLiteral("id")).toString(),
                     object.value(QStringLiteral("geometry")).toString()));
        }
    }

    void updateSelectedReference(const QString& field, QComboBox* combo) {
        if (loadingControls_ || selectedKind() != QStringLiteral("instances") ||
            combo->currentIndex() < 0) return;
        QJsonObject object = selectedObject();
        const QString value = combo->currentData().toString();
        if (value.isEmpty() || object.value(field).toString() == value) return;
        object.insert(field, value);
        if (!storeSelectedResourceItem(object)) return;
        objectLabel_->setText(QStringLiteral("%1\nMaillage : %2\nMatériau : %3")
            .arg(object.value(QStringLiteral("id")).toString(),
                 object.value(QStringLiteral("geometry")).toString(),
                 object.value(QStringLiteral("material")).toString()));
        auto* item = tree_->currentItem();
        if (item) item->setText(0, QStringLiteral("● %1  ·  %2")
            .arg(object.value(QStringLiteral("id")).toString(),
                 object.value(QStringLiteral("geometry")).toString()));
    }

    m3d::v16::SceneDatabase snapshotDatabase() const {
        m3d::v16::SceneDatabase database;
        database.name = manifest_.value(QStringLiteral("name")).toString();
        database.revision = manifest_.value(QStringLiteral("revision")).toString();
        database.manifest = manifest_;
        database.rootPath = sceneRoot_;
        const QStringList kinds{QStringLiteral("geometry"), QStringLiteral("instances"),
            QStringLiteral("materials"), QStringLiteral("pbr"), QStringLiteral("lighting"),
            QStringLiteral("cameras"), QStringLiteral("environment")};
        for (const auto& sectorValue : manifest_.value(QStringLiteral("sectors")).toArray()) {
            const QJsonObject sectorObject = sectorValue.toObject();
            m3d::v16::Sector sector;
            sector.id = sectorObject.value(QStringLiteral("id")).toString();
            for (const QString& kind : kinds) {
                for (const auto& referenceValue : sectorObject.value(kind).toArray()) {
                    const QString relativePath = referenceValue.toString();
                    for (const auto& document : resources_) {
                        if (document.sector != sector.id || document.kind != kind ||
                            document.relativePath != relativePath) continue;
                        m3d::v16::Resource resource;
                        resource.path = document.relativePath;
                        resource.data = document.data;
                        sector.resources[kind].push_back(std::move(resource));
                        break;
                    }
                }
            }
            database.sectors.push_back(std::move(sector));
        }
        return database;
    }

    void schedulePreview() {
        if (manifestPath_.isEmpty() || !previewTimer_) return;
        ++previewGeneration_;
        previewPending_ = true;
        previewState_->setText(QStringLiteral("Modification détectée — rendu programmé…"));
        previewTimer_->start();
    }

    void renderPreviewNow() {
        if (manifestPath_.isEmpty()) return;
        bool hasInstances = false;
        for (const auto& resource : resources_) {
            if (resource.kind == QStringLiteral("instances") &&
                !resource.data.value(QStringLiteral("instances")).toArray().isEmpty()) {
                hasInstances = true;
                break;
            }
        }
        if (!hasInstances) {
            previewCanvas_->setPlaceholder(QStringLiteral("Scène vide · ajoutez un objet depuis « Ajouter »."));
            previewState_->setText(QStringLiteral("Grille 3D · aucun objet"));
            return;
        }
        if (previewTimer_) previewTimer_->stop();
        if (previewWatcher_ && previewWatcher_->isRunning()) {
            previewPending_ = true;
            return;
        }
        previewPending_ = false;
        const quint64 generation = previewGeneration_;
        const auto database = snapshotDatabase();
        PreviewSettings settings;
        settings.mode = static_cast<PreviewMode>(previewModeChoice_->currentData().toInt());
        settings.isolateSelected = isolateSelectedCheck_->isChecked() &&
            selectedKind() == QStringLiteral("instances");
        settings.selectedObjectId = tree_->currentItem()
            ? tree_->currentItem()->data(0, Qt::UserRole + 2).toString() : QString{};
        settings.orbitYaw = previewOrbitYaw_;
        settings.orbitPitch = previewOrbitPitch_;
        settings.zoom = previewZoom_;
        previewCanvas_->setPlaceholder(QStringLiteral("Le moteur prépare la vue…"));
        previewState_->setText(QStringLiteral("Calcul de l'aperçu…"));
        const QSize resolution(960, 540);
        previewWatcher_->setFuture(QtConcurrent::run([database, generation, resolution, settings] {
            return renderScenePreview(database, generation, resolution, settings);
        }));
    }

    bool saveScene() {
        if (manifestPath_.isEmpty()) {
            statusBar()->showMessage(QStringLiteral("Ouvrez une scène avant de l'enregistrer."), 5000);
            return false;
        }
        const QString selectedId = tree_->currentItem()
            ? tree_->currentItem()->data(0, Qt::UserRole + 2).toString() : QString{};
        const QString currentKind = selectedKind();
        for (auto& resource : resources_) {
            if (!resource.modified) continue;
            QString error;
            const QString path = checkedResourcePath(resource.relativePath, error);
            if (path.isEmpty() || !writeObjectFile(path, resource.data, error)) {
                QMessageBox::critical(this, QStringLiteral("Enregistrement impossible"), error);
                rebuildTree(selectedId, currentKind);
                updateWindowTitle();
                return false;
            }
            resource.modified = false;
        }
        rebuildTree(selectedId, currentKind);
        updateWindowTitle();
        statusBar()->showMessage(QStringLiteral("Scène enregistrée dans %1").arg(sceneRoot_), 6000);
        return true;
    }

    void saveSceneCopy() {
        if (manifestPath_.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("Copie de scène"),
                                     QStringLiteral("Ouvrez d'abord une scène."));
            return;
        }
        const QString parent = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Choisir le dossier de destination"),
            QFileInfo(sceneRoot_).absolutePath());
        if (parent.isEmpty()) return;
        bool accepted = false;
        const QString defaultName = QFileInfo(sceneRoot_).fileName() + QStringLiteral("-edition");
        const QString folderName = QInputDialog::getText(
            this, QStringLiteral("Nom de la copie"), QStringLiteral("Nouveau dossier de scène"),
            QLineEdit::Normal, defaultName, &accepted).trimmed();
        if (!accepted || folderName.isEmpty()) return;
        if (QFileInfo(folderName).fileName() != folderName ||
            folderName == QStringLiteral(".") || folderName == QStringLiteral("..")) {
            QMessageBox::warning(this, QStringLiteral("Nom invalide"),
                                 QStringLiteral("Choisissez un nom de dossier simple."));
            return;
        }
        const QString destination = QDir(parent).filePath(folderName);
        QString copyError;
        if (!copyDirectoryTree(sceneRoot_, destination, copyError)) {
            QMessageBox::critical(this, QStringLiteral("Copie impossible"), copyError);
            return;
        }
        const QString targetManifest = QDir(destination).filePath(QFileInfo(manifestPath_).fileName());
        sceneRoot_ = destination;
        rootCanonical_ = QFileInfo(destination).canonicalFilePath();
        manifestPath_ = targetManifest;
        if (!saveScene()) return;
        sceneLabel_->setText(QStringLiteral("%1\n%2")
            .arg(manifest_.value(QStringLiteral("name")).toString(folderName), manifestPath_));
        updateWindowTitle();
        schedulePreview();
        statusBar()->showMessage(QStringLiteral("Copie de travail créée : %1").arg(destination), 8000);
    }

    void duplicateSelected() {
        auto* item = tree_->currentItem();
        if (!item || selectedKind() != QStringLiteral("instances")) {
            statusBar()->showMessage(QStringLiteral("Sélectionnez un objet à dupliquer."), 4000);
            return;
        }
        const int resourceIndex = item->data(0, Qt::UserRole).toInt();
        const int itemIndex = item->data(0, Qt::UserRole + 1).toInt();
        if (resourceIndex < 0 || resourceIndex >= resources_.size()) return;
        auto& resource = resources_[resourceIndex];
        QJsonArray instances = resource.data.value(QStringLiteral("instances")).toArray();
        if (itemIndex < 0 || itemIndex >= instances.size()) return;
        QJsonObject copy = instances[itemIndex].toObject();
        const QString originalId = copy.value(QStringLiteral("id")).toString();
        QString newId = originalId + QStringLiteral("_copy");
        int suffix = 2;
        while (locations_.contains(newId)) newId = originalId + QStringLiteral("_copy%1").arg(suffix++);
        copy.insert(QStringLiteral("id"), newId);
        QJsonArray position = copy.value(QStringLiteral("position")).toArray();
        position = setVectorComponent(position, 0,
            (position.size() > 0 ? position[0].toDouble() : 0.0) + 1.0);
        copy.insert(QStringLiteral("position"), position);
        instances.append(copy);
        resource.data.insert(QStringLiteral("instances"), instances);
        resource.modified = true;
        locations_.insert(newId, {resourceIndex, int(instances.size() - 1)});
        rebuildTree(newId);
        updateWindowTitle();
        schedulePreview();
        statusBar()->showMessage(QStringLiteral("Objet dupliqué : %1").arg(newId), 5000);
    }

    void removeSelected() {
        auto* item = tree_->currentItem();
        if (!item || selectedKind() != QStringLiteral("instances")) return;
        const QString id = item->data(0, Qt::UserRole + 2).toString();
        if (locations_.size() <= 1) {
            QMessageBox::information(this, QStringLiteral("Dernier objet"),
                QStringLiteral("La scène doit conserver au moins une instance."));
            return;
        }
        if (QMessageBox::question(this, QStringLiteral("Supprimer l'objet"),
                QStringLiteral("Supprimer « %1 » de la scène ? Les lumières attachées seront "
                               "supprimées et les liens parentaux seront nettoyés.").arg(id),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;

        const auto location = locations_.value(id);
        if (location.resource < 0 || location.resource >= resources_.size()) return;
        auto& resource = resources_[location.resource];
        QJsonArray instances = resource.data.value(QStringLiteral("instances")).toArray();
        if (location.index < 0 || location.index >= instances.size()) return;
        instances.removeAt(location.index);
        resource.data.insert(QStringLiteral("instances"), instances);
        resource.modified = true;

        for (auto& other : resources_) {
            if (other.kind == QStringLiteral("instances")) {
                QJsonArray array = other.data.value(QStringLiteral("instances")).toArray();
                bool changed = false;
                for (int i = 0; i < array.size(); ++i) {
                    QJsonObject object = array[i].toObject();
                    if (object.value(QStringLiteral("parent")).toString() == id) {
                        object.remove(QStringLiteral("parent"));
                        array[i] = object;
                        changed = true;
                    }
                }
                if (changed) {
                    other.data.insert(QStringLiteral("instances"), array);
                    other.modified = true;
                }
            } else if (other.kind == QStringLiteral("lighting")) {
                QJsonArray lights = other.data.value(QStringLiteral("lights")).toArray();
                QJsonArray kept;
                bool changed = false;
                for (const auto& lightValue : lights) {
                    const QJsonObject light = lightValue.toObject();
                    if (light.value(QStringLiteral("owner")).toString() == id) {
                        changed = true;
                        continue;
                    }
                    kept.append(lightValue);
                }
                if (changed) {
                    other.data.insert(QStringLiteral("lights"), kept);
                    other.modified = true;
                }
            }
        }
        locations_.remove(id);
        rebuildLocations();
        rebuildTree();
        updateWindowTitle();
        schedulePreview();
        statusBar()->showMessage(QStringLiteral("Objet supprimé : %1").arg(id), 5000);
    }

    void rebuildLocations() {
        locations_.clear();
        for (int resourceIndex = 0; resourceIndex < resources_.size(); ++resourceIndex) {
            const auto& resource = resources_[resourceIndex];
            if (resource.kind != QStringLiteral("instances")) continue;
            const auto instances = resource.data.value(QStringLiteral("instances")).toArray();
            for (int itemIndex = 0; itemIndex < instances.size(); ++itemIndex)
                locations_.insert(instances[itemIndex].toObject()
                                      .value(QStringLiteral("id")).toString(),
                                  {resourceIndex, itemIndex});
        }
    }

    void chooseEngine() {
#ifdef Q_OS_WIN
        const QString filter = QStringLiteral("Exécutable WARP (moteur3d_v17.exe);;Tous les fichiers (*)");
#else
        const QString filter = QStringLiteral("Exécutable WARP (moteur3d_v17);;Tous les fichiers (*)");
#endif
        const QString chosen = QFileDialog::getOpenFileName(
            this, QStringLiteral("Choisir le moteur V17"),
            enginePath_.isEmpty() ? QCoreApplication::applicationDirPath() : enginePath_, filter);
        if (chosen.isEmpty()) return;
        enginePath_ = chosen;
        QSettings settings;
        settings.setValue(QStringLiteral("engineExecutable"), enginePath_);
        statusBar()->showMessage(QStringLiteral("Moteur défini : %1").arg(enginePath_), 6000);
    }

    QString resolveEnginePath() {
        if (!enginePath_.isEmpty() && QFileInfo(enginePath_).isExecutable()) return enginePath_;
        QSettings settings;
        const QString configured = settings.value(QStringLiteral("engineExecutable")).toString();
        if (!configured.isEmpty() && QFileInfo(configured).isExecutable()) {
            enginePath_ = configured;
            return enginePath_;
        }
        const QString directory = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
        const QStringList candidates{
            QDir(directory).filePath(QStringLiteral("moteur3d_v17.exe")),
            QDir(directory).filePath(QStringLiteral("CSE_WARP_V17.exe"))
        };
#else
        const QStringList candidates{
            QDir(directory).filePath(QStringLiteral("moteur3d_v17")),
            QDir(directory).filePath(QStringLiteral("CSE_WARP_V17"))
        };
#endif
        for (const auto& candidate : candidates) {
            if (QFileInfo(candidate).isExecutable()) {
                enginePath_ = candidate;
                return candidate;
            }
        }
        return {};
    }

    void launchPreview() {
        if (manifestPath_.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("Aucune scène"),
                                     QStringLiteral("Ouvrez une scène avant de lancer l'aperçu."));
            return;
        }
        if (hasUnsavedChanges() && !saveScene()) return;
        QString program = resolveEnginePath();
        if (program.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("Moteur V17 introuvable"),
                QStringLiteral("Choisissez le programme moteur V17 à côté de l'éditeur "
                               "ou dans le dossier du package."));
            chooseEngine();
            program = resolveEnginePath();
            if (program.isEmpty()) return;
        }
        stopEngine();
        engineLog_->clear();
        engineProcess_->setProgram(program);
        engineProcess_->setArguments({manifestPath_});
        engineProcess_->setWorkingDirectory(QFileInfo(program).absolutePath());
        engineState_->setText(QStringLiteral("Démarrage du moteur V17…"));
        previewAction_->setText(QStringLiteral("Redémarrer le moteur"));
        engineProcess_->start();
        if (!engineProcess_->waitForStarted(5000)) {
            engineState_->setText(QStringLiteral("Démarrage impossible"));
            appendEngineOutput(engineProcess_->errorString().toUtf8());
            previewAction_->setText(QStringLiteral("Lancer dans le moteur"));
        }
    }

    void stopEngine() {
        if (!engineProcess_ || engineProcess_->state() == QProcess::NotRunning) return;
        engineProcess_->terminate();
        if (!engineProcess_->waitForFinished(1800)) {
            engineProcess_->kill();
            engineProcess_->waitForFinished(1800);
        }
        engineState_->setText(QStringLiteral("Moteur arrêté"));
        if (previewAction_) previewAction_->setText(QStringLiteral("Lancer dans le moteur"));
    }

    void appendEngineOutput(const QByteArray& bytes) {
        const QString text = QString::fromLocal8Bit(bytes).trimmed();
        if (!text.isEmpty()) engineLog_->appendPlainText(text);
    }

    void updateWindowTitle() {
        const QString sceneName = manifest_.value(QStringLiteral("name")).toString();
        QString title = QStringLiteral("CSE WARP — Éditeur de scène");
        if (!sceneName.isEmpty()) title += QStringLiteral(" — ") + sceneName;
        if (hasUnsavedChanges()) title.prepend(QStringLiteral("● "));
        setWindowTitle(title);
    }
};
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("CSE WARP Scene Editor"));
    const QString iconPath = QDir(QCoreApplication::applicationDirPath())
                                 .filePath(QStringLiteral("cse_warp_v17.ico"));
    if (QFileInfo::exists(iconPath)) app.setWindowIcon(QIcon(iconPath));
    QCoreApplication::setOrganizationName(QStringLiteral("CSE WARP"));
    SceneEditorWindow window;
    window.show();
    return app.exec();
}
