#include "viewer_scene.h"
#include "dx11/renderer.h"

#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFocusEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QMainWindow>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QScreen>
#include <QSet>
#include <QShortcut>
#include <QStandardPaths>
#include <QTimer>
#include <QVector3D>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <utility>

namespace cse::warp::viewer {
namespace {
QVector3D vec(scene::Vec3 p) { return {float(p.x), float(p.y), float(p.z)}; }
scene::Vec3 point(QVector3D p) { return {p.x(), p.y(), p.z()}; }
constexpr float radians = 0.01745329252f;

class Viewport final : public QWidget {
public:
    Viewport(Scene& data, bool software, QWidget* parent)
        : QWidget(parent), scene_(data), renderer_(software) {
        setAttribute(Qt::WA_NativeWindow);
        setAttribute(Qt::WA_PaintOnScreen);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumSize(480, 270);
        request_.backendId = "dx11";
        request_.output.kind = render::OutputKind::NativeTarget;
        request_.output.nativeApi = render::GraphicsApi::Direct3D11;
        request_.lighting = scene_.lighting;
        request_.options.reflections = false;
        request_.options.edgeAntialiasing = false;
        request_.options.exposure = 0.95;
        setCamera(0);
        tick_.setTimerType(Qt::PreciseTimer);
        tick_.setInterval(16);
        connect(&tick_, &QTimer::timeout, this, [this] { moveCamera(); });
    }

    QPaintEngine* paintEngine() const override { return nullptr; }
    std::function<void(const QString&)> status;
    std::function<void(const QString&)> error;
    bool automated = false;

    void setCamera(int index) {
        request_.camera = scene_.viewpoints.at(std::size_t(index)).camera;
        const auto forward = (vec(request_.camera.target) - vec(request_.camera.position)).normalized();
        yaw_ = std::atan2(forward.x(), -forward.z());
        pitch_ = std::asin(std::clamp(forward.y(), -1.f, 1.f));
        update();
    }
    void setShadows(bool enabled) {
        request_.options.shadows = enabled;
        update();
    }

