#include "viewer_scene.h"
#include "render_worker.h"
#include "render_settings_panel.h"
#include <QShowEvent>
#include "scene_physics.h"
#include "scene_physics_runner.h"
#include <QMetaObject>
#include "scene_collision.h"
#include "../../engine/physics/character_controller.h"
#include "scene_audio.h"
#include "profile_window.h"
#include "hardware_lab.h"
#include "memory_benchmark.h"
#include "scene_inspector.h"
#include "benchmark.h"
#include "scenario_runner.h"
#include "benchmark_window.h"
#include "update_service.h"
#include "../../engine/render/function_profile.h"

#include "../../v17/weather/solar_cycle.h"

#include <QApplication>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QComboBox>
#include <QStandardItemModel>
#include <QDateTime>
#include <QDialog>
#include <QDockWidget>
#include <QScrollArea>
#include <QDoubleSpinBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFocusEvent>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QIcon>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QMainWindow>
#include <QMenuBar>
#include <QMenu>
#include <QAction>
#include <QMessageBox>
#include <QEventLoop>
#include <QProcess>
#include <QProgressDialog>
#include <QRegularExpression>
#include <QVersionNumber>
#include <QMouseEvent>
#include <QPainter>
#include <QProgressBar>
#include <QPlainTextEdit>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTreeWidget>
#include <QFormLayout>
#include <QCheckBox>
#include <QSignalBlocker>
#include <memory>
#include <QSlider>
#include <QSpinBox>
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
#include <chrono>
#include <cmath>
#include <future>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace cse::warp::viewer {
namespace {
QVector3D vec(scene::Vec3 p) { return {float(p.x), float(p.y), float(p.z)}; }
scene::Vec3 point(QVector3D p) { return {p.x(), p.y(), p.z()}; }
constexpr float radians = 0.01745329252f;

// Scene I/O and validation run off the GUI thread. The dialog only reads
// progress snapshots and never touches scene data before the worker finishes.
class LoadingDialog final : public QDialog {
public:
    explicit LoadingDialog(QWidget* parent=nullptr) : QDialog(parent) {
        setWindowTitle("CSE WARP — Chargement");
        setWindowFlag(Qt::WindowCloseButtonHint,false);
        setMinimumWidth(440);
        setStyleSheet("QDialog { background: #101923; color: #e2eaf4; }"
                      "QLabel { color: #e2eaf4; }"
                      "QProgressBar { border: 1px solid #3c5267; border-radius: 4px; text-align: center; }"
                      "QProgressBar::chunk { background: #287e84; }");
        auto* layout=new QVBoxLayout(this);
        layout->setContentsMargins(24,22,24,22); layout->setSpacing(12);
        auto* title=new QLabel("WARP   ·   Chargement de la scène",this);
        title->setStyleSheet("font-size: 15pt; font-weight: bold; color: #7ee8e8;");
        stage_=new QLabel("Démarrage…",this);
        bar_=new QProgressBar(this); bar_->setRange(0,0);
        detail_=new QLabel(this);
        layout->addWidget(title); layout->addWidget(stage_);
        layout->addWidget(bar_); layout->addWidget(detail_);
        elapsed_.start();
    }
    void progress(const QString& stage,int done,int total) {
        stage_->setText(stage);
        if (total>0) {
            bar_->setRange(0,total); bar_->setValue(done);
            detail_->setText(QString("%1 / %2  ·  %3 s").arg(done).arg(total).arg(elapsed_.elapsed()/1000));
        } else {
            bar_->setRange(0,0);
            detail_->setText(QString("Étape en cours  ·  %1 s").arg(elapsed_.elapsed()/1000));
        }
    }
protected:
    void reject() override {} // Loading cannot be interrupted safely mid-validation.
private:
    QLabel* stage_=nullptr;
    QLabel* detail_=nullptr;
    QProgressBar* bar_=nullptr;
    QElapsedTimer elapsed_;
};

struct LoadSnapshot {
    std::mutex mutex;
    QString stage="Démarrage…";
    int done=0,total=0;
    QStringList history;
};

Scene loadWithProgress(const QString& folder, QStringList& history) {
    LoadSnapshot state;
    auto task=std::async(std::launch::async,[&] {
        return load(folder,[&](const QString& stage,int done,int total) {
            std::lock_guard<std::mutex> lock(state.mutex);
            if (state.stage!=stage) state.history.append(stage);
            state.stage=stage; state.done=done; state.total=total;
        });
    });
    LoadingDialog dialog;
    QTimer poll;
    QObject::connect(&poll,&QTimer::timeout,&dialog,[&] {
        { std::lock_guard<std::mutex> lock(state.mutex);
          dialog.progress(state.stage,state.done,state.total); }
        if (task.wait_for(std::chrono::milliseconds(0))==std::future_status::ready) {
            poll.stop(); dialog.accept();
        }
    });
    poll.start(80);
    dialog.exec();
    Scene scene=task.get();
    { std::lock_guard<std::mutex> lock(state.mutex); history=state.history; }
    return scene;
}

class Viewport final : public QWidget {
public:
    Viewport(Scene& data, bool software, QWidget* parent)
        : QWidget(parent), scene_(data), collision_(data.runtime), worker_(software) {
        setFocusPolicy(Qt::StrongFocus);
        setMinimumSize(480, 270);
#ifdef _WIN32
        request_.backendId = "dx11_raster";
#else
        request_.backendId = "cpu_gi";
#endif
        request_.lighting = scene_.lighting;
        request_.options.reflections = true;
        request_.options.edgeAntialiasing = true;
        request_.options.maximumRayBounces = 4;
        for (const auto& camera:scene_.viewpoints)
            if (request_.shadowFocusPoints.size()<64) request_.shadowFocusPoints.push_back(camera.camera.target);
        request_.options.exposure = 0.95;
        setCamera(0);
        tick_.setTimerType(Qt::PreciseTimer);
        tick_.setInterval(16);
        connect(&tick_, &QTimer::timeout, this, [this] { moveCamera(); });
        loadingPulse_.setInterval(80);
        connect(&loadingPulse_,&QTimer::timeout,this,[this]{ ++pulse_; update(); });
        loadingPulse_.start();
        navigationIdle_.setSingleShot(true); navigationIdle_.setInterval(300);
        connect(&navigationIdle_,&QTimer::timeout,this,[this]{ navigating_=false; invalidate(); });
        profileTimer_.setInterval(500);
        connect(&profileTimer_,&QTimer::timeout,this,[this]{ if(!automated && !window()->isMinimized()) invalidate(); });
    }

    std::function<void(const QString&)> status;
    std::function<void(const QString&)> error;
    std::function<void(const QString&)> log;
    std::function<void(const QString&)> diagnostics;
    std::function<void(double,double)> presentationRate;
    bool benchmarkSuspended() const { return benchmarkSuspended_; }
    void suspendForBenchmark(std::function<void()> ready) {
        benchmarkSuspended_=true;
        tick_.stop(); keys_.clear(); navigationIdle_.stop();
        profileTimer_.stop(); loadingPulse_.stop();
        worker_.suspend([this,ready=std::move(ready)] {
            QMetaObject::invokeMethod(this,[ready] { ready(); },Qt::QueuedConnection);
        });
    }
    void resumeAfterBenchmark() {
        worker_.resume(); benchmarkSuspended_=false;
        rendering_=false; navigating_=false; hasPresentationTime_=false;
        if(profiling_ && !automated) profileTimer_.start();
        if(loading_) loadingPulse_.start();
        invalidate();
    }
    void setScenePhysics(ScenePhysics* physics) {
        physics_=physics;
        if(physics_)physics_->setProfiling(profiling_);
    }
    bool automated = false;

