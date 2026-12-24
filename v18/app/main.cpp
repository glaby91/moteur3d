#include "viewer_scene.h"
#include "render_worker.h"
#include "scene_physics.h"
#include "../../v17/weather/solar_cycle.h"

#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QDockWidget>
#include <QDoubleSpinBox>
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
#include <QPainter>
#include <QPlainTextEdit>
#include <QTreeWidget>
#include <QFormLayout>
#include <QCheckBox>
#include <QSignalBlocker>
#include <QSlider>
#include <QInputDialog>
#include <QTextDocument>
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
        : QWidget(parent), scene_(data), worker_(software) {
        setFocusPolicy(Qt::StrongFocus);
        setMinimumSize(480, 270);
#ifdef _WIN32
        request_.backendId = "dx11_raster";
#else
        request_.backendId = "cpu_gi";
#endif
        request_.lighting = scene_.lighting;
        request_.options.reflections = true;
        request_.options.edgeAntialiasing = false;
        request_.options.maximumRayBounces = 4;
        for (const auto& camera:scene_.viewpoints)
            if (request_.shadowFocusPoints.size()<64) request_.shadowFocusPoints.push_back(camera.camera.target);
        request_.options.exposure = 0.95;
        setCamera(0);
        tick_.setTimerType(Qt::PreciseTimer);
        tick_.setInterval(16);
        connect(&tick_, &QTimer::timeout, this, [this] { moveCamera(); });
    }

    std::function<void(const QString&)> status;
    std::function<void(const QString&)> error;
    std::function<void(const QString&)> log;
    bool automated = false;

    void setCamera(int index) {
        request_.camera = scene_.viewpoints.at(std::size_t(index)).camera;
        const auto forward = (vec(request_.camera.target) - vec(request_.camera.position)).normalized();
        yaw_ = std::atan2(forward.x(), -forward.z());
        pitch_ = std::asin(std::clamp(forward.y(), -1.f, 1.f));
        invalidate();
    }
    void setShadows(bool enabled) {
        request_.options.shadows = enabled;
        invalidate();
    }
    bool setBackend(const QString& id) {
        request_.backendId=id.toStdString();
        failed_=false;
        if (log) log("Backend sélectionné : " + id);
        invalidate();
        return true;
    }
    void setResolution(QSize size) { renderSize_=size; invalidate(); }
    void setMsaa(unsigned samples) { request_.options.msaaSamples=samples; invalidate(); }
    void setFov(double degrees) { request_.camera.fieldOfViewDegrees=degrees; invalidate(); }
    double fov() const { return request_.camera.fieldOfViewDegrees; }
    void setLighting(const render::LightingState& lighting) { request_.lighting=lighting; invalidate(); }
    void setExposure(double exposure) { request_.options.exposure=exposure; invalidate(); }
    void refresh() { invalidate(); }

    QString prepareFrame() {
        if (width()<1 || height()<1) return "Fenêtre de rendu vide";
        std::string message;
        if (!scene_.runtime->applyPendingTransforms(message)) return QString::fromStdString(message);
        request_.scene=render::makeSceneDrawView(scene_.runtime);
        const auto ratio=devicePixelRatioF();
        const QSize size=renderSize_.isEmpty() ? QSize(qRound(width()*ratio),qRound(height()*ratio)) : renderSize_;
        request_.output.extent={std::uint32_t(size.width()),std::uint32_t(size.height())};
        ++request_.frameId;
        return {};
    }
    void acceptFrame(RenderedFrame frame) {
        if (frame.id<=presented_) return;
        presented_=frame.id;
        if (!frame.error.isEmpty()) {
            if (frame.id==request_.frameId) {
                failed_=true; tick_.stop();
                if (error) error(frame.error);
            }
            return;
        }
        lastImage_=std::move(frame.image);
        lastFrame=QString("%1 × %2   ·   %3   ·   %4 ms")
            .arg(lastImage_.width()).arg(lastImage_.height()).arg(frame.backend).arg(frame.milliseconds,0,'f',1);
        if (status) status(lastFrame);
    }
    QString renderFrame(QImage* image=nullptr) {
        auto problem=prepareFrame();
        if (!problem.isEmpty()) return problem;
        auto frame=worker_.renderSync(request_);
        if (!frame.error.isEmpty()) return frame.error;
        if (image) *image=frame.image;
        acceptFrame(std::move(frame));
        return {};
    }
    QString lastFrame;

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event); invalidate();
    }
    void invalidate() { dirty_=true; update(); }
    void paintEvent(QPaintEvent*) override {
        if (automated || !isVisible() || window()->isMinimized()) return;
        if (dirty_ && !failed_) {
            dirty_=false;
            const auto problem=prepareFrame();
            if (!problem.isEmpty()) {
                failed_=true;
                QTimer::singleShot(0,this,[this,problem]{ if (error) error(problem); });
            } else worker_.submit(request_,[this](RenderedFrame frame) {
                QMetaObject::invokeMethod(this,[this,frame=std::move(frame)]() mutable {
                    acceptFrame(std::move(frame)); update();
                },Qt::QueuedConnection);
            });
        }
        QPainter painter(this);
        painter.fillRect(rect(),Qt::black);
        if (!lastImage_.isNull()) {
            const QSize fitted=lastImage_.size().scaled(size(),Qt::KeepAspectRatio);
            const QRect area(QPoint((width()-fitted.width())/2,(height()-fitted.height())/2),fitted);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(area,lastImage_);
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
        invalidate();
    }
    void wheelEvent(QWheelEvent* event) override {
        auto& fov = request_.camera.fieldOfViewDegrees;
        fov = std::clamp(fov - event->angleDelta().y()/40.0, 15.0, 170.0);
        invalidate();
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
        invalidate();
    }
    Scene& scene_;
    RenderWorker worker_;
    render::RenderRequest request_;
    QSize renderSize_;
    QImage lastImage_;
    QTimer tick_;
    QElapsedTimer delta_;
    QSet<int> keys_;
    QPointF last_;
    float yaw_ = 0, pitch_ = 0;
    bool failed_ = false, dirty_=true;
    uint64_t presented_=0;
};