    QString renderFrame(QImage* image = nullptr) {
        if (width() < 1 || height() < 1) return "Fenêtre de rendu vide";
        std::string message;
        if (!scene_.runtime->applyPendingTransforms(message)) return QString::fromStdString(message);
        request_.scene = render::makeSceneDrawView(scene_.runtime);
        auto& output = request_.output;
        output.native.window = quintptr(winId());
        const auto ratio = devicePixelRatioF();
        output.extent = {std::uint32_t(qRound(width()*ratio)), std::uint32_t(qRound(height()*ratio))};
        ++request_.frameId;
        const auto result = renderer_.render(request_, image);
        if (result.status != render::RenderStatus::Success) return QString::fromStdString(result.message);
        const auto& t = result.telemetry;
        lastFrame = QString("%1 × %2   ·   %3 appels   ·   %4 triangles écartés   ·   %5 ms   ·   %6")
            .arg(output.extent.width).arg(output.extent.height).arg(t.drawCalls)
            .arg(t.trianglesSkipped).arg(t.cpuMilliseconds, 0, 'f', 1)
            .arg(QString::fromStdString(renderer_.adapter()));
        if (status && (!statusTime_.isValid() || statusTime_.elapsed() > 200 || image)) {
            status(lastFrame);
            statusTime_.start();
        }
        return {};
    }
    QString lastFrame;

protected:
    void paintEvent(QPaintEvent*) override {
        if (automated || failed_ || !isVisible() || window()->isMinimized()) return;
        const auto problem = renderFrame();
        if (!problem.isEmpty()) {
            failed_ = true;
            tick_.stop();
            QTimer::singleShot(0, this, [this, problem] { if (error) error(problem); });
        }
    }
    void keyPressEvent(QKeyEvent* event) override {
        const int key = event->key();
        if (event->isAutoRepeat()) return;
        switch (key) {
        case Qt::Key_Z: case Qt::Key_W: case Qt::Key_S: case Qt::Key_A:
        case Qt::Key_Q: case Qt::Key_D: case Qt::Key_Space: case Qt::Key_Control:
        case Qt::Key_Left: case Qt::Key_Right: case Qt::Key_Down: case Qt::Key_Up:
            keys_.insert(key);
            if (!tick_.isActive()) { delta_.start(); tick_.start(); }
            break;
        default: QWidget::keyPressEvent(event); break;
        }
    }
    void keyReleaseEvent(QKeyEvent* event) override {
        if (event->isAutoRepeat()) return;
        keys_.remove(event->key());
        if (keys_.isEmpty()) tick_.stop();
    }
    void focusOutEvent(QFocusEvent* event) override {
        keys_.clear();
        tick_.stop();
        unsetCursor();
        QWidget::focusOutEvent(event);
    }
    void mousePressEvent(QMouseEvent* event) override {
        setFocus();
        if (event->button() == Qt::LeftButton) {
            last_ = event->position();
            setCursor(Qt::ClosedHandCursor);
        }
    }
    void mouseReleaseEvent(QMouseEvent*) override { unsetCursor(); }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (!(event->buttons() & Qt::LeftButton)) return;
        const auto d = event->position() - last_;
        last_ = event->position();
        yaw_ += float(d.x()) * 0.004f;
        pitch_ = std::clamp(pitch_ - float(d.y())*0.004f, -1.565f, 1.565f);
        request_.camera.target = point(vec(request_.camera.position) + forward());
        update();
    }
    void wheelEvent(QWheelEvent* event) override {
        auto& fov = request_.camera.verticalFovDegrees;
        fov = std::clamp(fov - event->angleDelta().y()/40.0, 15.0, 110.0);
        update();
    }

private:
    QVector3D forward() const {
        return {std::sin(yaw_)*std::cos(pitch_), std::sin(pitch_), -std::cos(yaw_)*std::cos(pitch_)};
    }
    void moveCamera() {
        const float seconds = std::min(delta_.restart()*0.001f, 0.1f);
        auto down = [this](int key) { return keys_.contains(key); };
        const int ahead = (down(Qt::Key_Z) || down(Qt::Key_W) || down(Qt::Key_Up)) -
                          (down(Qt::Key_S) || down(Qt::Key_Down));
        const int side = (down(Qt::Key_D) || down(Qt::Key_Right)) -
                         (down(Qt::Key_A) || down(Qt::Key_Q) || down(Qt::Key_Left));
        const int rise = down(Qt::Key_Space) - down(Qt::Key_Control);
        const QVector3D right(std::cos(yaw_), 0, std::sin(yaw_));
        const auto velocity = forward()*float(ahead) + right*float(side) + QVector3D(0,float(rise),0);
        const float speed = QApplication::keyboardModifiers().testFlag(Qt::ShiftModifier) ? 24.f : 6.f;
        const auto eye = vec(request_.camera.position) + velocity.normalized()*seconds*speed;
        request_.camera.position = point(eye);
        request_.camera.target = point(eye + forward());
        update();
    }
    Scene& scene_;
    render::dx11::Renderer renderer_;
    render::RenderRequest request_;
    QTimer tick_;
    QElapsedTimer delta_, statusTime_;
    QSet<int> keys_;
    QPointF last_;
    float yaw_ = 0, pitch_ = 0;
    bool failed_ = false;
};

class Viewer final : public QMainWindow {
public:
    Viewer(Scene data, bool software, bool captureMode) : scene_(std::move(data)) {
        const auto revision = QString::fromStdString(scene_.runtime->scene().revision);
        setWindowTitle(QString("CSE WARP %1  ·  DX11  ·  Scène %2  ·  %3")
            .arg(QApplication::applicationVersion(), revision, QStringLiteral(WARP_GIT_SHA)));
        setWindowIcon(QIcon(":/branding/warp-v18-icon-01.svg"));
        auto* panel = new QWidget(this);
        auto* column = new QVBoxLayout(panel);
        column->setContentsMargins(0,0,0,0);
        column->setSpacing(0);
        auto* toolbar = new QWidget(panel);
        auto* row = new QHBoxLayout(toolbar);
        row->setContentsMargins(14,9,14,9);
        row->setSpacing(9);
        auto* title = new QLabel("WARP   " + QApplication::applicationVersion(), toolbar);
        title->setObjectName("title");
        row->addWidget(title);
        row->addSpacing(8);
        auto* cameras = new QComboBox(toolbar);
        cameras->setAccessibleName("Caméra");
        for (const auto& p : scene_.viewpoints) cameras->addItem(p.title);
        cameras->setMinimumWidth(210);
        cameras->setMaximumWidth(375);
        row->addWidget(cameras, 1);
        auto* reset = new QPushButton("Recentrer", toolbar);
        auto* shadows = new QPushButton("Ombres", toolbar);
        shadows->setCheckable(true);
        shadows->setChecked(true);
        auto* capture = new QPushButton("Capture PNG", toolbar);
        capture->setToolTip("Enregistrer le rendu sans l’interface (F12)");
        auto* full = new QPushButton("Plein écran  F11", toolbar);
        row->addWidget(reset);
        row->addStretch();
        row->addWidget(shadows);
        row->addWidget(capture);
        row->addWidget(full);
        view_ = new Viewport(scene_, software, panel);
        view_->automated = captureMode;
        auto* bottom = new QWidget(panel);
        auto* info = new QHBoxLayout(bottom);
        info->setContentsMargins(14,7,14,7);
        auto* hint = new QLabel("ZQSD / flèches  ·  Glisser pour regarder  ·  Molette pour zoomer", bottom);
        hint->setToolTip("Espace / Ctrl pour monter ou descendre, Maj pour accélérer");
        hint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        info->addWidget(hint, 1);
        auto* stats = new QLabel("Scène " + revision, bottom);
        info->addWidget(stats);
        column->addWidget(toolbar);
        column->addWidget(view_, 1);
        column->addWidget(bottom);
        setCentralWidget(panel);
        setStyleSheet(R"(
            QMainWindow, QWidget { background: #101923; color: #e2eaf4; font: 10pt 'Segoe UI'; }
            QLabel#title { font-weight: 700; color: #7ee8e8; letter-spacing: 1px; }
            QPushButton, QComboBox { padding: 5px 10px; border: 1px solid #3c5267;
                border-radius: 4px; background: #1c2a3a; }
            QComboBox QAbstractItemView { selection-background-color: #235a65; }
            QPushButton:hover, QComboBox:hover { border-color: #79bfc8; }
            QPushButton:checked { color: #8af2ea; background: #154247; border-color: #287e84; }
        )");
        view_->status = [stats](const QString& text) { stats->setText(text); };
        view_->error = [this](const QString& message) {
            QMessageBox::critical(this, "Échec du rendu DirectX 11", message);
            close();
        };
        auto select = [this, cameras] {
            view_->setCamera(cameras->currentIndex());
            view_->setFocus();
        };
        connect(cameras, &QComboBox::activated, this, select);
        connect(reset, &QPushButton::clicked, this, select);
        connect(shadows, &QPushButton::toggled, view_, &Viewport::setShadows);
        connect(capture, &QPushButton::clicked, this, [this] { saveImage(); });
        auto toggle = [this, toolbar, bottom] {
            const bool showControls = isFullScreen();
            toolbar->setVisible(showControls);
            bottom->setVisible(showControls);
            if (showControls) {
                if (maximized_) showMaximized(); else showNormal();
            } else {
                maximized_ = isMaximized();
                showFullScreen();
            }
            view_->setFocus();
            view_->update();
        };
        connect(full, &QPushButton::clicked, this, toggle);
        new QShortcut(QKeySequence(Qt::Key_F11), this, toggle);
        new QShortcut(QKeySequence(Qt::Key_Escape), this, [this, toggle] { if (isFullScreen()) toggle(); });
        new QShortcut(QKeySequence(Qt::Key_F12), this, [this] { saveImage(); });
        new QShortcut(QKeySequence(Qt::Key_R), this, select);
        if (captureMode) {
            toolbar->hide();
            bottom->hide();
            view_->setFixedSize(1440,810);
            setFixedSize(1440,810);
        } else {
            const auto area = screen()->availableGeometry().size();
            resize(QSize(1280, 800).boundedTo(area - QSize(32, 64)));
        }
        view_->setFocus();
    }

    void exportViews(const QDir& output, QFile& log, bool checkAll) {
        const auto& cameras = scene_.viewpoints;
        const bool hasPreviews = std::any_of(cameras.begin(), cameras.end(),
            [](const Viewpoint& p) { return p.preview; });
        for (std::size_t i = 0; i < cameras.size(); ++i) {
            const auto& id = cameras[i].id;
            const bool save = hasPreviews ? cameras[i].preview : i == 0;
            if (!save && !checkAll) continue;
            view_->setCamera(int(i));
            QImage image;
            const auto message = view_->renderFrame(&image);
            if (!message.isEmpty()) throw std::runtime_error((id + " - " + message).toStdString());
            if (image.isNull()) throw std::runtime_error("Empty frame for " + id.toStdString());
            if (checkAll) {
                const auto first = image.pixel(0, 0);
                bool varied = false;
                for (int y = 0; y < image.height() && !varied; y += 16) {
                    for (int x = 0; x < image.width(); x += 16) {
                        if (image.pixel(x, y) != first) { varied = true; break; }
                    }
                }
                if (!varied) throw std::runtime_error("Uniform frame for " + id.toStdString());
            }
            if (save) {
                // Camera IDs in imported scenes need not be valid filenames.
                const bool simple = std::all_of(id.cbegin(), id.cend(), [](QChar c) {
                    return c.isLetterOrNumber() || c == '_' || c == '-';
                });
                const auto name = simple ? id : QString("view-%1").arg(i);
                if (!image.save(output.filePath(name + ".png")))
                    throw std::runtime_error("Cannot write PNG for " + id.toStdString());
            }
            log.write((id + "  " + view_->lastFrame + "\n").toUtf8());
            log.flush();
        }
    }

private:
    void saveImage() {
        const auto name = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) +
            "/WARP-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + ".png";
        const auto path = QFileDialog::getSaveFileName(this, "Enregistrer la vue", name, "PNG (*.png)");
        if (path.isEmpty()) return;
        QImage image;
        const auto message = view_->renderFrame(&image);
        if (!message.isEmpty() || !image.save(path, "PNG"))
            QMessageBox::warning(this, "Capture", message.isEmpty() ? "Écriture impossible" : message);
    }
    Scene scene_;
    Viewport* view_ = nullptr;
    bool maximized_ = false;
};
} // namespace
} // namespace cse::warp::viewer

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName("CSE WARP");
    app.setApplicationVersion(QString("V%1.%2").arg(CSE_WARP_ENGINE_MAJOR)
        .arg(int(CSE_WARP_ENGINE_BUILD), 3, 10, QLatin1Char('0')));
    const auto args = app.arguments();
    auto parameter = [&](const QString& name, const QString& fallback) {
        const int i = int(args.indexOf(name));
        return i < 0 ? fallback : args.value(i+1);
    };
    const auto folder = parameter("--scene", QCoreApplication::applicationDirPath() + "/scene");
    const bool exporting = args.contains("--capture-dir");
    const QDir output(parameter("--capture-dir", {}));
    QFile log;
    if (exporting) {
        if (!output.mkpath(".")) return 2;
        log.setFileName(output.filePath("render.log"));
        if (!log.open(QIODevice::WriteOnly | QIODevice::Truncate)) return 2;
    }
    try {
        using namespace cse::warp::viewer;
        Viewer window(load(folder), args.contains("--software"), exporting);
        window.show();
        if (exporting) {
            app.processEvents();
            window.exportViews(output, log, args.contains("--check-all-views"));
            return 0;
        }
        return app.exec();
    } catch (const std::exception& e) {
        if (exporting) log.write(e.what());
        else QMessageBox::critical(nullptr, "CSE WARP — démarrage", QString::fromUtf8(e.what()));
        return 1;
    }
}