    void setCamera(int index) {
        request_.camera = scene_.viewpoints.at(std::size_t(index)).camera;
        // Interactive navigation uses a horizontal FPS field of view.
        // Automated captures retain the authored camera projection.
        if (!automated) {
            request_.camera.fieldOfViewDegrees=100.0;
            request_.camera.fieldOfViewAxis=render::FieldOfViewAxis::Horizontal;
        }
        const auto forward = (vec(request_.camera.target) - vec(request_.camera.position)).normalized();
        yaw_ = std::atan2(forward.x(), -forward.z());
        pitch_ = std::asin(std::clamp(forward.y(), -1.f, 1.f));
        if (walking_) {
            std::string error;
            if (collision_.synchronize(error)) {
                const auto p=request_.camera.position;
                character_.spawn(collision_.world(),{float(p.x),float(p.y),float(p.z)});
                placeWalkingCamera();
            }
        }
        invalidate();
    }
    bool setWalking(bool enabled,QString& message) {
        if (enabled==walking_) return true;
        if (enabled) {
            std::string error;
            if (!collision_.synchronize(error)) { message=QString::fromStdString(error); return false; }
            const auto p=request_.camera.position;
            character_.spawn(collision_.world(),{float(p.x),float(p.y),float(p.z)});
            walking_=true; placeWalkingCamera();
            delta_.start(); if (!tick_.isActive()) tick_.start();
        } else {
            walking_=false;
            if (keys_.isEmpty() && !walking_) tick_.stop();
        }
        invalidate(); return true;
    }
    void setPhysicsEnabled(bool enabled) { physicsEnabled_=enabled; delta_.start(); }
    void setShadows(bool enabled) {
        request_.options.shadows = enabled;
        invalidate();
    }
    bool setBackend(const QString& id) {
        request_.backendId=id.toStdString();
        failed_=false;
        loading_=true; if(!benchmarkSuspended_)loadingPulse_.start();
        if (log) log("Backend sélectionné : " + id);
        invalidate();
        return true;
    }
    void setResolution(QSize size) { renderSize_=size; invalidate(); }
    void setMsaa(unsigned samples) { requestedMsaa_=samples; invalidate(); }
    void setFastNavigation(bool enabled) {
        fastNavigation_=enabled;
        if (!enabled) { navigationIdle_.stop(); navigating_=false; }
        invalidate();
    }
    void setProfiling(bool enabled) {
        profiling_=enabled;
        if(physics_)physics_->setProfiling(enabled);
        request_.options.functionProfiling=enabled;
        if(enabled && !automated && !benchmarkSuspended_) profileTimer_.start(); else profileTimer_.stop();
        invalidate();
    }
    void setFov(double degrees) { request_.camera.fieldOfViewDegrees=degrees; invalidate(); }
    double fov() const { return request_.camera.fieldOfViewDegrees; }
    void setLighting(const render::LightingState& lighting) { request_.lighting=lighting; invalidate(); }
    void setExposure(double exposure) { request_.options.exposure=exposure; invalidate(); }
    void setModuleOptions(const render::RenderOptions& o) {
        const bool shadows=request_.options.shadows;
        const double exposure=request_.options.exposure;
        const auto rainMode=request_.options.rainMode;
        const double rainIntensity=request_.options.rainIntensity, weatherSeconds=request_.options.weatherSeconds;
        request_.options=o;
        request_.options.rainMode=rainMode; request_.options.rainIntensity=rainIntensity;
        request_.options.weatherSeconds=weatherSeconds;
        request_.options.shadows=shadows;
        request_.options.exposure=exposure;
        request_.options.functionProfiling=profiling_;
        auto& dst=request_.options;
        dst.lumaProfile=o.lumaProfile; dst.computeGiProfile=o.computeGiProfile;
        dst.escargot=o.escargot; dst.snailVision=o.snailVision;
        dst.zReflect=o.zReflect; dst.reflectionCull=o.reflectionCull; dst.reflectionPrepass=o.reflectionPrepass;
        dst.ze2=o.ze2; dst.ze2Temporal=o.ze2Temporal; dst.ze2SharedLight=o.ze2SharedLight;
        dst.ze2AtomicSources=o.ze2AtomicSources; dst.widthBucket=o.widthBucket;
        dst.sampleCount=o.sampleCount; dst.maximumRayBounces=o.maximumRayBounces;
        invalidate();
    }
    void setRain(unsigned mode,double intensity) {
        request_.options.rainMode=mode; request_.options.rainIntensity=intensity; invalidate();
    }
    void setWeatherTime(double seconds) { request_.options.weatherSeconds=seconds; invalidate(); }
    void refresh() { invalidate(); }

    void enableNativePresentation(bool enabled) {
#ifdef _WIN32
        if (!enabled) return;
        setAttribute(Qt::WA_NativeWindow);
        setAttribute(Qt::WA_NoSystemBackground);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setAttribute(Qt::WA_PaintOnScreen);
        nativeWindow_=quintptr(winId());
        invalidate();
#else
        Q_UNUSED(enabled);
#endif
    }