class Viewer final : public QMainWindow {
public:
    Viewer(Scene data, bool software, bool captureMode, const QString& initialBackend) : scene_(std::move(data)), physics_(scene_.runtime),
        authoredLighting_(scene_.lighting) {
        const auto revision = QString::fromStdString(scene_.runtime->scene().revision);
        setWindowTitle(QString("CSE WARP %1  ·  Scène %2  ·  %3")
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
        auto* settingsBar=new QWidget(panel);
        auto* settingsRow=new QHBoxLayout(settingsBar);
        settingsRow->setContentsMargins(14,4,14,7);
        auto* backend=new QComboBox(settingsBar);
        for (const auto& entry : std::vector<std::pair<QString,QString>>{
            {"DX11 raster","dx11_raster"},{"Vulkan","vulkan"},{"LumaTrace","lumatrace"},
            {"DX11 compute","dx11_compute"},{"CPU / GI","cpu_gi"}}) backend->addItem(entry.first,entry.second);
#ifdef _WIN32
        const QString defaultBackend="dx11_raster";
#else
        const QString defaultBackend="cpu_gi";
#endif
        const QString chosen=initialBackend.isEmpty() ? defaultBackend : initialBackend;
        const int chosenIndex=backend->findData(chosen);
        if (chosenIndex<0) throw std::runtime_error("Backend inconnu");
        backend->setCurrentIndex(chosenIndex);
        if (chosen!=defaultBackend && !view_->setBackend(chosen)) throw std::runtime_error("Backend indisponible");
        settingsRow->addWidget(new QLabel("Backend",settingsBar)); settingsRow->addWidget(backend);
        auto* resolution=new QComboBox(settingsBar);
        resolution->addItem("Fenêtre",QSize());
        for (const QSize size : {QSize(1280,720),QSize(1366,768),QSize(1920,1080),QSize(2560,1440),QSize(3840,2160)})
            resolution->addItem(QString("%1 × %2").arg(size.width()).arg(size.height()),size);
        resolution->addItem("Personnalisée…");
        settingsRow->addWidget(new QLabel("Résolution",settingsBar)); settingsRow->addWidget(resolution);
        auto* msaa=new QComboBox(settingsBar);
        for (int n : {1,2,4,8}) msaa->addItem(QString::number(n)+"×",n);
        msaa->setToolTip("MSAA sur les rasteriseurs, échantillonnage spatial sur les autres backends");
        settingsRow->addWidget(new QLabel("MSAA / AA",settingsBar)); settingsRow->addWidget(msaa);
        auto* fov=new QDoubleSpinBox(settingsBar); fov->setRange(15,170); fov->setSuffix("°"); fov->setValue(view_->fov());
        settingsRow->addWidget(new QLabel("FOV",settingsBar)); settingsRow->addWidget(fov);
        auto* debugButton=new QPushButton("Debug",settingsBar);
        auto* physicsButton=new QPushButton("Physique",settingsBar);
        auto* environmentButton=new QPushButton("Environnement",settingsBar);
        settingsRow->addStretch(); settingsRow->addWidget(debugButton); settingsRow->addWidget(physicsButton);
        settingsRow->addWidget(environmentButton);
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
        column->addWidget(settingsBar);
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
        createPanels();
        view_->log=[this](const QString& message){ appendLog(message); };
        view_->error = [this](const QString& message) {
            appendLog(message); QMessageBox::warning(this,"Rendu WARP",message);
        };
        connect(backend,&QComboBox::activated,this,[this,backend](int i){
            if (view_->setBackend(backend->itemData(i).toString())) lastBackendIndex_=i;
            else backend->setCurrentIndex(lastBackendIndex_);
        });
        lastBackendIndex_=chosenIndex;
        connect(resolution,&QComboBox::activated,this,[this,resolution](int i){
            QSize size=resolution->itemData(i).toSize();
            if (i==resolution->count()-1) {
                bool ok=false; int w=QInputDialog::getInt(this,"Résolution","Largeur",1920,160,7680,1,&ok);
                if (!ok) { resolution->setCurrentIndex(0); view_->setResolution({}); return; }
                int h=QInputDialog::getInt(this,"Résolution","Hauteur",1080,90,4320,1,&ok);
                if (!ok) { resolution->setCurrentIndex(0); view_->setResolution({}); return; }
                size=QSize(w,h);
            }
            view_->setResolution(size); appendLog("Résolution modifiée");
        });
        connect(msaa,&QComboBox::activated,this,[this,msaa](int i){ view_->setMsaa(msaa->itemData(i).toUInt()); appendLog("AA " + msaa->itemText(i)); });
        connect(fov,&QDoubleSpinBox::valueChanged,this,[this](double value){ view_->setFov(value); });
        connect(debugButton,&QPushButton::clicked,this,[this]{ showPanel(debugDock_); });
        connect(physicsButton,&QPushButton::clicked,this,[this]{ showPanel(physicsDock_); });
        connect(environmentButton,&QPushButton::clicked,this,[this]{ showPanel(environmentDock_); });
        auto select = [this, cameras, fov] {
            view_->setCamera(cameras->currentIndex());
            const QSignalBlocker block(fov); fov->setValue(view_->fov());
            view_->setFocus();
        };
        connect(cameras, &QComboBox::activated, this, select);
        connect(reset, &QPushButton::clicked, this, select);
        connect(shadows, &QPushButton::toggled, view_, &Viewport::setShadows);
        connect(capture, &QPushButton::clicked, this, [this] { saveImage(); });
        auto toggle = [this, toolbar, settingsBar, bottom] {
            const bool showControls = isFullScreen();
            toolbar->setVisible(showControls);
            settingsBar->setVisible(showControls);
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
        new QShortcut(QKeySequence(Qt::Key_O),this,[this]{ togglePhysics(); });
        if (captureMode) {
            toolbar->hide();
            settingsBar->hide();
            bottom->hide();
            view_->setFixedSize(1440,810);
            setFixedSize(1440,810);
        } else {
            const auto area = screen()->availableGeometry().size();
            resize(QSize(1280, 800).boundedTo(area - QSize(32, 64)));
        }
        view_->setFocus();
    }

    void setCaptureResolution(const QSize& size) { view_->setResolution(size); }
    void exportViews(const QDir& output, QFile& log, bool checkAll, const QString& onlyCamera) {
        const auto& cameras = scene_.viewpoints;
        const bool hasPreviews = std::any_of(cameras.begin(), cameras.end(),
            [](const Viewpoint& p) { return p.preview; });
        for (std::size_t i = 0; i < cameras.size(); ++i) {
            const auto& id = cameras[i].id;
            if (!onlyCamera.isEmpty() && id!=onlyCamera) continue;
            const bool save = !onlyCamera.isEmpty() || (hasPreviews ? cameras[i].preview : i == 0);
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
    void appendLog(const QString& message) {
        if (debugLog_) debugLog_->appendPlainText(QDateTime::currentDateTime().toString("HH:mm:ss.zzz")+"  "+message);
    }
    void showPanel(QDockWidget* dock) {
        if (!dock) return;
        dock->setFloating(true); dock->show(); dock->raise();
    }
    void togglePhysics() {
        physics_.toggle();
        if (!physics_.available()) appendLog("Aucune articulation dans cette scène");
        physicsClock_.restart();
        updatePhysicsPanel();
    }
    void updatePhysicsPanel() {
        if (!jointState_) return;
        const auto rows=physics_.describe();
        if (jointState_->topLevelItemCount()!=rows.size()) {
            jointState_->clear();
            for (const auto& row:rows) new QTreeWidgetItem(jointState_,QStringList{row});
        } else for (int i=0;i<rows.size();++i) jointState_->topLevelItem(i)->setText(0,rows[i]);
    }
    void applyEnvironment(double hour, double sun, bool local, double exposure) {
        auto lighting=authoredLighting_;
        lighting.hourOfDay=hour; lighting.shadowHour=hour; lighting.shadowPrefetchHour=hour;
        if (hour!=authoredLighting_.hourOfDay) {
            const auto motion=cse::weather::solarMotion(float(hour));
            lighting.sun.direction={motion.east,motion.up,motion.north};
        }
        lighting.sun.intensity=sun;
        if (!local) lighting.localLights.clear();
        view_->setLighting(lighting); view_->setExposure(exposure);
    }
    void createPanels() {
        auto dock=[this](const QString& name, QWidget* content) {
            auto* d=new QDockWidget(name,this); d->setWidget(content);
            addDockWidget(Qt::RightDockWidgetArea,d); d->hide(); return d;
        };
        auto* debug=new QWidget;
        auto* debugLayout=new QVBoxLayout(debug);
        debugLog_=new QPlainTextEdit(debug); debugLog_->setReadOnly(true);
        debugLog_->document()->setMaximumBlockCount(4000);
        debugLayout->addWidget(debugLog_);
        auto* debugActions=new QHBoxLayout;
        auto* clear=new QPushButton("Effacer",debug);
        auto* save=new QPushButton("Enregistrer…",debug);
        debugActions->addWidget(clear); debugActions->addWidget(save); debugLayout->addLayout(debugActions);
        connect(clear,&QPushButton::clicked,debugLog_,&QPlainTextEdit::clear);
        connect(save,&QPushButton::clicked,this,[this]{
            const auto path=QFileDialog::getSaveFileName(this,"Enregistrer le journal","warp-debug.log","Journal (*.log *.txt)");
            if (path.isEmpty()) return;
            QFile file(path);
            if (!file.open(QIODevice::WriteOnly|QIODevice::Truncate) || file.write(debugLog_->toPlainText().toUtf8())<0)
                QMessageBox::warning(this,"Journal","Écriture impossible");
        });
        debugDock_=dock("Debug WARP",debug);
        appendLog("Scène chargée");
        auto* physics=new QWidget;
        auto* physicsLayout=new QVBoxLayout(physics);
        auto* enabled=new QCheckBox("Simulation active",physics); enabled->setChecked(true);
        auto* toggle=new QPushButton("Ouvrir / fermer la verrière  ·  O",physics);
        toggle->setEnabled(physics_.available());
        physicsLayout->addWidget(enabled); physicsLayout->addWidget(toggle);
        auto* flow=new QTreeWidget(physics); flow->setHeaderLabel("Script de la verrière");
        QTreeWidgetItem *root=nullptr,*current=nullptr;
        for (const auto& line:physics_.scriptDescription()) {
            if (line.startsWith("Commande")) { root=new QTreeWidgetItem(flow,QStringList{line}); current=root; }
            else if (line.startsWith("Articulation")) {
                if (!root) root=new QTreeWidgetItem(flow,QStringList{"Articulations"});
                current=new QTreeWidgetItem(root,QStringList{line});
            } else if (current) new QTreeWidgetItem(current,QStringList{line});
        }
        flow->expandAll(); physicsLayout->addWidget(flow);
        jointState_=new QTreeWidget(physics); jointState_->setHeaderLabel("État des articulations");
        physicsLayout->addWidget(jointState_); updatePhysicsPanel();
        auto* controls=new QHBoxLayout;
        auto* joint=new QComboBox(physics);
        for (const auto& row:physics_.describe()) joint->addItem(row.section(" · ",0,0));
        auto* target=new QSlider(Qt::Horizontal,physics); target->setRange(0,100);
        target->setToolTip("Ouverture de l’articulation (%)");
        auto* applyTarget=new QPushButton("Appliquer",physics);
        controls->addWidget(joint); controls->addWidget(target); controls->addWidget(applyTarget);
        physicsLayout->addLayout(controls);
        connect(applyTarget,&QPushButton::clicked,this,[this,joint,target]{
            physics_.setTarget(joint->currentIndex(),target->value()/100.f);
            physicsClock_.restart(); updatePhysicsPanel();
        });
        physics_.log=[this](const QString& s){ appendLog(s); };
        connect(toggle,&QPushButton::clicked,this,[this]{ togglePhysics(); });
        connect(enabled,&QCheckBox::toggled,this,[this](bool on){ physics_.setEnabled(on); appendLog(on?"Physique active":"Physique en pause"); });
        physicsDock_=dock("Moteur physique",physics);
        physicsTimer_.setInterval(33); physicsClock_.start();
        connect(&physicsTimer_,&QTimer::timeout,this,[this]{
            const float dt=std::min(physicsClock_.restart()*.001f,.1f);
            if (physics_.moving()) { physics_.step(dt); view_->refresh(); updatePhysicsPanel(); }
        });
        physicsTimer_.start();
        auto* environment=new QWidget;
        auto* form=new QFormLayout(environment);
        auto* hour=new QDoubleSpinBox(environment); hour->setRange(0,23.99); hour->setDecimals(2);
        hour->setValue(authoredLighting_.hourOfDay);
        auto* sun=new QDoubleSpinBox(environment); sun->setRange(0,20); sun->setSingleStep(.1);
        sun->setValue(authoredLighting_.sun.intensity);
        auto* exposure=new QDoubleSpinBox(environment); exposure->setRange(.65,1.45); exposure->setSingleStep(.05);
        exposure->setValue(.95);
        auto* local=new QCheckBox("Actives",environment); local->setChecked(true);
        form->addRow("Heure de la scène",hour); form->addRow("Intensité solaire",sun);
        form->addRow("Exposition",exposure); form->addRow("Lumières locales",local);
        auto apply=[this,hour,sun,local,exposure]{ applyEnvironment(hour->value(),sun->value(),local->isChecked(),exposure->value()); };
        connect(hour,&QDoubleSpinBox::valueChanged,this,[apply](double){apply();});
        connect(sun,&QDoubleSpinBox::valueChanged,this,[apply](double){apply();});
        connect(exposure,&QDoubleSpinBox::valueChanged,this,[apply](double){apply();});
        connect(local,&QCheckBox::toggled,this,[apply](bool){apply();});
        auto* reset=new QPushButton("Valeurs de la scène",environment); form->addRow(reset);
        connect(reset,&QPushButton::clicked,this,[this,hour,sun,local,exposure]{
            { QSignalBlocker a(hour),b(sun),c(local),d(exposure);
              hour->setValue(authoredLighting_.hourOfDay); sun->setValue(authoredLighting_.sun.intensity);
              local->setChecked(true); exposure->setValue(.95); }
            view_->setLighting(authoredLighting_); view_->setExposure(.95); appendLog("Environnement restauré");
        });
        environmentDock_=dock("Environnement de la scène",environment);
    }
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
    ScenePhysics physics_;
    render::LightingState authoredLighting_;
    Viewport* view_ = nullptr;
    QDockWidget *debugDock_=nullptr,*physicsDock_=nullptr,*environmentDock_=nullptr;
    QPlainTextEdit* debugLog_=nullptr;
    QTreeWidget* jointState_=nullptr;
    QTimer physicsTimer_;
    QElapsedTimer physicsClock_;
    bool maximized_ = false;
    int lastBackendIndex_=0;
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
        Viewer window(load(folder), args.contains("--software"), exporting, parameter("--backend",{}));
        if (exporting && args.contains("--size")) {
            const auto parts=parameter("--size",{}).split('x');
            bool a=false,b=false; const int w=parts.value(0).toInt(&a),h=parts.value(1).toInt(&b);
            if (!a || !b || w<16 || h<16 || w>7680 || h>4320) throw std::runtime_error("Résolution invalide");
            window.setCaptureResolution(QSize(w,h));
        }
        window.show();
        if (exporting) {
            app.processEvents();
            window.exportViews(output, log, args.contains("--check-all-views"),parameter("--camera",{}));
            return 0;
        }
        return app.exec();
    } catch (const std::exception& e) {
        if (exporting) log.write(e.what());
        else QMessageBox::critical(nullptr, "CSE WARP — démarrage", QString::fromUtf8(e.what()));
        return 1;
    }
}