    QString prepareFrame(bool native=true) {
        cse::warp::profile::Activity timing(cse::warp::profile::ActivityId::FramePrepare);
        if (width()<1 || height()<1) return "Fenêtre de rendu vide";
        frameTrace_=PipelineHandoffs(request_.options.functionProfiling);
        std::string message;
        preparedPhysicsStep_=0;
        bool published=false;
        {
            HandoffScope handoff(&frameTrace_,Handoff::PhysicsPublish);
            published=physics_ ? physics_->publishLatest(message,preparedPhysicsStep_,&frameTrace_) :
                scene_.runtime->applyPendingTransforms(message);
        }
        if (!published) return QString::fromStdString(message);
        {
            HandoffScope handoff(&frameTrace_,Handoff::SceneView);
            request_.scene=render::makeSceneDrawView(scene_.runtime);
        }
        const auto ratio=devicePixelRatioF();
        const QSize size=renderSize_.isEmpty() ? QSize(qRound(width()*ratio),qRound(height()*ratio)) : renderSize_;
        QSize renderSize=size;
        if (fastNavigation_ && navigating_ && !automated && (size.width()>960 || size.height()>540))
            renderSize=size.scaled(QSize(960,540),Qt::KeepAspectRatio);
        request_.options.msaaSamples=requestedMsaa_;
        request_.output.kind=native && nativeWindow_ ? render::OutputKind::NativeTarget : render::OutputKind::CpuPixels;
        request_.output.native.window=native && nativeWindow_ ? nativeWindow_ : 0;
        request_.output.extent={std::uint32_t(renderSize.width()),std::uint32_t(renderSize.height())};
        ++request_.frameId;
        return {};
    }
    void recordPresentation(uint64_t frameId,uint64_t physicsStep,double renderMs) {
        if(!frameId || frameId<=lastPresentedFrame_)return;
        lastPresentedFrame_=frameId;
        const bool physicsAdvanced=physicsStep>lastPresentedPhysicsStep_;
        if(physicsStep>lastPresentedPhysicsStep_) {
            if(physicsStep-lastPresentedPhysicsStep_>1)
                skippedPhysicsSteps_+=physicsStep-lastPresentedPhysicsStep_-1;
            lastPresentedPhysicsStep_=physicsStep;
        }
        using Clock=std::chrono::steady_clock;
        const auto now=Clock::now();
        if(hasPresentationTime_) {
            const double seconds=std::chrono::duration<double>(now-lastPresentationTime_).count();
            // Include slow frames while physics advances, but exclude idle time.
            if(seconds>0 && (seconds<=.25 || physicsAdvanced)) {
                presentationPeriod_=presentationPeriod_>0 ? .85*presentationPeriod_+.15*seconds : seconds;
                if(presentationRate) presentationRate(1./presentationPeriod_,renderMs);
            } else presentationPeriod_=0.;
        }
        lastPresentationTime_=now;hasPresentationTime_=true;
    }
    void acceptFrame(RenderedFrame frame,uint64_t physicsStep=0) {
        if (frame.id<=presented_) return;
        presented_=frame.id;
        if (!frame.error.isEmpty()) {
            if (frame.id==request_.frameId) {
                failed_=true; loading_=false; loadingPulse_.stop(); tick_.stop();
                if (error) error(frame.error);
            }
            return;
        }
        lastImage_=std::move(frame.image);
        imageFrameId_=frame.id;imagePhysicsStep_=physicsStep;imageRenderMs_=frame.milliseconds;
        if(nativeWindow_)recordPresentation(frame.id,physicsStep,frame.milliseconds);
        loading_=false; loadingPulse_.stop();
        if (diagnostics && !frame.diagnostics.isEmpty()) diagnostics(frame.diagnostics);
        lastFrame=QString("%1 × %2   ·   %3   ·   %4 ms · Affichage %5 Hz · Pas physiques non affichés %6")
            .arg(frame.size.width()).arg(frame.size.height()).arg(frame.backend).arg(frame.milliseconds,0,'f',1)
            .arg(presentationPeriod_>0 ? 1./presentationPeriod_ : 60.,0,'f',1).arg(qulonglong(skippedPhysicsSteps_));
        if (status) status(lastFrame);
    }
    QString renderFrame(QImage* image=nullptr) {
        if(benchmarkSuspended_)return "Rendu suspendu pendant le benchmark";
        auto problem=prepareFrame(false);
        if (!problem.isEmpty()) return problem;
        auto frame=worker_.renderSync(request_,frameTrace_);
        if (!frame.error.isEmpty()) return frame.error;
        if (image) *image=frame.image;
        acceptFrame(std::move(frame),preparedPhysicsStep_);
        if (nativeWindow_) invalidate();
        return {};
    }
    QString lastFrame;

protected:
    bool event(QEvent* event) override {
        const bool changed=event->type()==QEvent::WinIdChange && nativeWindow_;
        const bool result=QWidget::event(event);
        if (changed) QTimer::singleShot(0,this,[this] {
            if (isVisible()) { nativeWindow_=quintptr(winId()); invalidate(); }
        });
        return result;
    }
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event); invalidate();
    }
    void invalidate() {
        dirty_=true;
        if(benchmarkSuspended_)return;
        if (!nativeWindow_) { update(); return; }
        if (renderScheduled_) return;
        renderScheduled_=true;
        QTimer::singleShot(0,this,[this] { renderScheduled_=false; submitDirtyFrame(); });
    }
    void submitDirtyFrame() {
        if (benchmarkSuspended_ || !isVisible() || window()->isMinimized() || !dirty_ || failed_) return;
        if (dirty_ && !failed_ && !rendering_) {
            dirty_=false;
            const auto problem=prepareFrame();
            if (!problem.isEmpty()) {
                failed_=true;
                QTimer::singleShot(0,this,[this,problem]{ if (error) error(problem); });
            } else {
                rendering_=true;
                worker_.submit(request_,[this,step=preparedPhysicsStep_](RenderedFrame frame) {
                    QMetaObject::invokeMethod(this,[this,step,frame=std::move(frame)]() mutable {
                        rendering_=false;
                        acceptFrame(std::move(frame),step);
                        if (nativeWindow_) { if(dirty_) invalidate(); }
                        else update();
                    },Qt::QueuedConnection);
                },frameTrace_);
            }
        }
    }
    void showEvent(QShowEvent* event) override {
        QWidget::showEvent(event); invalidate();
    }
    void paintEvent(QPaintEvent*) override {
        cse::warp::profile::Activity timing(cse::warp::profile::ActivityId::UiPaint);
        if (automated || !isVisible() || window()->isMinimized()) return;
        submitDirtyFrame();
        if (nativeWindow_) return;
        QPainter painter(this);
        painter.fillRect(rect(),Qt::black);
        if (!lastImage_.isNull()) {
            const QSize fitted=lastImage_.size().scaled(size(),Qt::KeepAspectRatio);
            const QRect area(QPoint((width()-fitted.width())/2,(height()-fitted.height())/2),fitted);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(area,lastImage_);
        }
        if (loading_) {
            painter.fillRect(rect(),QColor(8,15,23,190));
            const QRectF box((width()-360)*.5,(height()-106)*.5,360,106);
            painter.setPen(QColor("#3c5267")); painter.setBrush(QColor("#101923"));
            painter.drawRoundedRect(box,8,8);
            const QRectF ring(box.left()+20,box.top()+27,42,42);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(QColor("#7ee8e8"),3,Qt::SolidLine,Qt::RoundCap));
            painter.drawArc(ring,(pulse_*24%360)*16,250*16);
            painter.setPen(QColor("#e2eaf4"));
            painter.drawText(box.adjusted(78,12,-12,-48),Qt::AlignVCenter|Qt::TextWordWrap,"Préparation du backend");
            painter.setPen(QColor("#9fb3c7"));
            painter.drawText(box.adjusted(78,49,-12,-8),Qt::AlignVCenter|Qt::TextWordWrap,"Calcul de la première image…");
        }
        painter.end();
        if(!lastImage_.isNull())recordPresentation(imageFrameId_,imagePhysicsStep_,imageRenderMs_);
    }
    void keyPressEvent(QKeyEvent* event) override {
        if(benchmarkSuspended_) { event->ignore(); return; }
        const int key = event->key();
        if (event->isAutoRepeat()) return;
        if (walking_ && key==Qt::Key_Space) {
            if (physicsEnabled_ && character_.jump()) {
                if (!tick_.isActive()) { delta_.start(); tick_.start(); }
            }
            event->accept(); return;
        }
        switch (key) {
        case Qt::Key_Z: case Qt::Key_W: case Qt::Key_S: case Qt::Key_A:
        case Qt::Key_Q: case Qt::Key_D: case Qt::Key_Space: case Qt::Key_Control:
        case Qt::Key_Left: case Qt::Key_Right: case Qt::Key_Down: case Qt::Key_Up:
            keys_.insert(key);
            navigationActivity();
            if (!tick_.isActive()) { delta_.start(); tick_.start(); }
            break;
        default: QWidget::keyPressEvent(event); break;
        }
    }
    void keyReleaseEvent(QKeyEvent* event) override {
        if (event->isAutoRepeat()) return;
        keys_.remove(event->key());
        if (keys_.isEmpty() && !walking_) tick_.stop();
    }
    void focusOutEvent(QFocusEvent* event) override {
        keys_.clear();
        if (!walking_) tick_.stop();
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
        navigationActivity();
        const auto d = event->position() - last_;
        last_ = event->position();
        yaw_ += float(d.x()) * 0.004f;
        pitch_ = std::clamp(pitch_ - float(d.y())*0.004f, -1.565f, 1.565f);
        request_.camera.target = point(vec(request_.camera.position) + forward());
        invalidate();
    }
    void wheelEvent(QWheelEvent* event) override {
        navigationActivity();
        auto& fov = request_.camera.fieldOfViewDegrees;
        fov = std::clamp(fov - event->angleDelta().y()/40.0, 15.0, 170.0);
        invalidate();
    }

private:
    void navigationActivity() {
        if (!fastNavigation_ || automated) return;
        navigating_=true; navigationIdle_.start();
    }
    void placeWalkingCamera() {
        const auto p=character_.eye();
        const QVector3D eye(p.x,p.y,p.z);
        request_.camera.position=point(eye);
        request_.camera.target=point(eye+forward());
    }
    QVector3D forward() const {
        return {std::sin(yaw_)*std::cos(pitch_), std::sin(pitch_), -std::cos(yaw_)*std::cos(pitch_)};
    }
    void moveCamera() {
        cse::warp::profile::Activity timing(cse::warp::profile::ActivityId::Navigation);
        if (!keys_.isEmpty()) navigationActivity();
        const float seconds = std::min(delta_.restart()*0.001f, 0.1f);
        auto down = [this](int key) { return keys_.contains(key); };
        const int ahead = (down(Qt::Key_Z) || down(Qt::Key_W) || down(Qt::Key_Up)) -
                          (down(Qt::Key_S) || down(Qt::Key_Down));
        const int side = (down(Qt::Key_D) || down(Qt::Key_Right)) -
                         (down(Qt::Key_A) || down(Qt::Key_Q) || down(Qt::Key_Left));
        const int rise = down(Qt::Key_Space) - down(Qt::Key_Control);
        const QVector3D right(std::cos(yaw_), 0, std::sin(yaw_));
        if (walking_) {
            if (!physicsEnabled_) return;
            std::string error;
            if (!collision_.synchronize(error)) {
                walking_=false; tick_.stop();
                if (log) log("Collision : "+QString::fromStdString(error));
                return;
            }
            const auto before=character_.eye();
            character_.crouch(collision_.world(),down(Qt::Key_Control));
            QVector3D horizontal=QVector3D(std::sin(yaw_),0,-std::cos(yaw_))*float(ahead)+right*float(side);
            const float speed=QApplication::keyboardModifiers().testFlag(Qt::ShiftModifier) ? 7.5f : 2.5f;
            horizontal=horizontal.normalized()*(seconds*speed);
            character_.advance(collision_.world(),{horizontal.x(),0,horizontal.z()},seconds);
            const auto after=character_.eye();
            if (std::abs(after.x-before.x)+std::abs(after.y-before.y)+std::abs(after.z-before.z)>1.e-6f) {
                placeWalkingCamera(); invalidate();
            }
            return;
        }
        const auto velocity = forward()*float(ahead) + right*float(side) + QVector3D(0,float(rise),0);
        const float speed = QApplication::keyboardModifiers().testFlag(Qt::ShiftModifier) ? 24.f : 6.f;
        const auto eye = vec(request_.camera.position) + velocity.normalized()*seconds*speed;
        request_.camera.position = point(eye);
        request_.camera.target = point(eye + forward());
        invalidate();
    }
    Scene& scene_;
    SceneCollision collision_;
    physics::CharacterController character_;
    RenderWorker worker_;
    render::RenderRequest request_;
    PipelineHandoffs frameTrace_;
    QSize renderSize_;
    QImage lastImage_;
    QTimer tick_;
    QTimer loadingPulse_;
    QTimer navigationIdle_;
    QTimer profileTimer_;
    QElapsedTimer delta_;
    QSet<int> keys_;
    QPointF last_;
    float yaw_ = 0, pitch_ = 0;
    bool failed_ = false, dirty_=true;
    bool loading_=true;
    int pulse_=0;
    quintptr nativeWindow_=0;
    bool renderScheduled_=false, profiling_=false, rendering_=false, benchmarkSuspended_=false;
    bool walking_=false, physicsEnabled_=true;
    unsigned requestedMsaa_=4;
    bool fastNavigation_=false, navigating_=false;
    uint64_t presented_=0,preparedPhysicsStep_=0,imagePhysicsStep_=0,imageFrameId_=0;
    uint64_t lastPresentedFrame_=0,lastPresentedPhysicsStep_=0,skippedPhysicsSteps_=0;
    ScenePhysics* physics_=nullptr;
    std::chrono::steady_clock::time_point lastPresentationTime_{};
    double presentationPeriod_=0.,imageRenderMs_=0.;
    bool hasPresentationTime_=false;
};

class Viewer final : public QMainWindow {
public:
    ~Viewer() override { physicsRunner_.reset(); }
    Viewer(Scene data, bool software, bool captureMode, const QString& initialBackend,const QString& sceneFolder, UpdateService& updates) : scene_(std::move(data)), physics_(scene_.runtime),
        authoredLighting_(scene_.lighting) {
        sceneFolder_=sceneFolder;
        physics_.setSceneHour(authoredLighting_.hourOfDay);
        const auto sourceRevision = QString::fromStdString(scene_.runtime->scene().revision);
        QFile manifest(QDir(sceneFolder).filePath("scene-resources.json"));
        QString revision=sourceRevision;
        if(manifest.open(QIODevice::ReadOnly)) {
            const auto version=QJsonDocument::fromJson(manifest.readAll()).object().value("sceneVersion").toString();
            if(!version.isEmpty())revision=version;
        }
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
        auto* sound = new QPushButton("Son", toolbar);
        sound->setCheckable(true);
        sound->setToolTip("Activer ou couper la radio, quel que soit le backend");
        auto* capture = new QPushButton("Capture PNG", toolbar);
        capture->setToolTip("Enregistrer le rendu sans l’interface (F12)");
        auto* full = new QPushButton("Plein écran  F11", toolbar);
        row->addWidget(reset);
        row->addStretch();
        row->addWidget(shadows);
        row->addWidget(sound);
        row->addWidget(capture);
        row->addWidget(full);
        view_ = new Viewport(scene_, software, panel);
        view_->automated = captureMode;
        view_->enableNativePresentation(!captureMode);
        auto* settingsBar=new QWidget(panel);
        auto* settingsRow=new QVBoxLayout(settingsBar);
        settingsRow->setSpacing(7);
        settingsRow->setContentsMargins(14,4,14,7);
        auto* backend=new QComboBox(settingsBar);
        for (const auto& entry : std::vector<std::pair<QString,QString>>{
            {"DX11 raster","dx11_raster"},{"Vulkan","vulkan"},{"LumaTrace","lumatrace"},
            {"DX11 compute","dx11_compute"},{"CPU / GI","cpu_gi"}}) backend->addItem(entry.first,entry.second);
        backend->addItem("NRU / expérimental","nru");
        if (auto* model=qobject_cast<QStandardItemModel*>(backend->model())) {
            if (auto* item=model->item(backend->count()-1)) {
                item->setEnabled(false);
                item->setToolTip("NRU est désactivé pendant la validation du compositeur.");
            }
        }
#ifdef _WIN32
        const QString defaultBackend="dx11_raster";
#else
        const QString defaultBackend="cpu_gi";
#endif
        const QString chosen=initialBackend.isEmpty() ? defaultBackend : initialBackend;
        const int chosenIndex=backend->findData(chosen);
        if (chosenIndex<0) throw std::runtime_error("Backend inconnu");
        if (chosen=="nru") throw std::runtime_error("NRU est désactivé dans cette version de l’interface");
        backend->setCurrentIndex(chosenIndex);
        if (chosen!=defaultBackend && !view_->setBackend(chosen)) throw std::runtime_error("Backend indisponible");
        auto* sideButton=new QPushButton("Changer de côté",settingsBar);
        settingsRow->addWidget(sideButton);
        settingsRow->addWidget(new QLabel("Rendu",settingsBar));
        settingsRow->addWidget(new QLabel("Backend",settingsBar)); settingsRow->addWidget(backend);
        auto* resolution=new QComboBox(settingsBar);
        resolution->addItem("Fenêtre",QSize());
        for (const QSize size : {QSize(1280,720),QSize(1366,768),QSize(1920,1080),QSize(2560,1440),QSize(3840,2160)})
            resolution->addItem(QString("%1 × %2").arg(size.width()).arg(size.height()),size);
        resolution->addItem("Personnalisée…");
        settingsRow->addWidget(new QLabel("Résolution",settingsBar)); settingsRow->addWidget(resolution);
        auto* msaa=new QComboBox(settingsBar);
        for (int n : {1,2,4,8}) msaa->addItem(QString::number(n)+"×",n);
        msaa->setCurrentIndex(msaa->findData(4));
        msaa->setToolTip("MSAA sur les rasteriseurs, échantillonnage spatial sur les autres backends");
        settingsRow->addWidget(new QLabel("MSAA / AA",settingsBar)); settingsRow->addWidget(msaa);
        auto* fov=new QDoubleSpinBox(settingsBar); fov->setRange(15,170); fov->setSuffix("°"); fov->setValue(view_->fov());
        settingsRow->addWidget(new QLabel("FOV horizontal",settingsBar)); settingsRow->addWidget(fov);
        auto* debugButton=new QPushButton("Debug",settingsBar);
        auto* modulesButton=new QPushButton("Modules",settingsBar);
        auto* physicsButton=new QPushButton("Physique",settingsBar);
        auto* environmentButton=new QPushButton("Environnement",settingsBar);
        auto* atmosphereButton=new QPushButton("Atmosphère",settingsBar);
        auto* audioButton=new QPushButton("Audio",settingsBar);
        auto* profileButton=new QPushButton("Profilage",settingsBar);
        auto* benchButton=new QPushButton("Laboratoire",settingsBar);
        auto* hardwareButton=new QPushButton("Matériel GPU",settingsBar);
        auto* editorButton=new QPushButton("Éditeur",settingsBar);
        auto* updateButton=new QPushButton("Mises à jour",settingsBar);
        settingsRow->addWidget(new QLabel("Outils",settingsBar));
        // Keep every tool directly accessible in the dock. The surrounding
        // scroll area handles shorter windows without hiding any actions.
        auto* toolsGrid=new QGridLayout;
        toolsGrid->setContentsMargins(0,0,0,0);
        toolsGrid->setHorizontalSpacing(6); toolsGrid->setVerticalSpacing(5);
        toolsGrid->setColumnStretch(0,1); toolsGrid->setColumnStretch(1,1);
        int toolIndex=0;
        for (auto* button:{modulesButton,physicsButton,environmentButton,benchButton,
                           debugButton,atmosphereButton,audioButton,profileButton,
                           hardwareButton,editorButton,updateButton}) {
            button->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
            toolsGrid->addWidget(button,toolIndex/2,toolIndex%2,1,button==updateButton?2:1);
            ++toolIndex;
        }
        settingsRow->addLayout(toolsGrid); settingsRow->addStretch();
        connect(updateButton,&QPushButton::clicked,this,[this,&updates]{updates.showDialog(this);});
        auto* updateAction=menuBar()->addMenu("Outils")->addAction("Vérifier les mises à jour…");
        connect(updateAction,&QAction::triggered,this,[this,&updates]{updates.showDialog(this);});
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
        settingsDock_=new QDockWidget("Réglages WARP",this);
        settingsDock_->setObjectName("warpSettingsDock");
        settingsDock_->setAllowedAreas(Qt::LeftDockWidgetArea|Qt::RightDockWidgetArea);
        auto* settingsScroll=new QScrollArea(settingsDock_);
        settingsScroll->setWidgetResizable(true);
        settingsScroll->setWidget(settingsBar);
        settingsScroll->setMinimumWidth(300); // Room for both columns of tool buttons.
        settingsDock_->setWidget(settingsScroll);
        addDockWidget(Qt::RightDockWidgetArea,settingsDock_);
        connect(sideButton,&QPushButton::clicked,this,[this]{
            const auto side=dockWidgetArea(settingsDock_);
            addDockWidget(side==Qt::RightDockWidgetArea ? Qt::LeftDockWidgetArea : Qt::RightDockWidgetArea,settingsDock_);
            settingsDock_->show();
        });
        auto* settingsAction=menuBar()->addMenu("Affichage")->addAction("Réglages WARP");
        connect(settingsAction,&QAction::triggered,this,[this]{showPanel(settingsDock_);});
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
        createAudioPanel(sound);
        createModulesPanel(chosen);
        view_->diagnostics=[this](const QString& json) { updateDiagnostics(json); };
        view_->log=[this](const QString& message){ appendLog(message); };
        view_->error = [this](const QString& message) {
            appendLog(message); QMessageBox::warning(this,"Rendu WARP",message);
        };
        connect(backend,&QComboBox::activated,this,[this,backend](int i){
            if (view_->setBackend(backend->itemData(i).toString())) {
                lastBackendIndex_=i;
                if (moduleBackendChanged_) moduleBackendChanged_(backend->itemData(i).toString());
            }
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
        connect(modulesButton,&QPushButton::clicked,this,[this]{ showPanel(modulesDock_); });
        connect(physicsButton,&QPushButton::clicked,this,[this]{ showPanel(physicsDock_); });
        connect(environmentButton,&QPushButton::clicked,this,[this]{ showPanel(environmentDock_); });
        connect(atmosphereButton,&QPushButton::clicked,this,[this]{ showPanel(atmosphereDock_); });
        connect(audioButton,&QPushButton::clicked,this,[this]{ showPanel(soundDock_); });
        connect(profileButton,&QPushButton::clicked,this,[this]{ openProfiler(); });
        connect(editorButton,&QPushButton::clicked,this,[this]{
            if(!sceneInspector_) sceneInspector_=new SceneInspector(scene_.runtime,[this]{view_->refresh();},this);
            sceneInspector_->show(); sceneInspector_->raise(); sceneInspector_->activateWindow();
        });
        connect(hardwareButton,&QPushButton::clicked,this,[this,benchButton]{
            if(!hardwareLab_) {
                hardwareLab_=new HardwareLabWindow(this);
                hardwareLab_->prepareMemoryRun=[this,benchButton](std::function<void()> ready) {
                    if(view_->benchmarkSuspended())return false;
                    if(benchWindow_)benchWindow_->setEnabled(false);
                    benchButton->setEnabled(false);
                    physicsRunner_.reset();
                    view_->suspendForBenchmark(std::move(ready));
                    return true;
                };
                hardwareLab_->resumeViewer=[this,benchButton] {
                    benchButton->setEnabled(true);
                    startPhysicsRunner(true);
                    view_->resumeAfterBenchmark();
                    if(benchWindow_)benchWindow_->setEnabled(true);
                };
            }
            hardwareLab_->show(); hardwareLab_->raise(); hardwareLab_->activateWindow();
        });
        connect(benchButton,&QPushButton::clicked,this,[this]{
            if(!benchWindow_) {
                benchWindow_=new BenchmarkWindow(sceneFolder_,this);
                benchWindow_->log=[this](const QString& line){appendLog("Laboratoire · "+line);};
                benchWindow_->prepareRun=[this](std::function<void()> ready) {
                    if(hardwareLab_)hardwareLab_->setEnabled(false);
                    physicsRunner_.reset();
                    view_->suspendForBenchmark(std::move(ready));
                    appendLog("Laboratoire · rendu et physique interactifs en suspension");
                };
                benchWindow_->resumeViewer=[this] {
                    startPhysicsRunner(true);
                    view_->resumeAfterBenchmark();
                    if(hardwareLab_)hardwareLab_->setEnabled(true);
                    appendLog("Laboratoire · rendu et physique interactifs rétablis");
                };
            }
            benchWindow_->show();benchWindow_->raise();benchWindow_->activateWindow();
        });
        auto select = [this, cameras, fov] {
            view_->setCamera(cameras->currentIndex());
            const QSignalBlocker block(fov); fov->setValue(view_->fov());
            view_->setFocus();
        };
        connect(cameras, &QComboBox::activated, this, select);
        connect(reset, &QPushButton::clicked, this, select);
        connect(shadows, &QPushButton::toggled, view_, &Viewport::setShadows);
        connect(capture, &QPushButton::clicked, this, [this] { saveImage(); });
        auto toggle = [this, toolbar, bottom] {
            const bool showControls = isFullScreen();
            toolbar->setVisible(showControls);
            settingsDock_->setVisible(showControls);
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
        new QShortcut(QKeySequence(Qt::Key_O),this,[this]{
            if(!physics_.triggerKey("O") && physics_.legacyToggleAvailable())togglePhysics();
            else updatePhysicsPanel();
        });
        for(const auto& key:physics_.scriptKeys()) {
            if(key=="O")continue;
            auto* shortcut=new QShortcut(QKeySequence(key),this,[this,key]{
                physics_.triggerKey(key);updatePhysicsPanel();
            });
            shortcut->setAutoRepeat(false);
        }
        if (captureMode) {
            toolbar->hide();
            settingsDock_->hide();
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
    void openProfiler() {
        if(!profileWindow_) {
            profileWindow_=new ProfileWindow(this);
            profileWindow_->collectionChanged=[this](bool on){ view_->setProfiling(on); };
        }
        profileWindow_->openCollection();
    }
    void addStartupLog(const QStringList& stages) { for (const auto& stage:stages) appendLog(stage); }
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

protected:
    void closeEvent(QCloseEvent* event) override {
        QMainWindow::closeEvent(event);
        // Auxiliary windows must not keep WARP alive after the viewer closes.
        if(event->isAccepted())QCoreApplication::exit(0);
    }

private:
    void startPhysicsRunner(bool resumeFromNow=false) {
        physicsRunner_=std::make_unique<ScenePhysicsRunner>(physics_,[this] {
            QMetaObject::invokeMethod(this,[this] {
                if(!physicsRunner_ || !physicsRunner_->takeChanged())return;
                view_->refresh();
                if(!physics_.moving() || physicsClock_.elapsed()>=250) {
                    updatePhysicsPanel(); physicsClock_.restart();
                }
            },Qt::QueuedConnection);
        },resumeFromNow);
    }
    void updateDiagnostics(const QString& json) {
        auto obj=QJsonDocument::fromJson(json.toUtf8()).object();
        if (obj.isEmpty()) return;
        if(profileWindow_) profileWindow_->acceptFrame(obj);
        obj.remove("function_profile"); // avoid logging changing timing values every frame
        obj.remove("pipeline_handoffs");
        const auto formatted=QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented));
        if (formatted==lastDiagnostics_) return;
        lastDiagnostics_=formatted;
        if (debugDetails_) debugDetails_->setPlainText(formatted);
        appendLog("Backend " + obj.value("backend").toString() + "  ·  " + obj.value("version").toString() +
            (obj.value("feature_fallback").toBool() ? "  ·  repli de fonctionnalité" : ""));
    }

    void createModulesPanel(const QString& initial) {
        auto* panel=new RenderSettingsPanel(initial,[this](const render::RenderOptions& options,bool fast) {
            view_->setModuleOptions(options); view_->setFastNavigation(fast);
            if (weatherClouds_) { const QSignalBlocker block(weatherClouds_); weatherClouds_->setChecked(options.rasterClouds); }
            if (weatherZ_) { const QSignalBlocker block(weatherZ_); weatherZ_->setChecked(options.zAtmosphere); }
        });
        modulePanel_=panel;
        moduleBackendChanged_=[panel](const QString& id){panel->setBackend(id);};
        modulesDock_=new QDockWidget("Modules et qualité",this);
        modulesDock_->setWidget(panel); addDockWidget(Qt::RightDockWidgetArea,modulesDock_); modulesDock_->hide();
    }
    void appendLog(const QString& message) {
        if (debugLog_) debugLog_->appendPlainText(QDateTime::currentDateTime().toString("HH:mm:ss.zzz")+"  "+message);
    }
    void showPanel(QDockWidget* dock) {
        if (!dock) return;
        if (dock!=settingsDock_) {
            dock->setFloating(false);
            tabifyDockWidget(settingsDock_,dock);
        } else {
            dock->setFloating(false);
            if (dockWidgetArea(dock)==Qt::NoDockWidgetArea) addDockWidget(Qt::RightDockWidgetArea,dock);
        }
        dock->show(); dock->raise();
    }
    void togglePhysics() {
        physics_.toggle();
        if (!physics_.legacyToggleAvailable()) appendLog("Aucune articulation historique dans cette scène");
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
    bool exteriorNight_=false;
    void applyEnvironment(double hour, double sun, bool local, double exposure, bool exteriorAuto) {
        physics_.setSceneHour(hour);
        auto lighting=authoredLighting_;
        lighting.hourOfDay=hour; lighting.shadowHour=hour; lighting.shadowPrefetchHour=hour;
        if (hour!=authoredLighting_.hourOfDay) {
            const auto motion=cse::weather::solarMotion(float(hour));
            lighting.sun.direction={motion.east,motion.up,motion.north};
        }
        lighting.sun.intensity=sun;
        if (exteriorAuto) {
            const auto motion=cse::weather::solarMotion(float(hour));
            // Separate thresholds prevent flicker around the horizon.
            if (motion.up<0.04f) exteriorNight_=true;
            else if (motion.up>0.08f) exteriorNight_=false;
            for (auto& light:lighting.localLights) if (light.exterior) light.enabled=exteriorNight_;
        }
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
        auto* heading=new QLabel("Versions et état rapportés par le backend",debug);
        debugLayout->addWidget(heading);
        debugDetails_=new QPlainTextEdit(debug); debugDetails_->setReadOnly(true);
        debugDetails_->setMaximumHeight(240);
        debugDetails_->setPlainText("En attente de la première image…");
        debugLayout->addWidget(debugDetails_);
        debugLayout->addWidget(new QLabel("Journal",debug));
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
        toggle->setVisible(physics_.legacyToggleAvailable());
        auto* walking=new QCheckBox("Marche au sol et collisions",physics);
        walking->setToolTip("ZQSD pour marcher, Espace pour sauter, Ctrl pour s’accroupir, Maj pour courir.");
        physicsLayout->addWidget(enabled); physicsLayout->addWidget(walking); physicsLayout->addWidget(toggle);
        for(const auto& name:physics_.scriptButtons()) {
            auto* button=new QPushButton(name,physics);physicsLayout->addWidget(button);
            connect(button,&QPushButton::clicked,this,[this,name]{physics_.triggerButton(name);updatePhysicsPanel();});
        }
        connect(walking,&QCheckBox::toggled,this,[this,walking](bool on) {
            QString error;
            if (!view_->setWalking(on,error)) {
                const QSignalBlocker block(walking); walking->setChecked(false);
                appendLog("Marche : "+error); QMessageBox::warning(this,"Marche",error);
            } else { appendLog(on?"Marche active":"Vol libre"); view_->setFocus(); }
        });
        auto* flow=new QTreeWidget(physics); flow->setHeaderLabel("Script de physique");
        for(const auto& line:physics_.scriptDescription())new QTreeWidgetItem(flow,QStringList{line});
        physicsLayout->addWidget(flow);
        jointState_=new QTreeWidget(physics); jointState_->setHeaderLabel("Objets physiques et état");
        physicsLayout->addWidget(jointState_); updatePhysicsPanel();
        auto* controls=new QHBoxLayout;
        auto* joint=new QComboBox(physics);
        for (const auto& name:physics_.jointNames()) joint->addItem(name);
        auto* target=new QSlider(Qt::Horizontal,physics); target->setRange(0,100);
        target->setToolTip("Ouverture de l’articulation (%)");
        auto* applyTarget=new QPushButton("Appliquer",physics);
        controls->addWidget(joint); controls->addWidget(target); controls->addWidget(applyTarget);
        physicsLayout->addLayout(controls);
        joint->setVisible(joint->count()>0);target->setVisible(joint->count()>0);
        applyTarget->setVisible(joint->count()>0);
        connect(applyTarget,&QPushButton::clicked,this,[this,joint,target]{
            physics_.setTarget(joint->currentIndex(),target->value()/100.f);
            updatePhysicsPanel();
        });
        physics_.log=[this](const QString& s){
            QMetaObject::invokeMethod(this,[this,s]{appendLog(s);},Qt::QueuedConnection);
        };
        connect(toggle,&QPushButton::clicked,this,[this]{ togglePhysics(); });
        connect(enabled,&QCheckBox::toggled,this,[this](bool on){ physics_.setEnabled(on); view_->setPhysicsEnabled(on); appendLog(on?"Physique active":"Physique en pause"); });
        physicsDock_=dock("Moteur physique",physics);
        physicsClock_.start();
        startPhysicsRunner();
        view_->setScenePhysics(&physics_);
        view_->presentationRate=[this](double fps,double renderMs) {
            if(physicsRunner_)physicsRunner_->setPresentationFps(fps,renderMs);
        };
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
        auto* cycle=new QCheckBox("Cycle jour/nuit",environment);
        auto* exterior=new QCheckBox("Éclairage extérieur automatique",environment);
        exterior->setChecked(true);
        form->addRow(cycle); form->addRow(exterior);
        auto* clock=new QTimer(environment); clock->setInterval(250);
        connect(cycle,&QCheckBox::toggled,clock,[clock](bool on){ if(on) clock->start(); else clock->stop(); });
        connect(clock,&QTimer::timeout,hour,[hour]{ hour->setValue(std::fmod(hour->value()+0.1,24.0)); });
        auto apply=[this,hour,sun,local,exposure,exterior]{
            applyEnvironment(hour->value(),sun->value(),local->isChecked(),exposure->value(),exterior->isChecked());
        };
        connect(exterior,&QCheckBox::toggled,this,[apply](bool){apply();});
        connect(hour,&QDoubleSpinBox::valueChanged,this,[apply](double){apply();});
        connect(sun,&QDoubleSpinBox::valueChanged,this,[apply](double){apply();});
        connect(exposure,&QDoubleSpinBox::valueChanged,this,[apply](double){apply();});
        connect(local,&QCheckBox::toggled,this,[apply](bool){apply();});
        auto* reset=new QPushButton("Valeurs de la scène",environment); form->addRow(reset);
        connect(reset,&QPushButton::clicked,this,[this,hour,sun,local,exposure,cycle,exterior]{
            cycle->setChecked(false);
            { QSignalBlocker a(hour),b(sun),c(local),d(exposure),e(exterior);
              hour->setValue(authoredLighting_.hourOfDay); sun->setValue(authoredLighting_.sun.intensity);
              local->setChecked(true); exterior->setChecked(true); exposure->setValue(.95); }
            physics_.setSceneHour(authoredLighting_.hourOfDay);
            view_->setLighting(authoredLighting_); view_->setExposure(.95); appendLog("Environnement restauré");
        });
        environmentDock_=dock("Environnement de la scène",environment);
        auto* weather=new QWidget;
        auto* weatherForm=new QFormLayout(weather);
        weatherClouds_=new QCheckBox("Nuages animés",weather);
        weatherZ_=new QCheckBox("Z-Atmosphere",weather);
        weatherZ_->setToolTip("Grain lumineux discret sur les chemins GPU compatibles.");
        auto* rainMode=new QComboBox(weather);
        rainMode->addItem("Désactivée",0); rainMode->addItem("Manuelle",1);
        rainMode->addItem("Automatique · nuages et nuit",2);
        auto* rainStrength=new QDoubleSpinBox(weather);
        rainStrength->setRange(0,1); rainStrength->setSingleStep(.1); rainStrength->setValue(.35);
        weatherForm->addRow(weatherClouds_); weatherForm->addRow(weatherZ_);
        weatherForm->addRow("Pluie",rainMode); weatherForm->addRow("Intensité",rainStrength);
        auto* note=new QLabel("Pluie GPU avec profondeur sur DX11, Vulkan et LT compatibles. Le mode automatique dépend des nuages et de l’heure.",weather);
        note->setWordWrap(true); weatherForm->addRow(note);
        auto* rainTimer=new QTimer(weather); rainTimer->setInterval(50);
        rainClock_.start();
        connect(rainTimer,&QTimer::timeout,this,[this]{view_->setWeatherTime(rainClock_.elapsed()*.001);});
        auto applyRain=[this,rainMode,rainStrength,rainTimer]{
            const unsigned mode=rainMode->currentData().toUInt();
            view_->setRain(mode,rainStrength->value());
            if (mode && rainStrength->value()>0) rainTimer->start(); else rainTimer->stop();
        };
        connect(rainMode,&QComboBox::currentIndexChanged,this,[applyRain](int){applyRain();});
        connect(rainStrength,&QDoubleSpinBox::valueChanged,this,[applyRain](double){applyRain();});
        connect(weatherClouds_,&QCheckBox::toggled,this,[this](bool on){if(modulePanel_) modulePanel_->setClouds(on);});
        connect(weatherZ_,&QCheckBox::toggled,this,[this](bool on){if(modulePanel_) modulePanel_->setAtmosphere(on);});
        atmosphereDock_=dock("Atmosphère",weather);
        tabifyDockWidget(physicsDock_,environmentDock_);
        tabifyDockWidget(physicsDock_,atmosphereDock_);
    }
    void createAudioPanel(QPushButton* sound) {
        auto* content=new QWidget;
        auto* layout=new QVBoxLayout(content);
        auto* enabled=new QCheckBox("Son actif",content);
        auto* source=new QComboBox(content);
        source->addItem("Radio Internet"); source->addItem("WAV local");
        source->setCurrentIndex(audio_.internet() ? 0 : 1);
        auto* volume=new QSlider(Qt::Horizontal,content);
        volume->setRange(0,100); volume->setValue(audio_.volume());
        auto* level=new QLabel(QString("Volume : %1 %").arg(volume->value()),content);
        auto* path=new QLabel(audio_.file(),content);
        path->setWordWrap(true);
        auto* status=new QLabel("Son désactivé",content);
        status->setWordWrap(true);
        auto* choose=new QPushButton("Choisir un WAV local…",content);
        auto* reset=new QPushButton("Signal de test V17",content);
        layout->addWidget(enabled); layout->addWidget(new QLabel("Source",content)); layout->addWidget(source);
        layout->addWidget(level); layout->addWidget(volume);
        layout->addWidget(new QLabel("WAV local · secours si le flux est indisponible",content)); layout->addWidget(path);
        layout->addWidget(choose); layout->addWidget(reset); layout->addWidget(status); layout->addStretch();
        soundDock_=new QDockWidget("Son WARP",this);
        soundDock_->setWidget(content); addDockWidget(Qt::RightDockWidgetArea,soundDock_); soundDock_->hide();
        audio_.status=[this,sound,enabled,status](const QString& message) {
            const QSignalBlocker a(sound),b(enabled);
            sound->setChecked(audio_.enabled()); enabled->setChecked(audio_.enabled());
            status->setText(message); appendLog(message);
        };
        auto toggle=[this](bool on){ audio_.setEnabled(on); };
        connect(sound,&QPushButton::toggled,this,toggle);
        connect(enabled,&QCheckBox::toggled,this,toggle);
        connect(source,&QComboBox::currentIndexChanged,this,[this](int index){ audio_.setInternet(index==0); });
        connect(volume,&QSlider::valueChanged,this,[this,level](int value){
            audio_.setVolume(value); level->setText(QString("Volume : %1 %").arg(value));
        });
        connect(choose,&QPushButton::clicked,this,[this,path]{
            const auto file=QFileDialog::getOpenFileName(this,"Choisir un WAV local",audio_.file(),"Audio WAV (*.wav)");
            if (!file.isEmpty()) { audio_.setFile(file); path->setText(audio_.file()); }
        });
        connect(reset,&QPushButton::clicked,this,[this,path]{ audio_.resetFile(); path->setText(audio_.file()); });
    }
    void saveImage() {
        cse::warp::profile::Activity timing(cse::warp::profile::ActivityId::Capture);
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
    std::unique_ptr<ScenePhysicsRunner> physicsRunner_;
    SceneAudio audio_;
    QString sceneFolder_;
    SceneInspector* sceneInspector_=nullptr;
    HardwareLabWindow* hardwareLab_=nullptr;
    BenchmarkWindow* benchWindow_=nullptr;
    ProfileWindow* profileWindow_=nullptr;
    render::LightingState authoredLighting_;
    Viewport* view_ = nullptr;
    QDockWidget *settingsDock_=nullptr,*debugDock_=nullptr,*physicsDock_=nullptr,*environmentDock_=nullptr,*atmosphereDock_=nullptr,*modulesDock_=nullptr,*soundDock_=nullptr;
    RenderSettingsPanel* modulePanel_=nullptr;
    QCheckBox *weatherClouds_=nullptr,*weatherZ_=nullptr;
    QElapsedTimer rainClock_;
    QPlainTextEdit* debugLog_=nullptr;
    QPlainTextEdit* debugDetails_=nullptr;
    QString lastDiagnostics_;
    std::function<void(const QString&)> moduleBackendChanged_;
    QTreeWidget* jointState_=nullptr;
    QElapsedTimer physicsClock_;
    bool maximized_ = false;
    int lastBackendIndex_=0;
};
} // namespace
} // namespace cse::warp::viewer


// The engine updater deliberately preserves the scene directory. Install the
// independently versioned scene before opening any scene resources.
static bool updateInstalledScene(QStringList& history) {
#ifdef Q_OS_WIN
    const QDir root(QCoreApplication::applicationDirPath());
    const auto jsonFile=[](const QString& path) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return QJsonObject{};
        return QJsonDocument::fromJson(f.readAll()).object();
    };
    const auto lock=jsonFile(root.filePath("scene-lock.json"));
    if (lock.isEmpty()) return true; // Development launches can supply their own scene.
    // The first engine update can restart the executable directly. Apply the
    // scene script here before any scene resource is opened in that case too.
    const auto applySceneScript=[&]() {
        const auto pack=jsonFile(root.filePath("scene/scene-resources.json"));
        if (pack.value("sceneId").toString()!="civic-main" ||
            pack.value("sceneVersion").toString()!="SCENE-18.002") return;
        const auto script=root.filePath("Apply-WarpSceneScript.ps1");
        if (!QFile::exists(script)) {
            history << "Script de scène 18.003 indisponible.";
            return;
        }
        QProcess process;
        process.setProcessChannelMode(QProcess::MergedChannels);
        const auto powershell=qEnvironmentVariable("SystemRoot")+"/System32/WindowsPowerShell/v1.0/powershell.exe";
        process.start(powershell,{"-NoProfile","-NonInteractive","-ExecutionPolicy","Bypass",
            "-WindowStyle","Hidden","-File",script,"-Root",root.absolutePath(),
            "-OwnerProcessId",QString::number(QCoreApplication::applicationPid())});
        if (!process.waitForStarted(10000)) {
            history << "Impossible de démarrer la mise à jour du script de scène.";
            return;
        }
        QProgressDialog progress("Mise à jour des sculptures…",QString{},0,0);
        progress.setCancelButton(nullptr);
        progress.setWindowTitle("CSE WARP");
        progress.setWindowModality(Qt::ApplicationModal);
        progress.setMinimumDuration(0);
        progress.show();
        while (process.state()!=QProcess::NotRunning) {
            process.waitForFinished(100);
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents,50);
        }
        progress.close();
        if (process.exitStatus()!=QProcess::NormalExit || process.exitCode()!=0) {
            history << "Mise à jour du script de scène 18.003 impossible.";
            const auto log=QDir(qEnvironmentVariable("LOCALAPPDATA"))
                .filePath("CSE WARP/scene-script-update.log");
            QMessageBox::warning(nullptr,"Scène WARP",
                "Le script 18.003 n'a pas été appliqué. La scène locale est conservée.\nJournal : "+
                QDir::toNativeSeparators(log));
        } else if (jsonFile(root.filePath("scene/scene-resources.json")).value("sceneVersion").toString()=="SCENE-18.003") {
            history << "Script de scène SCENE-18.003 installé.";
        } else history << "Le script de scène 18.003 n'a pas modifié la scène.";
    };
    const auto pack=jsonFile(root.filePath("scene/scene-resources.json"));
    const auto version=[](const QString& text) {
        static const QRegularExpression pattern("^SCENE-([0-9]+)\\.([0-9]+)$");
        const auto m=pattern.match(text);
        return m.hasMatch() ? QVersionNumber(m.captured(1).toInt(),m.captured(2).toInt()) : QVersionNumber{};
    };
    const auto target=version(lock.value("sceneVersion").toString());
    const auto current=version(pack.value("sceneVersion").toString());
    if (!target.isNull() && pack.value("sceneId").toString()==lock.value("sceneId").toString() &&
        !current.isNull() && QVersionNumber::compare(current,target)>=0) {
        applySceneScript();
        return true;
    }
    const bool hadScene=QFile::exists(root.filePath("scene/scene-resources.json"));
    const auto script=root.filePath("Update-WarpScene.ps1");
    if (target.isNull() || !QFile::exists(script)) {
        history << "Mise à jour de la scène indisponible.";
        if (hadScene) return true;
        QMessageBox::warning(nullptr,"Scène WARP","Le programme de mise à jour de la scène est absent ou invalide.");
        return false;
    }
    QProgressDialog progress("Installation de la scène WARP…",QString{},0,0);
    progress.setCancelButton(nullptr);
    progress.setWindowTitle("CSE WARP");
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(0);
    progress.show();
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    const auto powershell=qEnvironmentVariable("SystemRoot")+"/System32/WindowsPowerShell/v1.0/powershell.exe";
    process.start(powershell,{"-NoProfile","-NonInteractive","-ExecutionPolicy","Bypass",
        "-WindowStyle","Hidden","-File",script,"-InstallDir",root.absolutePath()});
    const bool started=process.waitForStarted(10000);
    if (started) {
        while (process.state()!=QProcess::NotRunning) {
            process.waitForFinished(100);
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents,50);
        }
    }
    progress.close();
    if (!started || process.exitStatus()!=QProcess::NormalExit || process.exitCode()!=0) {
        history << "Échec de la mise à jour de la scène · voir scene-update.log";
        QMessageBox::warning(nullptr,"Scène WARP",hadScene
            ? "La mise à jour de la scène a échoué. La scène locale est conservée. Consultez scene-update.log."
            : "La scène n’a pas pu être installée. Consultez scene-update.log et vérifiez la connexion.");
        return hadScene;
    }
    history << "Scène WARP vérifiée · "+lock.value("sceneVersion").toString();
    applySceneScript();
#else
    Q_UNUSED(history);
#endif
    return true;
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName("CSE WARP");
    app.setApplicationVersion(QString("V%1.%2").arg(CSE_WARP_ENGINE_MAJOR)
        .arg(int(CSE_WARP_ENGINE_BUILD), 3, 10, QLatin1Char('0')));
    const auto args = app.arguments();
    if(args.contains("--memory-benchmark"))return cse::warp::viewer::runMemoryBenchmark(args);
    if(args.contains("--scenario-run"))return cse::warp::viewer::runScenario(args);
    if(args.contains("--benchmark-run"))return cse::warp::viewer::runBenchmark(args);
    if(args.contains("--update-check"))return cse::warp::viewer::runUpdateCheck(args);
    if(args.contains("--scene-update-check"))return cse::warp::viewer::runSceneUpdateCheck(args);
    cse::warp::viewer::UpdateService updates;
    const bool profileAtStartup=args.contains("--profile");
    if(profileAtStartup) cse::warp::profile::setActivitiesEnabled(true);
    auto parameter = [&](const QString& name, const QString& fallback) {
        const int i = int(args.indexOf(name));
        return i < 0 ? fallback : args.value(i+1);
    };
    const auto folder = parameter("--scene", QCoreApplication::applicationDirPath() + "/scene");
    updates.setSceneDirectory(folder);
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
        QStringList startupHistory;
        if (!exporting && !args.contains("--scene") && !updateInstalledScene(startupHistory)) return 1;
        auto scene=exporting ? load(folder) : loadWithProgress(folder,startupHistory);
        Viewer window(std::move(scene), args.contains("--software"), exporting, parameter("--backend",{}),folder,updates);
        window.addStartupLog(startupHistory);
        if (exporting && args.contains("--size")) {
            const auto parts=parameter("--size",{}).split('x');
            bool a=false,b=false; const int w=parts.value(0).toInt(&a),h=parts.value(1).toInt(&b);
            if (!a || !b || w<16 || h<16 || w>7680 || h>4320) throw std::runtime_error("Résolution invalide");
            window.setCaptureResolution(QSize(w,h));
        }
        window.show();
        if(profileAtStartup && !exporting) window.openProfiler();
        if (exporting) {
            app.processEvents();
            window.exportViews(output, log, args.contains("--check-all-views"),parameter("--camera",{}));
            return 0;
        }
        updates.startAutomatic(&window);
        const int result=app.exec(); updates.onExit(); return result;
    } catch (const std::exception& e) {
        if (exporting) log.write(e.what());
        else QMessageBox::critical(nullptr, "CSE WARP — démarrage", QString::fromUtf8(e.what()));
        return 1;
    }
}


