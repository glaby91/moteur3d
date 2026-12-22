#include "v17_build_info.h"
#include "escargot_mode.h"
#include "telemetry/z_telemetry.h"
#include "telemetry/frame_snapshot.h"
#include <QInputDialog>
#include <QLineEdit>
#include "m3d_engine.h"
#include "src/m3d_walk_controller.h"
#include "exploration_motion.h"
#include "scope_zoom.h"
#include "camera_diagnostic.h"
#include "anomaly_catalog.h"
#include "frame_pacing.h"
#include "pool_ladder.h"
#include "weather/solar_cycle.h"
#include "weather/sky_compositor.h"
#include "radio_audio.h"
#include "scene_update_manager.h"
#include "scene_profile_remote.h"
#include "diagnostic_dashboard.h"
#include "moteur3d_v17_render.h"
#include "escargot/snail_vision.h"
#include "src/m3d_scene_v16.h"
#include "src/m3d_v16_bridge.h"
#include "physics/verriere_worker.h"
#include "scripts/wos_scene_runtime.h"
#include "object_scene_json.h"
#include "runtime_log_window.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QCheckBox>
#include <QCloseEvent>
#include <QClipboard>
#include <QCursor>
#include <QGuiApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeySequence>
#include <QToolBar>
#include <QProcess>
#include <QProgressBar>
#include <QRegularExpression>
#include <QDateTime>
#include <QStandardPaths>
#include <QFormLayout>
#include <QListView>
#include <QFutureWatcher>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImage>
#include <QIcon>
#include <QLabel>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QSet>
#include <QTimer>
#include <QVector3D>
#include <QAudioOutput>
#include <QMediaPlayer>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QThreadPool>
#include <QThread>
#include <QMainWindow>
#include <QMetaObject>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QScreen>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QSize>
#include <QSpinBox>
#include <QStatusBar>
#include <QSysInfo>
#include <QFontMetrics>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QStackedLayout>
#include <QWindow>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <memory>
#include <functional>
#include <limits>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dxgi1_2.h>
// Some Windows SDK headers still expose min/max macros; the native renderer
// already uses std::min/std::max extensively and must not be macro-expanded.
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif
#endif

using namespace m3d;
namespace {
int systemMemoryLoadPercent(){
#if defined(_WIN32)
    MEMORYSTATUSEX state{}; state.dwLength=sizeof(state);
    return GlobalMemoryStatusEx(&state)?int(state.dwMemoryLoad):-1;
#else
    return -1;
#endif
}
using Result = cse::v17render::Result;
class SnailOverlay final : public QWidget {
    std::vector<cse::v17render::SnailMarker> markers_;
    QSize sourceSize_;
public:
    explicit SnailOverlay(QWidget* owner):QWidget(owner,Qt::Tool|Qt::FramelessWindowHint|Qt::WindowDoesNotAcceptFocus|Qt::WindowTransparentForInput){
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
    }
    void setMarkers(const std::vector<cse::v17render::SnailMarker>& markers,QSize source){
        markers_=markers;sourceSize_=source;update();
    }
protected:
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(),Qt::transparent);p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        if(sourceSize_.width()>0&&sourceSize_.height()>0)
            cse::v17render::snail::paintMarkers(p,size(),markers_,float(width())/sourceSize_.width(),float(height())/sourceSize_.height());
    }
};
bool readCupolaArticulation(const cse::v17::scene_object::Scene& scene,
                            std::array<float,2>& travel,
                            std::array<QString,3>& legacyLeafIds,
                            QString& error){
    using namespace cse::v17::scene_object;
    travel={};
    legacyLeafIds={};

    const Asset* cupolaAsset=nullptr;
    for(const auto& entry:scene.assets){
        const Asset& asset=entry.second;
        const bool semanticCupola=std::find(asset.semantic.begin(),asset.semantic.end(),
                                             "pool-cupola")!=asset.semantic.end();
        const bool hasArticulation=std::any_of(asset.extensions.begin(),asset.extensions.end(),
            [](const Extension& extension){
                return extension.id=="warp.articulation"&&extension.version=="1.0";
            });
        if(!semanticCupola||!hasArticulation)continue;
        if(cupolaAsset){
            error=QStringLiteral("plusieurs assets de coupole portent une articulation");
            return false;
        }
        cupolaAsset=&asset;
    }
    if(!cupolaAsset){
        error=QStringLiteral("asset de coupole avec extension warp.articulation/1.0 absent");
        return false;
    }

    const Instance* cupolaInstance=nullptr;
    for(const auto& entry:scene.instances){
        if(entry.second.asset!=cupolaAsset->id)continue;
        if(cupolaInstance){
            error=QStringLiteral("plusieurs instances utilisent l’asset de coupole articulé");
            return false;
        }
        cupolaInstance=&entry.second;
    }
    if(!cupolaInstance){
        error=QStringLiteral("instance de l’asset de coupole absente");
        return false;
    }

    const auto extensionIt=std::find_if(cupolaAsset->extensions.begin(),
        cupolaAsset->extensions.end(),[](const Extension& extension){
            return extension.id=="warp.articulation"&&extension.version=="1.0";
        });
    QJsonParseError parseError;
    const QJsonDocument document=QJsonDocument::fromJson(
        QByteArray::fromStdString(extensionIt->dataJson),&parseError);
    if(parseError.error!=QJsonParseError::NoError||!document.isObject()){
        error=QStringLiteral("données warp.articulation invalides");
        return false;
    }
    const QJsonValue jointsValue=document.object().value(QStringLiteral("joints"));
    if(!jointsValue.isArray()){
        error=QStringLiteral("warp.articulation.joints doit être un tableau");
        return false;
    }

    std::vector<LegacySourceBinding> bindings;
    if(!legacySourceBindings(scene,bindings,error))return false;
    const auto findSourceId=[&](const std::string& partId,QString& sourceId)->bool{
        const LegacySourceBinding* match=nullptr;
        for(const auto& binding:bindings){
            if(binding.objectId!=cupolaInstance->id||binding.partId!=partId)continue;
            if(match){
                error=QStringLiteral("plusieurs instances source correspondent à %1").arg(
                    QString::fromStdString(partId));
                return false;
            }
            match=&binding;
        }
        if(!match){
            error=QStringLiteral("aucune instance source ne correspond à la pièce %1").arg(
                QString::fromStdString(partId));
            return false;
        }
        sourceId=QString::fromStdString(match->sourceInstanceId);
        return true;
    };

    size_t fixedCount=0,sliderCount=0;
    std::vector<std::string> seenParts;
    for(const QJsonValue& value:jointsValue.toArray()){
        if(!value.isObject()){
            error=QStringLiteral("entrée d’articulation non objet");
            return false;
        }
        const QJsonObject joint=value.toObject();
        const QString partId=joint.value(QStringLiteral("partId")).toString();
        const QString type=joint.value(QStringLiteral("type")).toString();
        const std::string partKey=partId.toStdString();
        if(partId.isEmpty()||std::find(seenParts.begin(),seenParts.end(),partKey)!=seenParts.end()){
            error=QStringLiteral("partId d’articulation vide ou dupliqué");
            return false;
        }
        seenParts.push_back(partKey);
        const auto part=std::find_if(cupolaAsset->parts.begin(),cupolaAsset->parts.end(),
            [&](const Part& candidate){return candidate.id==partKey;});
        if(part==cupolaAsset->parts.end()){
            error=QStringLiteral("pièce articulée absente de l’asset : %1").arg(partId);
            return false;
        }
        if(type==QStringLiteral("fixed")){
            if(++fixedCount>1){
                error=QStringLiteral("plusieurs vantaux fixes sont déclarés dans la coupole");
                return false;
            }
            if(!findSourceId(partKey,legacyLeafIds[0]))return false;
            continue;
        }
        if(type!=QStringLiteral("prismatic")||sliderCount>=2){
            error=QStringLiteral("type d’articulation de verrière non pris en charge : %1").arg(type);
            return false;
        }
        const QJsonArray axis=joint.value(QStringLiteral("axisLocal")).toArray();
        const QJsonArray limits=joint.value(QStringLiteral("limitsMeters")).toArray();
        if(joint.value(QStringLiteral("axisBasis")).toString()!=QStringLiteral("cupola-assembly")||
           axis.size()!=3||limits.size()!=2||
           !axis[0].isDouble()||!axis[1].isDouble()||!axis[2].isDouble()||
           !limits[0].isDouble()||!limits[1].isDouble()||
           std::abs(axis[0].toDouble())>1.e-6||std::abs(axis[1].toDouble())>1.e-6||
           std::abs(axis[2].toDouble()-1.0)>1.e-6){
            error=QStringLiteral("axe ou limites invalides pour %1").arg(partId);
            return false;
        }
        const double minimum=limits[0].toDouble();
        const double maximum=limits[1].toDouble();
        if(!std::isfinite(minimum)||!std::isfinite(maximum)||minimum>=-.05||
           maximum<minimum||std::abs(maximum)>.001){
            error=QStringLiteral("course ouverte invalide pour %1").arg(partId);
            return false;
        }
        if(joint.value(QStringLiteral("strokeMeters")).isDouble()&&
           std::abs(joint.value(QStringLiteral("strokeMeters")).toDouble()+minimum)>.001){
            error=QStringLiteral("course et butée incohérentes pour %1").arg(partId);
            return false;
        }
        const QJsonValue stopsValue=joint.value(QStringLiteral("endStops"));
        if(!stopsValue.isArray()||stopsValue.toArray().size()<2){
            error=QStringLiteral("butées ouverte et fermée absentes pour %1").arg(partId);
            return false;
        }
        bool closedStop=false,openStop=false;
        for(const QJsonValue& stopValue:stopsValue.toArray()){
            if(!stopValue.isObject())continue;
            const QJsonObject stop=stopValue.toObject();
            const QString stopId=stop.value(QStringLiteral("id")).toString();
            const QJsonValue position=stop.value(QStringLiteral("positionMeters"));
            if(!position.isDouble()||stop.value(QStringLiteral("event")).toString().isEmpty()||
               stop.value(QStringLiteral("action")).toString()!=
                   QStringLiteral("emit-event-and-cut-motor")){
                error=QStringLiteral("signal de butée invalide pour %1").arg(partId);
                return false;
            }
            if(stopId==QStringLiteral("fully-closed")&&std::abs(position.toDouble())<=.001)
                closedStop=true;
            if(stopId==QStringLiteral("fully-open")&&
               std::abs(position.toDouble()-minimum)<=.001)
                openStop=true;
        }
        if(!closedStop||!openStop){
            error=QStringLiteral("positions de butée incohérentes pour %1").arg(partId);
            return false;
        }
        if(!findSourceId(partKey,legacyLeafIds[sliderCount+1]))return false;
        travel[sliderCount]=float(minimum);
        ++sliderCount;
    }
    if(fixedCount!=1||sliderCount!=2){
        error=QStringLiteral("la coupole doit déclarer un vantail fixe et deux vantaux coulissants");
        return false;
    }
    if(legacyLeafIds[0].isEmpty()||legacyLeafIds[1].isEmpty()||legacyLeafIds[2].isEmpty()||
       legacyLeafIds[0]==legacyLeafIds[1]||legacyLeafIds[0]==legacyLeafIds[2]||
       legacyLeafIds[1]==legacyLeafIds[2]){
        error=QStringLiteral("les trois identifiants source de la verrière doivent être distincts");
        return false;
    }
    return true;
}
struct SceneLoadOutcome {
    QString path;
    QString error;
    std::shared_ptr<const v16::SceneDatabase> database;
    std::shared_ptr<v16::Runtime> runtime;
    std::shared_ptr<const cse::v17::scene_object::Scene> objectScene;
    std::array<float,2> cupolaTravel{};
    std::array<QString,3> cupolaSourceIds{};
    bool cupolaTravelValid=false;
    bool objectSceneDescriptorPresent=false;
    QString objectSceneError;
    uint64_t generation=0;
    qint64 parseMs=0, runtimeMs=0, opticalMs=0;
};
class ImageView final : public QWidget {
public:
    explicit ImageView(QWidget* owner=nullptr):QWidget(owner){}
    void setNativePresentation(bool enabled){
        if(nativePresentation_==enabled)return;
        nativePresentation_=enabled;
        if(enabled)paintPending_=false;
        setAttribute(Qt::WA_OpaquePaintEvent,enabled);
        setAttribute(Qt::WA_NoSystemBackground,enabled);
        if(!enabled)update();
    }
    bool nativePresentation()const{return nativePresentation_;}
    void setImage(QImage im){image_=std::move(im);paintPending_=!image_.isNull();scheduleQtPaint();}
    void enableSkyCompositing(bool enabled){
        skyCompositing_=enabled;
        if(!enabled)skyImage_=QImage{};
        else skyDirty_=true;
        scheduleQtPaint();
    }
    bool hasSkyFrame()const{return !skyImage_.isNull()&&!skyDirty_;}
    void invalidateSky(){skyDirty_=true;}
    void drawSky(const m3d::Camera& camera,float hour,double seconds,
                 bool cloudsEnabled,bool fastWeather,const cse::weather::SolarPolicy& policy){
        if(!skyCompositing_)return;
        skyComposer_.render(skyImage_,camera,hour,seconds,cloudsEnabled,fastWeather,policy);
        skyDirty_=false;
        scheduleQtPaint();
    }
    void onPresented(std::function<void()> callback){presented_=std::move(callback);}
    void setPlaceholder(const QString& message){placeholder_=message;scheduleQtPaint();}
    void setRendererStamp(QString displayed,QString requested){
        if(displayedRenderer_==displayed&&requestedRenderer_==requested)return;
        displayedRenderer_=std::move(displayed);requestedRenderer_=std::move(requested);scheduleQtPaint();
    }
    void setHudVisible(bool visible){
        if(hudVisible_==visible)return;
        hudVisible_=visible;
        scheduleQtPaint();
    }
    void setCameraHud(QStringList lines,bool enabled){
        if(hudLines_==lines&&hudEnabled_==enabled)return;
        hudLines_=std::move(lines);hudEnabled_=enabled;scheduleQtPaint();
    }
    void setScopeOverlay(float level){
        level=std::clamp(level,0.f,1.f);
        if(std::abs(scopeLevel_-level)<.002f)return;
        scopeLevel_=level;
        scheduleQtPaint();
    }
    void setFpsOverlay(double fps,bool visible){
        const QString next=visible&&fps>0.0
            ?QStringLiteral("%1 FPS").arg(fps,0,'f',1)
            :QStringLiteral("FPS —");
        if(fpsVisible_==visible&&fpsText_==next)return;
        fpsVisible_=visible;
        fpsText_=next;
        scheduleQtPaint();
    }
    static void drawCameraHud(QPainter& painter,const QRect& bounds,const QStringList& lines,
                              int rightInset=0){
        if(lines.isEmpty()||bounds.width()<240||bounds.height()<110)return;
        painter.save();
        QFont font=painter.font();font.setFamily(QStringLiteral("Consolas"));font.setPointSize(9);
        painter.setFont(font);
        const QFontMetrics fm(font);
        const int pad=10;
        const QRect panel(bounds.left()+8,bounds.top()+8,
                          std::max(120,bounds.width()-16-std::max(0,rightInset)),
                          fm.height()+pad*2);
        painter.setPen(Qt::NoPen);painter.setBrush(QColor(10,18,27,208));
        painter.drawRoundedRect(panel,6,6);
        painter.setPen(QColor(226,239,247));
        painter.drawText(panel.adjusted(pad,0,-pad,0),Qt::AlignVCenter|Qt::AlignLeft,
            fm.elidedText(lines.join(QStringLiteral("   |   ")),Qt::ElideRight,
                          panel.width()-pad*2));
        painter.restore();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        // In direct mode this top-level HWND belongs to DXGI or Vulkan WSI.
        // Qt must not repaint over a swapchain present.
        if(nativePresentation_)return;
        QPainter p(this);
        p.fillRect(rect(),QColor(22,26,31));
        if(image_.isNull()) {
            p.setPen(QColor(180,191,204));
            p.drawText(rect().adjusted(30,20,-30,-20),Qt::AlignCenter|Qt::TextWordWrap,
                       placeholder_.isEmpty()?QStringLiteral("Ouvrir une scène V16 dans le menu Fichier")
                                             :placeholder_);
            if(hudVisible_)drawRendererStamp(p,rect());
            return;
        }
        QSize s=image_.size();
        s.scale(size(),Qt::KeepAspectRatio);
        QRect dst(QPoint((width()-s.width())/2,(height()-s.height())/2),s);
        p.setRenderHint(QPainter::SmoothPixmapTransform,false);
        if(skyCompositing_ && !skyImage_.isNull()) {
            // The 512x288 independent weather layer is updated at 30Hz.
            // The DX11 architectural foreground stays at its last good frame.
            p.setRenderHint(QPainter::SmoothPixmapTransform,true);
            p.drawImage(dst,skyImage_);
            p.setRenderHint(QPainter::SmoothPixmapTransform,false);
        }
        p.drawImage(dst,image_);
        if(hudVisible_)drawRendererStamp(p,dst);
        // Scoped reticle is only a 2D Qt overlay, with no effect on physical
        // position, collision rays or the raster/CPU renderer.
        if(hudVisible_&&scopeLevel_>.005f){
            p.save();
            p.setRenderHint(QPainter::Antialiasing,true);
            const QPointF center=dst.center();
            const qreal radius=qreal(std::min(dst.width(),dst.height()))*.405;
            QPainterPath outside;
            outside.setFillRule(Qt::OddEvenFill);
            outside.addRect(dst);
            outside.addEllipse(center,radius,radius);
            p.fillPath(outside,QColor(0,0,0,int(135.f*scopeLevel_)));
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(228,236,231,int(195.f*scopeLevel_)),1.25));
            p.drawEllipse(center,radius,radius);
            const qreal line=qreal(std::max(12,int(radius*.14)));
            const qreal gap=5.;
            p.setPen(QPen(QColor(16,24,22,int(245.f*scopeLevel_)),1.8));
            p.drawLine(QPointF(center.x()-line,center.y()),QPointF(center.x()-gap,center.y()));
            p.drawLine(QPointF(center.x()+gap,center.y()),QPointF(center.x()+line,center.y()));
            p.drawLine(QPointF(center.x(),center.y()-line),QPointF(center.x(),center.y()-gap));
            p.drawLine(QPointF(center.x(),center.y()+gap),QPointF(center.x(),center.y()+line));
            p.setBrush(QColor(230,238,235,int(190.f*scopeLevel_)));
            p.setPen(Qt::NoPen);
            p.drawEllipse(center,1.75,1.75);
            p.restore();
        }
        if(hudVisible_&&hudEnabled_)drawCameraHud(p,dst,hudLines_,fpsVisible_?105:0);
        if(hudVisible_&&fpsVisible_){
            // Count completed presentations, not a theoretical GPU FPS claim.
            p.save();
            QFont f=p.font();f.setFamily(QStringLiteral("Consolas"));f.setPointSize(10);
            f.setBold(true);p.setFont(f);
            const int width=std::max(87,p.fontMetrics().horizontalAdvance(fpsText_)+18);
            const QRect badge(dst.right()-width-10,dst.top()+10,width,28);
            p.setPen(Qt::NoPen);p.setBrush(QColor(9,15,22,213));
            p.drawRoundedRect(badge,6,6);
            p.setPen(QColor(178,238,222));
            p.drawText(badge,Qt::AlignCenter,fpsText_);
            p.restore();
        }
        if(paintPending_){
            paintPending_=false;
            if(presented_)presented_();
        }
    }
private:
    // In native WSI mode Qt does not own the pixels in this HWND. Camera HUD,
    // FPS and renderer-stamp changes must not schedule a Qt repaint that can
    // clear the just-presented Vulkan swapchain image to the widget background.
    void scheduleQtPaint(){if(!nativePresentation_)update();}
    QImage image_;
    QImage skyImage_;
    cse::weather::SkyCompositor skyComposer_;
    bool skyCompositing_=false,skyDirty_=true;
    bool paintPending_=false;
    bool nativePresentation_=false;
    std::function<void()> presented_;
    QString placeholder_;
    QStringList hudLines_;
    bool hudEnabled_=true;
    bool hudVisible_=true;
    float scopeLevel_=0.f;
    bool fpsVisible_=false;
    QString fpsText_;
    QString displayedRenderer_;
    QString requestedRenderer_;
    void drawRendererStamp(QPainter& p,const QRect& bounds){
        if(bounds.width()<240||bounds.height()<80)return;
        QStringList lines;
        lines<<QStringLiteral("Affiché : %1").arg(displayedRenderer_.isEmpty()
            ?QStringLiteral("aucun rendu pour l’instant"):displayedRenderer_);
        if(!requestedRenderer_.isEmpty())
            lines<<QStringLiteral("Demandé : %1").arg(requestedRenderer_);
        p.save();
        QFont f=p.font();f.setFamily(QStringLiteral("Consolas"));f.setPointSize(9);f.setBold(true);p.setFont(f);
        const QFontMetrics fm(f);int longest=0;
        for(const auto& line:lines)longest=std::max(longest,fm.horizontalAdvance(line));
        const int pad=5,lh=fm.height()+2;
        const int panelWidth=std::min(bounds.width()-24,longest+pad*2);
        const int panelHeight=lh*lines.size()+pad*2;
        const QRect panel(bounds.left()+12,bounds.bottom()-panelHeight-12,panelWidth,panelHeight);
        p.setPen(Qt::NoPen);p.setBrush(QColor(9,15,22,220));p.drawRoundedRect(panel,6,6);
        for(int i=0;i<lines.size();++i){
            p.setPen(i==0?QColor(143,232,255):QColor(255,218,132));
            p.drawText(panel.left()+pad,panel.top()+pad+fm.ascent()+i*lh,
                       fm.elidedText(lines[i],Qt::ElideRight,panel.width()-pad*2));
        }
        p.restore();
    }
};
class V17Window final : public QMainWindow {
public:
    explicit V17Window(QString scenePath,int textureResolution=2048,QString fallbackPath={},QString profileRoot={},QString emergencyScenePath={})
        :textureResolution_(textureResolution),profileRoot_(std::move(profileRoot)),commonScenePath_(fallbackPath),emergencyScenePath_(std::move(emergencyScenePath)){
        cse::runtime_log::installQtMessageCapture();
        cse::runtime_log::write(QStringLiteral("Système"),cse::runtime_log::Level::Essential,
                                QStringLiteral("Démarrage de WARP V%1.").arg(CSE_WARP_PRODUCT_VERSION));
        applicationStartupClock_.start();
        setWindowTitle(QStringLiteral("CSE WARP Beta X — V%1 Exploration")
            .arg(CSE_WARP_PRODUCT_VERSION));
        resize(440,760);
        setMinimumSize(360,480);
        // Every backend gets its own independent top-level HWND. Direct DX11
        // and Vulkan present into their own ImageView HWND; CPU/compute/QImage
        // modes paint into the matching window through the same view class.
        // None of the render targets is embedded in the controls window.
        for(int i=0;i<int(backendWindows_.size());++i){
            // No owner window: Windows must allow the controls and each
            // backend output to be raised independently.
            auto* view=new ImageView;
            view->setWindowFlag(Qt::Window,true);
            view->setAttribute(Qt::WA_NativeWindow);
            view->setFocusPolicy(Qt::StrongFocus);
            view->setMouseTracking(true);
            view->resize(1000,680);
            view->move(pos()+QPoint(36,70));
            view->setWindowTitle(QStringLiteral("CSE WARP — rendu dédié — backend %1")
                .arg(i+1));
            view->installEventFilter(this);
            view->onPresented([this,view]{if(view==canvas_&&!view->nativePresentation())recordImagePresented();});
            backendWindows_[size_t(i)]=view;
        }
        canvas_=backendWindows_[4];
        nativeRendererOverlay_=new QLabel(this,
            Qt::Tool|Qt::FramelessWindowHint|Qt::WindowDoesNotAcceptFocus);
        nativeRendererOverlay_->setObjectName(QStringLiteral("v17NativeRendererStamp"));
        nativeRendererOverlay_->setGeometry(12,12,470,34);
        nativeRendererOverlay_->setWordWrap(false);
        nativeRendererOverlay_->setAttribute(Qt::WA_TransparentForMouseEvents);
        nativeRendererOverlay_->setStyleSheet(QStringLiteral(
            "QLabel { color: #dff7ff; background: rgba(9,15,22,220); "
            "border-radius: 6px; padding: 7px; font: bold 9pt \"Consolas\"; }"));
        nativeRendererOverlay_->raise();
        // Controls are a compact side band; all pixels are presented in a separate window.
        auto* controlsPlaceholder=new QWidget(this);
        controlsPlaceholder->setFixedWidth(0);
        controlsPlaceholder->setMinimumHeight(0);
        setCentralWidget(controlsPlaceholder);
        frameTimer_.setInterval(16);
        connect(&frameTimer_, &QTimer::timeout, this, [this]{ frameTick(); });
        physicsTimer_.setInterval(16);
        connect(&physicsTimer_,&QTimer::timeout,this,[this]{advanceVerrierePhysics();});
        connect(&physicsGeometryWatcher_,&QFutureWatcher<bool>::finished,this,[this]{
            bool ok=false;
            try { ok=physicsGeometryWatcher_.result(); } catch(...) { ok=false; }
            if(physicsGeometryGeneration_==physicsGeneration_){
                if(ok){
                    const qint64 geometryLatencyMs=physicsClock_.isValid()
                        ?physicsClock_.elapsed()-physicsGeometryLastSubmitMs_:-1;
                    cse::runtime_log::write(QStringLiteral("Physique"),cse::runtime_log::Level::Detailed,
                        QStringLiteral("Géométrie des vantaux publiée : %1 m / %2 m, latence refit + file %3 ms.")
                            .arg(physicsGeometryPendingOffsets_[0],0,'f',3)
                            .arg(physicsGeometryPendingOffsets_[1],0,'f',3)
                            .arg(geometryLatencyMs));
                    physicsAppliedOffsets_=physicsGeometryPendingOffsets_;
                    if(runtime_)runtime_->renderScene.markGpuGeometryChanged();
                }else{
                    cse::runtime_log::write(QStringLiteral("Physique"),cse::runtime_log::Level::Essential,
                        QStringLiteral("Échec de mise à jour asynchrone de la géométrie de verrière."));
                    physicsTimer_.stop();
                    statusBar()->showMessage(QStringLiteral("Erreur lors de la mise à jour asynchrone de la verrière."),7000);
                }
                updatePhysicsPanel();
            }
            if(closingRequested_){
                QTimer::singleShot(0,this,[this]{close();});
                return;
            }
            if(runtime_&&!sceneLoading_)requestRender();
        });
        // The D3D11 preview owns a thread_local device and texture cache.
        // A single persistent QtConcurrent worker keeps GPU resources on
        // the SAME thread across all subsequent renders and camera changes.
        // Using Qt's global pool can build a new device for every worker.
        renderPool_.setMaxThreadCount(1);
        renderPool_.setExpiryTimeout(-1);
        createUi();
        cse::runtime_log::write(QStringLiteral("Backend"),cse::runtime_log::Level::Essential,
            QStringLiteral("Backend initial : %1, profil LT%2, Z Escargot %3.")
                .arg(backendBox_->currentText()).arg(selectedLtProfile())
                .arg(escargotSelected()?QStringLiteral("activé"):QStringLiteral("désactivé")));
        cse::runtime_log::write(QStringLiteral("Fonctionnalités"),cse::runtime_log::Level::Essential,
            QStringLiteral("État initial : physique %1, éclairage extérieur automatique %2, cycle jour/nuit %3.")
                .arg(physicsSimulationEnabled_?QStringLiteral("activé"):QStringLiteral("suspendu"))
                .arg(exteriorLightsBox_&&exteriorLightsBox_->isChecked()?QStringLiteral("activé"):QStringLiteral("désactivé"))
                .arg(dayNightCycleBox_&&dayNightCycleBox_->isChecked()?QStringLiteral("activé"):QStringLiteral("désactivé")));
        sceneScripts_.setActionSink([this](const cse::wos::Action& action){
            cse::runtime_log::write(QStringLiteral("Scripts"),cse::runtime_log::Level::Deep,
                QStringLiteral("Action de scène reçue : %1.").arg(QString::fromStdString(action.name)));
            QMetaObject::invokeMethod(this,[this,action]{
                if(action.name=="verriere.toggle")toggleVerriere();
                else if(action.name=="scene.environment.tick")advanceSceneEnvironmentFromScript();
                else if(action.name=="scene.audio.tick")updateSceneAudioFromScript(action.snapshot);
            },Qt::QueuedConnection);
        });
        updateRendererStamp();
        // The combo box selected DirectX BEFORE its currentIndexChanged signal
        // was connected. Select its dedicated output window now, before show() and
        // before asynchronous scene loading requests the first image.
        // Existing GUI smokes require the reference QImage path on CI's
        // offscreen Qt platform; the native-UI policy smoke is excluded.
        const QStringList args=QCoreApplication::arguments();
        if(args.contains(QStringLiteral("--smoke-scene-switch")) ||
           args.contains(QStringLiteral("--smoke-repeat-raster")) ||
           args.contains(QStringLiteral("--smoke-walking-collisions")) ||
           args.contains(QStringLiteral("--smoke-scope-mouse")) ||
           args.contains(QStringLiteral("--smoke-immersive-mouse"))){
            const QSignalBlocker blocked(directDisplayBox_);
            directDisplayBox_->setChecked(false);
        }
        selectBackendOutputWindow();
        QTimer::singleShot(0,this,[this]{
            if(qEnvironmentVariableIsSet("CSE_WARP_LT2_BENCH_OUTPUT") ||
               QCoreApplication::arguments().join(' ').contains(QStringLiteral("--smoke-")))return;
            arrangeDefaultWindows();
        });
        // A stationary camera must always display the native full-resolution
        // raster, regardless of the experimental launcher environment.
        peripheralExperimentEnabled_=
            qEnvironmentVariable("M3D_V17_PERIPHERAL_MULTIREZ")==QStringLiteral("1");
        setRasterPeripheralMultiresOverride(0);
        pacingClock_.start();
        skyMotionClock_.start();
        audioTimer_.setInterval(50); // Snapshot bridge for the independent WOS scene thread.
        connect(&audioTimer_,&QTimer::timeout,this,[this]{
            if(sceneScripts_.loaded()&&sceneScripts_.enabled()&&runtime_){
                const auto pose=activeCameraPose();
                sceneScripts_.setSnapshot({QVector3D(pose.eye.x,pose.eye.y,pose.eye.z),
                                           runtime_->daylightHour});
                return;
            }
            if(!radioPlaying_ || !runtime_)return;
#if defined(__linux__) || defined(__APPLE__)
            if(!radioStreamPending_&&!radioUsingStream_&&!radioAudio_.playing()){
                stopRadio();
                if(radioStatusLabel_)radioStatusLabel_->setText(
                    QStringLiteral("Radio locale : sortie audio interrompue."));
                return;
            }
#endif
            const auto pose=activeCameraPose();
            const float eye[3]{pose.eye.x,pose.eye.y,pose.eye.z};
            const float target[3]{pose.target.x,pose.target.y,pose.target.z};
            bool insideGeode=false;
        const QVector3D listener(eye[0],eye[1],eye[2]);
            if(sceneAudioGeodesValid_)
                for(const auto& center:sceneAudioGeodeCenters_)
                    insideGeode=insideGeode||(listener-center).length()<5.15f;
            const bool insideBuilding=sceneAudioBuildingValid_&&
                listener.x()>sceneAudioBuildingMin_.x()&&listener.x()<sceneAudioBuildingMax_.x()&&
                listener.y()>sceneAudioBuildingMin_.y()&&listener.y()<sceneAudioBuildingMax_.y()&&
                listener.z()>sceneAudioBuildingMin_.z()&&listener.z()<sceneAudioBuildingMax_.z();
            radioAudio_.setSceneAcoustics(insideGeode?.42f:(insideBuilding?.68f:1.f),
                                          insideGeode?.78f:(insideBuilding?.16f:0.f));
            radioAudio_.update(eye,target);
        });
        audioTimer_.start();
        // A permanent status-bar widget outlives temporary render/progress
        // messages. QStatusBar::showMessage(..., 15000) used to erase the
        // completed render time after 15 seconds.
        nativeHudLabel_=new QLabel(QStringLiteral("CAM —"),this);
        nativeHudLabel_->setMinimumWidth(215);
        nativeHudLabel_->hide(); // Camera details belong in the render-window HUD.
        nativeFpsLabel_=new QLabel(QStringLiteral("FPS —"),this);
        nativeFpsLabel_->hide(); // Avoid duplicating the render-window FPS badge.
        renderTimeLabel_=new QLabel(QStringLiteral("Dernier rendu : —"),this);
        renderTimeLabel_->setObjectName(QStringLiteral("v16LastRenderTime"));
        statusBar()->addPermanentWidget(renderTimeLabel_);
        explorationSpeedLabel_=new QLabel(this);
        explorationSpeedLabel_->setObjectName(QStringLiteral("v17ExplorationSpeed"));
        statusBar()->addPermanentWidget(explorationSpeedLabel_);
        explorationSpeedLabel_->hide();
        sceneLoadLabel_=new QLabel(this);
        sceneLoadLabel_->setText(QStringLiteral("Chargement de la scène…"));
        sceneLoadProgress_=new QProgressBar(this);
        sceneLoadProgress_->setRange(0,100);
        sceneLoadProgress_->setValue(0);
        sceneLoadProgress_->setMaximumWidth(255);
        sceneLoadProgress_->setTextVisible(true);
        statusBar()->addPermanentWidget(sceneLoadLabel_,1);
        statusBar()->addPermanentWidget(sceneLoadProgress_);
        startupProgressTimer_.setInterval(250);
        connect(&startupProgressTimer_,&QTimer::timeout,this,[this]{refreshStartupProgress();});
        sceneLoadLabel_->hide();
        sceneLoadProgress_->hide();
        connect(&loadWatcher_,&QFutureWatcher<SceneLoadOutcome>::finished,this,
                [this]{
                    if(closingRequested_){
                        if(!loadWatcher_.isRunning())QTimer::singleShot(0,this,[this]{close();});
                        return;
                    }
                    finishSceneLoad();
                });
        renderWaitNotice_.setSingleShot(true);
        connect(&renderWaitNotice_,&QTimer::timeout,this,[this]{
            if(renderSerial_->load()==renderWaitToken_ && watcher_.isRunning() && !closingRequested_)
                statusBar()->showMessage(QStringLiteral(
                    "%1 : calcul toujours en cours (plus de 30 s). Aucune erreur confirmée.").arg(renderWaitBackend_));
        });
        connect(&watcher_,&QFutureWatcher<Result>::finished,this,[this]{
            // A stale finished notification can arrive after setFuture()
            // already started another render. result() would block the GUI
            // waiting for that new render: never call it while still running.
            if(watcher_.isRunning())return;
            renderWaitNotice_.stop();
            if(closingRequested_){
                QTimer::singleShot(0,this,[this]{close();});
                return;
            }
            const auto outcome=watcher_.result();
            if(!lt2BenchOutput_.isEmpty()&&lt2BenchPhase_>=0&&lt2BenchPhase_<lt2BenchPhaseLimit()&&lt2BenchClock_.isValid()){
                if(!outcome.error.isEmpty()||!outcome.directPresented||outcome.telemetryStats.readbackBufferCount!=0||
                   !outcome.telemetryStats.lumaTrace2Enabled||outcome.featureFallback||
                   outcome.lt2PrepEnabled!=(!qEnvironmentVariableIsSet("CSE_WARP_LT2_ASYNC_PREPARE")||qEnvironmentVariableIntValue("CSE_WARP_LT2_ASYNC_PREPARE")==1)){
                    lt2BenchError_=QStringLiteral("Native LT2 render or A/B setting invalid: ")+outcome.error;
                }else if(lt2BenchClock_.elapsed()<lt2BenchDurationMs()){
                    const qint64 now=lt2BenchClock_.elapsed();
                    if(lt25Short026()&&lt2BenchPhase_==2&&lt2BenchLastFrameMs_<lt2BenchStaticMs()&&now>=lt2BenchStaticMs()){
                        std::fprintf(stderr,"ZFLOW_R028_CAPTURE_MOTION_PHASE2 elapsed=%lld\n",static_cast<long long>(now));std::fflush(stderr);
                    }
                    cse::telemetry::SnapshotContext ctx;
                    const auto quality=m3d::rasterQualitySettings();
                    ctx.msaa=int(quality.msaaSamples);ctx.anisotropy=int(quality.anisotropy);
                    ctx.ramPercent=systemMemoryLoadPercent();
                    auto row=cse::telemetry::frameSnapshot(outcome,sceneRevision_,ctx);
                    row.insert("phase",lt2BenchPhase_);row.insert("elapsed_ms",double(now));
                    row.insert("warmup",now<lt2BenchWarmupMs());
                    if(lt25BenchMode())row.insert("lt25_segment",now<lt2BenchStaticMs()?QStringLiteral("static"):QStringLiteral("motion"));
                    row.insert("phase_first_frame_ms",lt2BenchLastFrameMs_<0?double(now):0.0);
                    row.insert("interval_ms",lt2BenchLastFrameMs_<0?0.0:double(now-lt2BenchLastFrameMs_));
                    row.insert("render_ms",outcome.milliseconds);
                    lt2BenchRows_.append(row);lt2BenchLastFrameMs_=now;if(now>=lt2BenchWarmupMs())++lt2BenchFramesInPhase_;
                }
            }
            collectTelemetry(outcome);
            if(sceneLoading_)return;
            // A previous scene may finish after the user has opened a new one.
            // Never show its image or overwrite the current status bar.
            if(outcome.generation!=renderSerial_->load()){
                ++pacingRejected_;
                if(pending_){pending_=false;requestRender();}
                return;
            }
            const auto renderLevel=outcome.error.isEmpty()&&!outcome.featureFallback
                ?cse::runtime_log::Level::Detailed:cse::runtime_log::Level::Essential;
            if(cse::runtime_log::enabled(renderLevel))
                cse::runtime_log::write(QStringLiteral("Rendu"),renderLevel,
                QStringLiteral("Requête #%1 terminée : %2, %3 ms, %4%5.")
                    .arg(static_cast<qulonglong>(outcome.generation)).arg(outcome.renderer)
                    .arg(outcome.milliseconds,0,'f',1)
                    .arg(outcome.error.isEmpty()
                        ?(outcome.featureFallback?QStringLiteral("succès avec repli"):QStringLiteral("succès"))
                        :QStringLiteral("échec"))
                    .arg(outcome.error.isEmpty()?QString():QStringLiteral(" — ")+outcome.error));
            if(!outcome.nativeFailure.isEmpty())
                cse::runtime_log::write(QStringLiteral("Backend"),cse::runtime_log::Level::Essential,
                    QStringLiteral("Échec de présentation GPU native : %1").arg(outcome.nativeFailure));
            const bool nativePresentationFailed=!outcome.nativeFailure.isEmpty();
            if(nativePresentationFailed){
                // Retain failures even if the user switched backends while
                // the native WSI call was still in flight.
                const int failedBackend=outcome.backendIndex;
                if(failedBackend>=0&&failedBackend<int(nativeDirectFailed_.size())){
                    nativeDirectFailed_[size_t(failedBackend)]=true;
                    nativeDirectFailureReason_[size_t(failedBackend)]=outcome.nativeFailure;
                }
                const QString backend=failedBackend==5?QStringLiteral("Vulkan"):
                    (failedBackend==6?QStringLiteral("LumaTrace"):QStringLiteral("DX11"));
                const QString message=QStringLiteral(
                    "%1 direct a échoué : %2\n%3")
                    .arg(backend,outcome.nativeFailure,outcome.nativeWindowDetails);
                qWarning().noquote()<<message;
                saveNativePresentationDiagnostic(backend,outcome.nativeFailure,
                                                  outcome.nativeWindowDetails);
            }
            if(outcome.backendIndex!=backendBox_->currentIndex()){
                // A queued frame belongs to its original backend HWND. Never
                // paint or report it as if it came from the newly selected one.
                if(pending_){pending_=false;requestRender();}
                return;
            }
            if(!outcome.error.isEmpty()){
                // Keep the selected backend active and show its own failure in
                // its dedicated viewport instead of leaving a misleading blank.
                const int failedBackend=outcome.backendIndex;
                if(failedBackend>=0&&failedBackend<int(backendLastRenderer_.size())){
                    backendLastRenderer_[size_t(failedBackend)]=outcome.renderer;
                    backendLastRequest_[size_t(failedBackend)]=outcome.requestStamp;
                }
                if(canvas_){
                    canvas_->setNativePresentation(false);
                    canvas_->setImage(QImage{});
                    canvas_->setCameraHud({},false);
                    canvas_->enableSkyCompositing(false);
                    canvas_->setPlaceholder(QStringLiteral("%1\n\n%2")
                        .arg(outcome.renderer,outcome.error));
                }
                updateRendererStamp();
                finishStartupProgress(QStringLiteral("render_error"));
            }
            if(outcome.error.isEmpty()&&!outcome.nativeFallback&&
               outcome.directPresented!=nativeDirectSelected()){
                // Direct-display was toggled while this frame was in flight.
                // Keep the frame's original HWND mode until completion, then
                // immediately render again using the newly requested mode.
                pending_=false;
                requestRender();
                return;
            }
            if(nativePresentationFailed){
                // Keep the checked request, but stop retrying the unusable
                // swapchain every camera frame. Toggling off/on retries it.
                selectBackendOutputWindow();
            }
            if(outcome.error.isEmpty()&&(outcome.directPresented||!outcome.image.isNull())){
                if(firstImagePending_){
                    qInfo().noquote()<<"[WARP startup] backend="<<outcome.backendIndex
                        <<"first_render_ms="<<outcome.milliseconds;
                    // The actual presentation callback completes startup timing.
                }
                lastPresentedRenderer_=outcome.renderer;
                zReflectHud_.clear();
                if(outcome.backendIndex==6&&!outcome.renderer.contains(QStringLiteral("Z Escargot G F16"))){
                    zReflectHud_=QStringLiteral("ZR %1 %2/%3").arg(outcome.zReflectEnabled?QStringLiteral("ON"):QStringLiteral("OFF"))
                        .arg(outcome.zReflectActive).arg(outcome.zReflectTotal);
                    const QString log=zReflectHud_+QStringLiteral(" deferred=%1").arg(outcome.zReflectDeferred);
                    if(log!=lastZReflectLog_){
                        qInfo().noquote()<<log<<"selection_us="<<outcome.zReflectSelectUs;
                        lastZReflectLog_=log;
                    }
                    lastPresentedRenderer_=zReflectHud_+QStringLiteral(" | ")+lastPresentedRenderer_;
                }
                if(!lastPresentedRenderer_.contains(QStringLiteral("(swapchain)"))&&
                   !lastPresentedRenderer_.contains(QStringLiteral("(QImage)")))
                    lastPresentedRenderer_+=outcome.directPresented
                        ?QStringLiteral(" — Direct GPU (swapchain)")
                        :QStringLiteral(" — affichage Qt (QImage)");
                backendLastRenderer_[size_t(outcome.backendIndex)]=lastPresentedRenderer_;
                backendLastRequest_[size_t(outcome.backendIndex)]=nativePresentationFailed
                    ?requestedRendererStamp():outcome.requestStamp;
                updateRendererStamp();
            }
            if(snailVision_&&escargotSelected()&&outcome.directPresented&&
               outcome.error.isEmpty()&&!outcome.featureFallback&&outcome.escargotTelemetry.available&&
               !outcome.snailMarkers.empty()&&canvas_){
                if(!nativeSnailOverlay_||nativeSnailOverlay_->parentWidget()!=canvas_){
                    delete nativeSnailOverlay_;
                    nativeSnailOverlay_=new SnailOverlay(canvas_);
                }
                nativeSnailOverlay_->setMarkers(outcome.snailMarkers,QSize(outcome.telemetryWidth,outcome.telemetryHeight));
                positionSnailOverlay();
                if(canvas_->isVisible()&&!canvas_->isMinimized()){
                    if(!nativeSnailOverlay_->isVisible())nativeSnailOverlay_->show();
                    nativeSnailOverlay_->raise();
                    if(nativeRendererOverlay_&&nativeRendererOverlay_->isVisible())nativeRendererOverlay_->raise();
                }
            }else if(nativeSnailOverlay_)nativeSnailOverlay_->hide();
            if(outcome.directPresented){
                // Vulkan submitted a swapchain image directly. No hidden
                // QImage and no per-frame GPU-to-CPU readback.
                lastRenderedPose_=outcome.cameraPose;
                hasRenderedPose_=true;
                lastCompletedRenderMs_=outcome.milliseconds;
                recordImagePresented(); // count submitted/presented frames
            }
            if(!outcome.image.isNull()){
                lastImage_=outcome.image;
                lastRenderedPose_=outcome.cameraPose;
                hasRenderedPose_=true;
                lastCompletedRenderMs_=outcome.milliseconds;
                canvas_->setImage(outcome.image);
                canvas_->enableSkyCompositing(outcome.skyCompositing);
            }
            if(outcome.error.isEmpty()&&
               (outcome.directPresented||!outcome.image.isNull())){
                const QString milliseconds=QString::number(outcome.milliseconds,'f',1);
                const QString seconds=QString::number(outcome.milliseconds/1000.0,'f',1);
                renderTimeLabel_->setText(QStringLiteral("Dernier rendu : %1 ms (%2 s)")
                                              .arg(milliseconds,seconds));
                renderTimeLabel_->setToolTip(
                    QStringLiteral("%1\nTemps de calcul : %2 ms (%3 s). "
                                   "Cette valeur exclut certains traitements de post-production.")
                        .arg(outcome.renderer,milliseconds,seconds));
            }
            // The completion message itself also remains until another action.
            // Errors leave the last successful render time visible.
            const int completedBackend=outcome.backendIndex;
            const bool directFallbackActive=directDisplayBox_&&directDisplayBox_->isChecked()&&
                completedBackend>=0&&completedBackend<int(nativeDirectFailed_.size())&&
                nativeDirectFailed_[size_t(completedBackend)];
            if(nativePresentationFailed||directFallbackActive){
                const QString backend=completedBackend==5?QStringLiteral("Vulkan"):
                    (completedBackend==6?QStringLiteral("LumaTrace"):QStringLiteral("DX11"));
                const QString detail=completedBackend>=0&&
                        completedBackend<int(nativeDirectFailureReason_.size())&&
                        !nativeDirectFailureReason_[size_t(completedBackend)].isEmpty()
                    ?nativeDirectFailureReason_[size_t(completedBackend)]
                    :QStringLiteral("cause native non disponible");
                const QString recovery=outcome.image.isNull()
                    ?QStringLiteral("QImage de secours également indisponible")
                    :QStringLiteral("QImage actif après échec direct");
                statusBar()->showMessage(QStringLiteral(
                    "%1 — %2 : %3. Diagnostic : %4. Décochez puis recochez pour retenter.")
                    .arg(backend,recovery,detail,nativeDiagnosticLogPath()),30000);
            }else statusBar()->showMessage(outcome.error.isEmpty()
                ?QStringLiteral("%1 — %2 ms")
                      .arg(outcome.renderer).arg(outcome.milliseconds,0,'f',1)
                :outcome.error);
            if(exploring_ && outcome.error.isEmpty() &&
               (outcome.directPresented||!outcome.image.isNull())){
                updateExplorationRenderTime();
            } else if(exploring_ && !outcome.error.isEmpty()){
                stopExploration();
            }
            if(physicsTimer_.isActive()&&physicsSimulationEnabled_){
                // Stop LT2 progressive continuation while a moving panel waits
                // for this frame. Apply the latest physics pose before the next
                // render instead of letting stale frames starve the animation.
                pending_=false;
                QTimer::singleShot(0,this,[this]{
                    if(physicsTimer_.isActive()&&physicsSimulationEnabled_)
                        advanceVerrierePhysics();
                });
            }else if(pending_){pending_=false;requestRender();}
            else if(!sceneLoading_ && runtime_ && (exploring_ || (outcome.lumaTrace2Pending && outcome.error.isEmpty() && completedBackend==6)))requestRender();
        });
        // Return from the constructor immediately. The first scene is built
        // on a worker after show(), so Windows always shows the main window.
        canvas_->setPlaceholder(QStringLiteral("CSE WARP V17\nChargement de la scène…"));
        if(!profileRoot_.isEmpty()||!scenePath.isEmpty()||QCoreApplication::arguments().size()==1)
            QTimer::singleShot(0,this,[this,scenePath,fallbackPath]{
                if(!profileRoot_.isEmpty()){resolveBackendScene(backendBox_->currentIndex());return;}
                const bool automatic=QCoreApplication::arguments().size()==1;
                const bool civic=scenePath.endsWith(QStringLiteral("/benchmark-civic/scene.json"),Qt::CaseInsensitive)||
                    scenePath.endsWith(QStringLiteral("\\benchmark-civic\\scene.json"),Qt::CaseInsensitive);
                if(qEnvironmentVariableIsSet("CSE_WARP_LT2_BENCH_OUTPUT")||!automatic||(!scenePath.isEmpty()&&!civic)){if(!scenePath.isEmpty())openScene(scenePath,fallbackPath);return;}
                QFile f(scenePath);QString revision;
                if(f.open(QIODevice::ReadOnly))revision=QJsonDocument::fromJson(f.readAll()).object().value("revision").toString();
                if(!sceneUpdateChecker_)sceneUpdateChecker_=new V17SceneUpdateChecker(this);
                ensureSceneUpdateTimer(); // also retry when startup has no local scene
                sceneUpdateChecker_->checkAtStartup(scenePath,revision,this,
                    [this,scenePath](const QString& updated){
                        setProperty("v17.pendingSceneUpdatePath",updated);openScene(updated,scenePath);
                    },true,[this,scenePath,fallbackPath]{if(!scenePath.isEmpty())openScene(scenePath,fallbackPath);else canvas_->setPlaceholder(QStringLiteral("Aucune scène Reflect installée. Publication indisponible ou différée."));});
            });
    }
    // UI contract smoke: each renderer owns a unique top-level HWND.
    void smokeNativeUi(){
        QTimer::singleShot(0,this,[this]{
#if defined(_WIN32)
            auto* quick=findChild<QComboBox*>(QStringLiteral("v17QuickRenderer"));
            QSet<quintptr> handles;
            bool allWindows=true;
            for(auto* view:backendWindows_){
                if(!view||!view->isWindow())allWindows=false;
                else handles.insert(quintptr(view->winId()));
            }
            const bool dx11Ready=backendBox_ && backendBox_->count()==8 &&
                backendWindows_[4] && backendWindows_[4]->isWindow() &&
                backendBox_->currentIndex()==int(cse::v17render::Backend::D3D11Raster) && directDisplayBox_->isChecked() &&
                backendBox_->itemText(5).contains(QStringLiteral("Vulkan")) &&
                (backendBox_->model()->flags(backendBox_->model()->index(5,0)) &
                    Qt::ItemIsEnabled) &&
                quick && quick->count()==8 &&
                quick->itemText(5).contains(QStringLiteral("Vulkan")) &&
                canvas_==backendWindows_[4] && canvas_->testAttribute(Qt::WA_NativeWindow);
            backendBox_->setCurrentIndex(int(cse::v17render::Backend::Vulkan));
            const bool vulkanVisiblePath=nativeDirectSelected() &&
                directDisplayBox_->isEnabled() &&
                canvas_==backendWindows_[5] && canvas_!=backendWindows_[4] &&
                backendWindows_[5]->isVisible() && !backendWindows_[4]->isVisible();
            backendBox_->setCurrentIndex(int(cse::v17render::Backend::D3D11Raster));
            selectBackendOutputWindow();
            const bool ok=dx11Ready&&vulkanVisiblePath&&allWindows&&handles.size()==8;
            std::fprintf(stderr,"V17 BACKEND WINDOWS: %s, eight unique top-level HWNDs\n",
                ok?"PASS":"FAIL");
            QCoreApplication::exit(ok?0:46);
#else
            QCoreApplication::exit(0);
#endif
        });
    }
    // GUI smoke: first scene must load asynchronously before we request
    // another scene; the replacement must render a new (non-stale) image.
    void smokeSceneSwitch(const QString& secondScene){
        auto* poll=new QTimer(this);
        auto phase=std::make_shared<int>(0);
        poll->setInterval(100);
        connect(poll,&QTimer::timeout,this,[this,secondScene,poll,phase]{
            if(*phase==0){
                if(sceneLoading_ || !runtime_)return;
                *phase=1;
                openScene(secondScene);
                return;
            }
            if(sceneLoading_||!runtime_||watcher_.isRunning()||pending_
               ||lastImage_.isNull())return;
            if(QFileInfo(scenePath_).absoluteFilePath()
                !=QFileInfo(secondScene).absoluteFilePath()){
                std::fprintf(stderr,"V17 SCENE SWITCH: wrong scene loaded\\n");
                QCoreApplication::exit(22);
                return;
            }
            std::fprintf(stderr,"V17 SCENE SWITCH: new scene rendered %dx%d\\n",
                lastImage_.width(),lastImage_.height());
            poll->stop();
            QCoreApplication::exit(0);
        });
        poll->start();
        QTimer::singleShot(120000,this,[]{
            std::fprintf(stderr,"V17 SCENE SWITCH: timed out\\n");
            QCoreApplication::exit(23);
        });
    }
    // Dedicated GPU regression: exercise two independent button-equivalent
    // render requests on the same scene and assert worker/cache affinity.
    // The first render starts normally after asynchronous scene loading.
    void smokeRepeatRaster(){
        backendBox_->setCurrentIndex(int(cse::v17render::Backend::D3D11Raster));
        auto count=std::make_shared<int>(0);
        auto firstThread=std::make_shared<quintptr>(0);
        connect(&watcher_,&QFutureWatcher<Result>::finished,this,
            [this,count,firstThread]{
                if(watcher_.isRunning()||sceneLoading_||!runtime_)return;
                const Result result=watcher_.result();
                if(result.generation!=renderSerial_->load())return;
                if(!result.gpu||result.image.isNull()||!result.error.isEmpty()){
                    std::fprintf(stderr,"V17 REPEAT RASTER: failed render %d: %s\n",
                        *count+1,result.error.toUtf8().constData());
                    QCoreApplication::exit(31);
                    return;
                }
                if(*count==0){
                    *firstThread=result.renderThread;
                    std::fprintf(stderr,
                        "V17 REPEAT RASTER: first GPU frame %.2f ms, worker %llu\n",
                        result.milliseconds,
                        static_cast<unsigned long long>(result.renderThread));
                    ++*count;
                    QTimer::singleShot(0,this,[this]{requestRender();});
                    return;
                }
                if(result.renderThread!=*firstThread){
                    std::fprintf(stderr,"V17 REPEAT RASTER: GPU worker changed!\n");
                    QCoreApplication::exit(32);
                    return;
                }
                std::fprintf(stderr,
                    "V17 REPEAT RASTER: second GPU frame %.2f ms, same worker %llu\n",
                    result.milliseconds,
                    static_cast<unsigned long long>(result.renderThread));
                QCoreApplication::exit(0);
            });
        QTimer::singleShot(120000,this,[]{
            std::fprintf(stderr,"V17 REPEAT RASTER: timed out\n");
            QCoreApplication::exit(33);
        });
    }
    // Regression: recalling an anomaly must not switch the user's walking
    // preference to free flight. Previously that disabling was persisted in
    // QSettings and removed ALL collision checks on subsequent launches.
    void smokeWalkingCollisionPreference(){
        const auto expected=qEnvironmentVariable("CSE_TEST_ESCARGOT_LABEL");
        if(!expected.isEmpty()&&(!escargotBox_||!escargotBox_->text().contains(expected)||
           !escargotBox_->toolTip().contains(expected)||!requestedRendererStamp().contains(expected))){
            QTimer::singleShot(0,this,[]{QCoreApplication::exit(63);});
            return;
        }
        auto* poll=new QTimer(this);
        poll->setInterval(100);
        connect(poll,&QTimer::timeout,this,[this,poll]{
            if(sceneLoading_||!runtime_||!walkingModeBox_)return;
            poll->stop();
            QSettings prefs(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
            const QVariant previous=prefs.value(QStringLiteral("Exploration/WalkingV17_600"));
            walkingModeBox_->setChecked(true);
            prefs.setValue(QStringLiteral("Exploration/WalkingV17_600"),true);
            prefs.sync();
            selectAnomaly(0); // ANO-005 has a precisely measured camera pose.
            const bool okAfterSelect=walkingModeBox_->isChecked()
                &&walkingCollisionSyncPending_
                &&prefs.value(QStringLiteral("Exploration/WalkingV17_600")).toBool();
            returnBeforeAnomaly();
            prefs.sync();
            const bool okAfterReturn=walkingModeBox_->isChecked()
                &&walkingCollisionSyncPending_
                &&prefs.value(QStringLiteral("Exploration/WalkingV17_600")).toBool();
            // Drive the same canvas, keyboard filter and motion step as exploration.
            freeCameraActive_=false;
            toggleExploration();
            frameTimer_.stop();
            const V standingEye=freeCamera_.eye;
            auto key=[this](QEvent::Type type,Qt::Key code){
                QKeyEvent event(type,code,Qt::NoModifier);
                QCoreApplication::sendEvent(canvas_,&event);
            };
            key(QEvent::KeyPress,Qt::Key_Control);
            advanceExplorationFrame(1.f/60.f);
            const bool crouched=walkingState_.crouched && freeCamera_.eye.y<standingEye.y-.5f;
            key(QEvent::KeyRelease,Qt::Key_Control);
            advanceExplorationFrame(1.f/60.f);
            const bool stood=!walkingState_.crouched && std::abs(freeCamera_.eye.y-standingEye.y)<.02f;
            key(QEvent::KeyPress,Qt::Key_Space);
            key(QEvent::KeyRelease,Qt::Key_Space);
            float peak=freeCamera_.eye.y;
            for(int i=0;i<120;++i){
                advanceExplorationFrame(1.f/120.f);
                peak=std::max(peak,freeCamera_.eye.y);
            }
            const bool jumped=peak>standingEye.y+.35f && walkingState_.grounded &&
                std::abs(freeCamera_.eye.y-standingEye.y)<.02f;
            key(QEvent::KeyPress,Qt::Key_Less);
            key(QEvent::KeyRelease,Qt::Key_Less);
            const bool wristOpened=wristPanel_ && wristPanel_->isVisible();
            key(QEvent::KeyPress,Qt::Key_Tab);
            key(QEvent::KeyRelease,Qt::Key_Tab);
            const bool wristClosed=wristPanel_ && !wristPanel_->isVisible();
            stopExploration();
            std::fprintf(stderr,"V17 CONTROLS crouch=%d stand=%d jump_and_land=%d wrist_open=%d wrist_close=%d\n",
                int(crouched),int(stood),int(jumped),int(wristOpened),int(wristClosed));
            // Restore the prior preference after the smoke test.
            {
                QSignalBlocker block(walkingModeBox_);
                walkingModeBox_->setChecked(previous.isValid()?previous.toBool():true);
            }
            if(previous.isValid())prefs.setValue(QStringLiteral("Exploration/WalkingV17_600"),previous);
            else prefs.remove(QStringLiteral("Exploration/WalkingV17_600"));
            prefs.sync();
            if(!okAfterSelect||!okAfterReturn||!crouched||!stood||!jumped||!wristOpened||!wristClosed){
                std::fprintf(stderr,
                    "V17 COLLISION PREFERENCE FAILED: afterSelect=%d afterReturn=%d\\n",
                    int(okAfterSelect),int(okAfterReturn));
                QCoreApplication::exit(38);
                return;
            }
            std::puts("V17 COLLISION PREFERENCE PASS: anomaly pose + return retain walking preference");
            QCoreApplication::exit(0);
        });
        poll->start();
        QTimer::singleShot(120000,this,[]{
            std::fprintf(stderr,"V17 COLLISION PREFERENCE: timeout\\n");
            QCoreApplication::exit(39);
        });
    }
    // GUI integration smoke: actual Qt RMB events on the canvas, FOV narrows
    // while aiming, and release/stop restores the original camera exactly.
    // Does not change walking mode or camera position.
    void smokeScopedAim(){
        auto* poll=new QTimer(this);
        poll->setInterval(100);
        connect(poll,&QTimer::timeout,this,[this,poll]{
            if(sceneLoading_||!runtime_||runtime_->cameras.isEmpty())return;
            poll->stop();
            if(!freeCameraActive_)activateFreeCamera();
            exploring_=true;
            const float originalFov=freeCamera_.fov;
            const V originalEye=freeCamera_.eye;
            QMouseEvent down(QEvent::MouseButtonPress,QPointF(40,40),
                             Qt::RightButton,Qt::RightButton,Qt::NoModifier);
            QCoreApplication::sendEvent(canvas_,&down);
            const bool activated=rightMouseHeld_;
            scopeBlend_=cse::scope::advance(scopeBlend_,rightMouseHeld_,.08f);
            freeCamera_.fov=cse::scope::effectiveFov(scopeBaseFov_,scopeBlend_);
            const bool magnified=freeCamera_.fov<originalFov-1.f;
            QMouseEvent up(QEvent::MouseButtonRelease,QPointF(40,40),
                           Qt::RightButton,Qt::NoButton,Qt::NoModifier);
            QCoreApplication::sendEvent(canvas_,&up);
            const bool released=!rightMouseHeld_;
            stopExploration();
            const bool restored=std::abs(freeCamera_.fov-originalFov)<.0005f;
            const bool unchanged=length(freeCamera_.eye-originalEye)<.0005f;
            if(!(activated&&magnified&&released&&restored&&unchanged)){
                std::fprintf(stderr,
                    "V17 SCOPE MOUSE FAIL: down=%d zoom=%d up=%d fov=%d eye=%d\\n",
                    int(activated),int(magnified),int(released),int(restored),int(unchanged));
                QCoreApplication::exit(44);return;
            }
            std::puts("V17 SCOPE MOUSE PASS: press/release and original FOV, position preserved");
            QCoreApplication::exit(0);
        });
        poll->start();
        QTimer::singleShot(120000,this,[]{
            std::fprintf(stderr,"V17 SCOPE MOUSE TIMEOUT\\n");
            QCoreApplication::exit(45);
        });
    }
    // Real Qt event regression for free-look, true F11 fullscreen and return.
    // Test uses a synthetic motion delta; no physical mouse is required on CI.
    void smokeImmersiveMouse(){
        auto* poll=new QTimer(this);
        poll->setInterval(100);
        connect(poll,&QTimer::timeout,this,[this,poll]{
            if(sceneLoading_||!runtime_||runtime_->cameras.isEmpty())return;
            poll->stop();
            activateFreeCamera();
            exploring_=true;
            mouseCaptured_=true;
            canvas_->setCursor(Qt::BlankCursor);
            const float originalYaw=yaw_;
            const V originalEye=freeCamera_.eye;
            const QPoint center=canvas_->rect().center();
            QMouseEvent move(QEvent::MouseMove,QPointF(center+QPoint(16,-9)),
                Qt::NoButton,Qt::NoButton,Qt::NoModifier);
            QCoreApplication::sendEvent(canvas_,&move);
            const bool freeLookWorked=std::abs(yaw_-originalYaw)>.01f;
            const bool eyeUnchanged=length(freeCamera_.eye-originalEye)<.0005f;
            const bool fpsReady=canvas_->isVisible();
            immersiveAction_->setChecked(true);
            QCoreApplication::processEvents();
            const bool full=canvas_->isFullScreen();
            immersiveAction_->setChecked(false);
            QCoreApplication::processEvents();
            const bool back=!canvas_->isFullScreen()
                &&menuBar()->isVisible()&&statusBar()->isVisible();
            stopExploration();
            if(!(freeLookWorked&&eyeUnchanged&&full&&back&&fpsReady)){
                std::fprintf(stderr,
                    "IMMERSIVE MOUSE FAILED: move=%d eye=%d full=%d back=%d canvas=%d\\n",
                    int(freeLookWorked),int(eyeUnchanged),int(full),int(back),int(fpsReady));
                QCoreApplication::exit(49);return;
            }
            std::puts("IMMERSIVE MOUSE PASS: no-button look, true F11 fullscreen and restored editor");
            QCoreApplication::exit(0);
        });
        poll->start();
        QTimer::singleShot(120000,this,[]{
            std::fprintf(stderr,"IMMERSIVE MOUSE TIMEOUT\\n");
            QCoreApplication::exit(50);
        });
    }
    // Automated real GUI / native swapchain A/B. No QImage benchmark path.
    // Diagnostic settings are process-local and never written to QSettings.
    bool configureLt2Profile(){
        if(!qEnvironmentVariableIsSet("CSE_WARP_LT2_PROFILE_MSAA"))return true;
        bool a=false,b=false,c=false;
        const int msaa=qEnvironmentVariableIntValue("CSE_WARP_LT2_PROFILE_MSAA",&a);
        const int w=qEnvironmentVariableIntValue("CSE_WARP_LT2_PROFILE_WIDTH",&b);
        const int h=qEnvironmentVariableIntValue("CSE_WARP_LT2_PROFILE_HEIGHT",&c);
        if(!a||!b||!c||(msaa!=1&&msaa!=2&&msaa!=4&&msaa!=8)||w<320||h<200||w>1920||h>1080){
            lt2BenchError_=QStringLiteral("Invalid LT2 profile settings");return false;
        }
        lt2ProfileSize_=QSize(w,h);lt2ProfileMsaa_=msaa;return true;
    }
    bool lt25BenchMode()const{return qEnvironmentVariableIntValue("CSE_WARP_LT25_BENCH")==1;}
    int lt2BenchPhaseLimit()const{return lt25BenchMode()?8:4;}
    bool lt25Short026()const{return lt25BenchMode()&&qEnvironmentVariableIntValue("CSE_WARP_LT25_SHORT_026")==1;}
    int lt2BenchDurationMs()const{return lt25Short026()?8000:20000;}
    int lt2BenchWarmupMs()const{return lt25Short026()?2000:5000;}
    int lt2BenchStaticMs()const{return lt25Short026()?4000:10000;}
    void startLt2AsyncBench(const QString& output){
        lt2BenchOutput_=output;
        configureLt2Profile();
        auto* timer=new QTimer(this);
        timer->setInterval(16);
        connect(timer,&QTimer::timeout,this,[this,timer]{
            if(!lt2BenchError_.isEmpty()){exploring_=false;pending_=false;if(!watcher_.isRunning())finishLt2AsyncBench(timer);return;}
            if(!runtime_||sceneLoading_||runtime_->cameras.isEmpty())return;
            if(lt2BenchPhase_<0||lt2BenchClock_.elapsed()>=lt2BenchDurationMs()){
                // Stop resubmitting while draining N; change light only when idle.
                exploring_=false;
                if(watcher_.isRunning())return;
                pending_=false;
                if(lt2BenchPhase_>=0&&lt2BenchFramesInPhase_<2){
                    lt2BenchError_=QStringLiteral("Too few native frames");finishLt2AsyncBench(timer);return;
                }
                ++lt2BenchPhase_;
                if(lt2BenchPhase_==lt2BenchPhaseLimit()){finishLt2AsyncBench(timer);return;}
                if(lt2BenchPhase_==0){
                    if(!nativeDirectSelected()||!cse::v17render::isLumaTrace(backendBox_->currentIndex())||
                       selectedLtProfile()==1||!escargotSelected()){
                        lt2BenchError_=QStringLiteral("LT2/LT2.5 native + Escargot required");finishLt2AsyncBench(timer);return;
                    }
                    {const QSignalBlocker a(dayNightCycleBox_),b(cloudAnimationBox_);
                     dayNightCycleBox_->setChecked(false);cloudAnimationBox_->setChecked(false);}
                    dayNightTimer_.stop();skyAnimationTimer_.stop();
                    m3d::setRasterCloudsEnabled(false);setMotionResolution(false);
                    auto q=m3d::rasterQualityProfile(m3d::RasterQualityProfile::Ultra);
                    if(lt2ProfileMsaa_>0)q.msaaSamples=unsigned(lt2ProfileMsaa_);
                    std::wstring error;
                    if(!m3d::setRasterQualitySettings(q,error)){
                        lt2BenchError_=QString::fromStdWString(error);finishLt2AsyncBench(timer);return;
                    }
                    displayRasterSettings(q);
                    // Native viewport is measured, not assumed to be 1080p.
                    const qreal dpr=canvas_->devicePixelRatioF();
                    const QSize desired=lt2ProfileSize_.isValid()?lt2ProfileSize_:QSize(1920,1080);
                    canvas_->resize(int(desired.width()/dpr),int(desired.height()/dpr));
                }
                const QString id=lt25BenchMode()
                    ?QStringList{QStringLiteral("v4_place"),QStringLiteral("v7_pool_fresco"),QStringLiteral("v650_zorb_facade"),QStringLiteral("v650_zorb_interieur")}.at(lt2BenchPhase_%4)
                    :(lt2BenchPhase_%2==0?QStringLiteral("v4_place"):QStringLiteral("v7_pool_fresco"));
                bool found=false;
                for(const auto& pose:runtime_->cameras)if(pose.id==id){lt2BenchBase_=pose;found=true;break;}
                if(!found){lt2BenchError_=QStringLiteral("Missing camera: ")+id;finishLt2AsyncBench(timer);return;}
                lt2Preparation_.discard();
                const float hour=lt2BenchPhase_<(lt2BenchPhaseLimit()/2)?14.75f:1.0f;
                {const QSignalBlocker b(sunHour_);sunHour_->setValue(hour);}
                runtime_->daylightHour=hour;
                freeCameraActive_=true;freeCamera_=lt2BenchBase_;
                lt2BenchFramesInPhase_=0;lt2BenchLastFrameMs_=-1;
                lt2BenchClock_.restart();
                exploring_=true;
                requestRender();
                return;
            }
            if(!exploring_)return;
            const float elapsed=float(lt2BenchClock_.elapsed())/1000.f;
            const float t=lt25BenchMode()?std::max(0.f,elapsed-float(lt2BenchStaticMs())*.001f):elapsed;
            const float a=.12f*std::sin(t*.9f);
            const V forward=norm(lt2BenchBase_.target-lt2BenchBase_.eye);
            const V right=norm(cross(forward,V{0,1,0}));
            freeCamera_=lt2BenchBase_;
            if(!lt25BenchMode()||elapsed>=float(lt2BenchStaticMs())*.001f){
                freeCamera_.eye=lt2BenchBase_.eye+right*(.6f*std::sin(t*.75f));
                freeCamera_.target=freeCamera_.eye+forward*std::cos(a)+right*std::sin(a);
            }
            if(watcher_.isRunning())prepareLt2NextPose();
            else requestRender();
        });
        timer->start();
        QTimer::singleShot(600000,this,[this,timer]{
            if(timer->isActive()){
                lt2BenchError_=QStringLiteral("Benchmark timeout");finishLt2AsyncBench(timer);
            }
        });
    }
    void finishLt2AsyncBench(QTimer* timer){
        timer->stop();exploring_=false;pending_=false;
        QSaveFile file(lt2BenchOutput_);
        const QJsonObject report{
            {"schema",2},{"async",qEnvironmentVariableIsSet("CSE_WARP_LT2_ASYNC_PREPARE")?qEnvironmentVariableIntValue("CSE_WARP_LT2_ASYNC_PREPARE"):1},
            {"shader002_mode",qEnvironmentVariableIsSet("CSE_WARP_LT2_SHADER_002")?qEnvironmentVariableIntValue("CSE_WARP_LT2_SHADER_002"):0},
            {"geometry001_mode",qEnvironmentVariableIsSet("CSE_WARP_LT2_GEOMETRY_001")?qEnvironmentVariableIntValue("CSE_WARP_LT2_GEOMETRY_001"):2},
            {"experimental004_mask",qEnvironmentVariableIsSet("CSE_WARP_LT2_EXPERIMENT_004")?qEnvironmentVariableIntValue("CSE_WARP_LT2_EXPERIMENT_004"):7},
            {"commit",QStringLiteral(CSE_WARP_GIT_SHA)},{"scene",sceneRevision_},{"scene_path",scenePath_},
            {"profile_width",lt2ProfileSize_.width()},{"profile_height",lt2ProfileSize_.height()},{"profile_msaa",lt2ProfileMsaa_},
            {"gpu",gpuAdapterLabel()},{"error",lt2BenchError_},{"frames",lt2BenchRows_},
            {"lt25_bench",lt25BenchMode()},{"phase_count",lt2BenchPhaseLimit()},
            {"lt25_completed",lt2BenchPhase_==lt2BenchPhaseLimit()&&lt2BenchError_.isEmpty()},
            {"lt25_short_026",lt25Short026()},{"lt25_phase_ms",lt2BenchDurationMs()},
            {"zflow_residual_026",qEnvironmentVariable("CSE_WARP_ZFLOW_RESIDUAL_026")==QStringLiteral("1")},
            {"zflow_specialize_027",qEnvironmentVariable("CSE_WARP_ZFLOW_SPECIALIZE_027")==QStringLiteral("1")},
            {"zflow_shadow_027",qEnvironmentVariable("CSE_WARP_ZFLOW_RASTER_027")==QStringLiteral("1")},
            {"product_version",QStringLiteral(CSE_WARP_PRODUCT_VERSION)},
            {"compute_hlsl_revision",QStringLiteral(CSE_WARP_COMPONENT_D3D11_COMPUTE)},{"compute_spirv_revision",QStringLiteral(CSE_WARP_COMPONENT_VULKAN_COMPUTE)},{"dx11_revision",QStringLiteral(CSE_WARP_COMPONENT_DIRECTX11)},{"dx11_shader_revision",QStringLiteral(CSE_WARP_COMPONENT_DX11_SHADER)},{"escargot_revision",QStringLiteral(CSE_WARP_COMPONENT_ESCARGOT)},
            {"lt25_main_012",qEnvironmentVariableIntValue("CSE_WARP_LT25_MAIN_012")},
            {"lt25_block_012",qEnvironmentVariableIntValue("CSE_WARP_LT25_BLOCK_LIGHT_012")},
            {"lt25_ranges_012",qEnvironmentVariableIntValue("CSE_WARP_LT25_RANGES_012")},
            {"lt25_fast_visibility_012",qEnvironmentVariableIntValue("CSE_WARP_LT25_FAST_VISIBILITY_012")},
            {"lt25_pcf_013",qEnvironmentVariableIntValue("CSE_WARP_LT25_PCF_013")},
            {"lt25_no_depth_013",qEnvironmentVariableIntValue("CSE_WARP_LT25_NO_DEPTH_013")},
            {"lt25_fine_013",qEnvironmentVariableIntValue("CSE_WARP_LT25_FINE_013")},
            {"lt25_depth_order_014",qEnvironmentVariableIntValue("CSE_WARP_LT25_DEPTH_ORDER_014")},
            {"lt25_global",qEnvironmentVariableIntValue("CSE_WARP_LT25_GLOBAL")},
            {"lt25_visibility",qEnvironmentVariableIntValue("CSE_WARP_LT25_VISIBILITY_MEMO")},
            {"lt25_light",qEnvironmentVariableIntValue("CSE_WARP_LT25_SHARED_LIGHT_CACHE")},
            {"lt25_upload",qEnvironmentVariableIntValue("CSE_WARP_LT25_UPLOAD_MEMO")}};
        bool ok=file.open(QIODevice::WriteOnly);
        if(ok){ok=file.write(QJsonDocument(report).toJson(QJsonDocument::Compact))>=0&&file.commit();}
        QCoreApplication::exit(ok&&lt2BenchError_.isEmpty()?0:71);
    }
    ~V17Window() override {
        physicsTimer_.stop();
        audioTimer_.stop();
        stopRadio();
        lt2Preparation_.shutdown();
        renderSerial_->fetch_add(1);
        // Drain both producers before destroying backend output windows. Their
        // Win32 HWNDs must outlive DXGI swapchains and VkSurfaceKHR objects.
        loadWatcher_.waitForFinished();
        watcher_.waitForFinished();
        cpuShadows_->drainPrefetch();
#if defined(_WIN32)
        // Raster backends keep thread_local Vulkan/D3D11 contexts in the
        // dedicated one-worker pool. Destroy them on their owning thread
        // BEFORE their dedicated top-level HWNDs are destroyed.
        // This also covers closing directly after the first native frame.
        auto cleanup=QtConcurrent::run(&renderPool_,[]{
            releaseDirectX11ResourcesForCurrentThread();
            releaseCompute11SceneResources();
            releaseVulkanDirectForCurrentThread();
            releaseVulkanPreviewForCurrentThread();
        });
        cleanup.waitForFinished();
#endif
        delete nativeSnailOverlay_;nativeSnailOverlay_=nullptr;
        for(auto* view:backendWindows_){
            if(view){
                view->setNativePresentation(false);
                delete view;
            }
        }
    }

    void ensureSceneUpdateTimer(){
        if(sceneUpdateTimer_)return;
        sceneUpdateTimer_=new QTimer(this);
        sceneUpdateTimer_->setInterval(30*60*1000);
        connect(sceneUpdateTimer_,&QTimer::timeout,this,[this]{checkForLatestScene();});
        sceneUpdateTimer_->start();
    }

    void checkForLatestScene(){
        if(!profileRoot_.isEmpty())return; // profiles have their own publication channel
        cse::runtime_log::write(QStringLiteral("Réseau"),cse::runtime_log::Level::Detailed,
            QStringLiteral("Vérification de la dernière scène publiée demandée."));
        const bool civicScene=scenePath_.contains(QStringLiteral("benchmark-civic/scene.json"),
                                                  Qt::CaseInsensitive) ||
            scenePath_.contains(QStringLiteral("benchmark-civic\\scene.json"),
                                Qt::CaseInsensitive);
        if(!scenePath_.isEmpty()&&!civicScene)return;
        if(!sceneUpdateChecker_)sceneUpdateChecker_=new V17SceneUpdateChecker(this);
        ensureSceneUpdateTimer();
        sceneUpdateChecker_->checkAtStartup(civicScene?scenePath_:QString{},
            civicScene?sceneRevision_:QString{},this,
            [this](const QString& updatedPath){
                QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
                if(runtime_){
                    settings.setValue(QStringLiteral("SceneReflect/InstalledLatestPath"),updatedPath);
                    settings.sync(); // The restarted process reads this preference immediately.
                    statusBar()->showMessage(QStringLiteral("Nouvelle scène installée : disponible au prochain démarrage."),15000);
                    QMessageBox::information(this,QStringLiteral("Mise à jour de la scène"),
                        QStringLiteral("La scène est installée. Redémarrez le moteur quand vous le souhaitez."));
                    return;
                }
                setProperty("v17.pendingSceneUpdatePath",updatedPath);
                openScene(updatedPath);
            },scenePath_.isEmpty());
    }


private:
    int textureResolution_=2048;
    QPushButton* radioToggleButton_=nullptr;
    QLabel* radioStatusLabel_=nullptr;
    bool radioPlaying_=false;
    bool radioAutoplayEnabled_=false;
    bool radioStreamPending_=false;
    bool radioUsingStream_=false;
    quint64 radioAttempt_=0;
    quint64 radioPlayerAttempt_=0;
    bool rendererHudVisible_=true;
    bool snailVision_=false;
    cse::RadioAudio radioAudio_;
    QTimer audioTimer_;
    QNetworkAccessManager* radioNetwork_=nullptr;
    QNetworkReply* radioReply_=nullptr;
    QMediaPlayer* radioPlayer_=nullptr;
    QAudioOutput* radioOutput_=nullptr;
    std::array<cse::RadioSpeaker,4> radioSpeakers_{};
    QSlider* radioVolumeSlider_=nullptr;

    ImageView* canvas_=nullptr;
    std::array<ImageView*,8> backendWindows_{};
    std::array<QString,8> backendLastRenderer_{};
    std::array<QString,8> backendLastRequest_{};
    std::array<bool,8> nativeDirectFailed_{};
    std::array<QString,8> nativeDirectFailureReason_{};
    int outputBackendIndex_=-1;
    int activeRenderBackend_=-1;
    bool activeRenderDirect_=false;
    QLabel* nativeHudLabel_=nullptr;
    QLabel* nativeFpsLabel_=nullptr;
    QLabel* nativeRendererOverlay_=nullptr;
    SnailOverlay* nativeSnailOverlay_=nullptr;
    QString lastPresentedRenderer_;
    QCheckBox* directDisplayBox_=nullptr;
    QCheckBox* escargotBox_=nullptr;
    bool nativeReadyRetryQueued_=false;
    int nativeReadyAttempts_=0;
    QDockWidget* sceneExplorerDock_=nullptr;
    QDockWidget* renderControlsDock_=nullptr;
    QDockWidget* physicsDock_=nullptr;
    QDockWidget* anomalyReviewDock_=nullptr;
    cse::runtime_log::Window* runtimeLogWindow_=nullptr;
    QCheckBox* physicsSimulationBox_=nullptr;
    QCheckBox* physicsWalkingCollisionBox_=nullptr;
    QPushButton* verriereToggleButton_=nullptr;
    QLabel* physicsStatusLabel_=nullptr;
    QCheckBox* sceneScriptsEnabledBox_=nullptr;
    QLabel* sceneScriptsStatusLabel_=nullptr;
    std::array<QVector3D,2> sceneAudioGeodeCenters_{};
    QVector3D sceneAudioBuildingMin_{},sceneAudioBuildingMax_{};
    bool sceneAudioGeodesValid_=false,sceneAudioBuildingValid_=false;
    std::array<float,2> sceneCupolaTravel_{};
    std::array<QString,3> sceneCupolaLeafSourceIds_{};
    std::shared_ptr<const cse::v17::scene_object::Scene> sceneObjectScene_;
    bool sceneCupolaTravelValid_=false,sceneObjectDescriptorPresent_=false;
    QString sceneObjectDescriptorError_;
    cse::wos::SceneRuntime sceneScripts_;
    QRect explorationSavedMainGeometry_;
    QRect explorationSavedRenderGeometry_;
    QSize explorationSavedMinimumSize_;
    bool explorationSavedSceneDockVisible_=false;
    bool explorationSavedControlsDockVisible_=false;
    bool explorationSavedReviewDockVisible_=false;
    bool explorationSavedMenuVisible_=true;
    bool explorationSavedMainMaximized_=false;
    bool explorationSavedMainFullScreen_=false;
    bool explorationSavedRenderMaximized_=false;
    bool explorationSavedRenderFullScreen_=false;
    bool explorationWindowLayoutActive_=false;
    QTimer frameTimer_;
    QTimer physicsTimer_;
    QFutureWatcher<bool> physicsGeometryWatcher_;
    QElapsedTimer physicsClock_;
    warp::physics::VerriereWorker physicsWorker_;
    std::array<float,2> physicsGeometryPendingOffsets_{};
    uint64_t physicsGeneration_=0,physicsGeometryGeneration_=0;
    qint64 physicsGeometryLastSubmitMs_=-1000;
    std::array<std::string,2> physicsObjectIds_{};
    std::array<std::string,2> physicsSliderIds_{{"verriere.rail.1","verriere.rail.2"}};
    std::array<int,2> physicsFirstTriangles_{},physicsTriangleCounts_{};
    std::vector<int> physicsBvhRefitOrder_;
    std::vector<uint32_t> physicsLumaTraceBvh4RefitOrder_;
    std::array<float,2> physicsAppliedOffsets_{},physicsOpenOffsets_{};
    std::array<bool,2> physicsEndStopSignals_{{false,false}};
    bool physicsTargetOpen_=false;
    bool physicsReady_=false;
    bool physicsSimulationEnabled_=true;
    QTimer skyAnimationTimer_;
    QElapsedTimer skyMotionClock_;
    qint64 lastVulkanIdleSkyRequestMs_=-1000;
    QTimer dayNightTimer_;
    QElapsedTimer dayNightClock_;
    double dayNightOriginHour_=14.75;
    bool applyingDayNightTick_=false;
    qint64 lastDayNightRenderMs_=-5000;
    QElapsedTimer motionClock_;
    QSet<int> keysDown_;
    QPoint previousMouse_;
    v16::CameraPreset freeCamera_;
    walk::State walkingState_{};
    bool jumpRequested_=false;
    cse::pool_ladder::Motion poolLadderMotion_{};
    QCheckBox* walkingModeBox_=nullptr;
    bool exploring_=false,freeCameraActive_=false,leftMouseHeld_=false,rightMouseHeld_=false;
    bool mouseCaptured_=false;
    bool peripheralExperimentEnabled_=false,peripheralDuringMotion_=false;
    QElapsedTimer lastMouseLookMotion_;
    QAction* immersiveAction_=nullptr;
    double fpsFiltered_=0.0;
    double presentIntervalFilteredMs_=0.0;
    float scopeBaseFov_=65.f,scopeBlend_=0.f;
    // Exact anomaly/replayed camera is kept until the next walking input.
    // This does not disable or persistently alter the user's collision mode.
    bool walkingCollisionSyncPending_=false;
    bool explorationQualityOverride_=false;
    RasterQualitySettings explorationOriginalQuality_{};
    float yaw_=0.f,pitch_=0.f;
    bool cameraHudEnabled_=true;
    bool hasRenderedPose_=false;
    v16::CameraPreset lastRenderedPose_;
    int selectedSceneCameraIndex() const {
        if(!runtime_||runtime_->cameras.isEmpty()||!cameraBox_)return 0;
        const int source=cameraBox_->currentData().toInt();
        return std::clamp(source,0,int(runtime_->cameras.size())-1);
    }
    QPushButton* explorationButton_=nullptr;
    QLabel* explorationHelp_=nullptr;
    QLabel* explorationSpeedLabel_=nullptr;
    v16::CameraPreset activeCameraPose() const {
        if(freeCameraActive_)return freeCamera_;
        v16::CameraPreset pose;
        if(!runtime_||runtime_->cameras.isEmpty())return pose;
        const int idx=selectedSceneCameraIndex();
        pose=runtime_->cameras[idx];
        const V dir=pose.eye-pose.target;
        const float angle=float(azimuth_->value())*PI/180.f;
        pose.eye={pose.target.x+dir.x*std::cos(angle)+dir.z*std::sin(angle),
                  pose.eye.y,
                  pose.target.z-dir.x*std::sin(angle)+dir.z*std::cos(angle)};
        return pose;
    }
    void updateCameraHud(){
        if(!canvas_)return;
        if(!runtime_||runtime_->cameras.isEmpty()){
            canvas_->setCameraHud({},false);return;
        }
        const auto pose=activeCameraPose();
        if(nativeHudLabel_)nativeHudLabel_->setText(
            QStringLiteral("CAM X:%1 Y:%2 Z:%3")
                .arg(pose.eye.x,0,'f',1).arg(pose.eye.y,0,'f',1).arg(pose.eye.z,0,'f',1));
        const QString label=QStringLiteral("CAM %1 | %2")
            .arg(freeCameraActive_?QStringLiteral("Libre"):QStringLiteral("Préréglée"),
                 pose.name.isEmpty()?pose.id:pose.name);
        canvas_->setCameraHud(cse::camera_diagnostic::hudLines(pose,label),cameraHudEnabled_);
    }
    static QString gpuAdapterLabel(){
#if defined(_WIN32)
        IDXGIFactory1* factory=nullptr;
        if(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))){
            IDXGIAdapter1* adapter=nullptr;
            if(SUCCEEDED(factory->EnumAdapters1(0,&adapter))){
                DXGI_ADAPTER_DESC1 d{};
                const HRESULT hr=adapter->GetDesc1(&d);
                adapter->Release();factory->Release();
                if(SUCCEEDED(hr))return QString::fromWCharArray(d.Description);
            }else factory->Release();
        }
#endif
        return QStringLiteral("Non détecté");
    }
    QString githubRevision() const {
        QFile f(QCoreApplication::applicationDirPath()+QStringLiteral("/REVISION.txt"));
        return f.open(QIODevice::ReadOnly|QIODevice::Text)
            ?QString::fromUtf8(f.readAll()).trimmed().left(12)
            :QString::fromLatin1(CSE_WARP_GIT_SHA).left(12);
    }
    static QJsonObject sceneCameraReport(const v16::CameraPreset& pose,
        const QString& manifest,const QString& title,const QString& image,
        const QSize imageSize,const QString& revision) {
        return {
            {"format",QString::fromLatin1(cse::camera_diagnostic::formatId)},
            {"createdAtUtc",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
            {"engine",QStringLiteral("CSE WARP Beta X")},
            {"version",QStringLiteral(CSE_WARP_PRODUCT_VERSION)},
            {"revision",revision},
            {"scene",QJsonObject{{"manifestFile",QFileInfo(manifest).fileName()},
                                 {"title",title},{"originalPath",manifest}}},
            {"camera",cse::camera_diagnostic::toJson(pose)},
            {"image",image},
            {"resolution",QJsonObject{{"width",imageSize.width()},{"height",imageSize.height()}}},
            {"units",QStringLiteral("metres")},
            {"coordinateConvention",QStringLiteral("Y vertical; yaw 0 degrees points toward -Z; positive yaw rotates toward +X")}
        };
    }
    void copyLiveCamera(){
        if(!runtime_||runtime_->cameras.isEmpty())return;
        const auto report=sceneCameraReport(activeCameraPose(),scenePath_,runtime_->title,
                                             QString(),QSize(),githubRevision());
        QGuiApplication::clipboard()->setText(
            QString::fromUtf8(QJsonDocument(report).toJson(QJsonDocument::Indented)));
        statusBar()->showMessage(QStringLiteral("Position caméra et identité de la scène copiées."),5000);
    }
    void captureAnomaly(){
        if(!runtime_||lastImage_.isNull()||!hasRenderedPose_){
            QMessageBox::information(this,QStringLiteral("Capture d'anomalie"),
                QStringLiteral("Une image doit être rendue avant d'enregistrer l'anomalie."));
            return;
        }
        // During navigation the CPU-readback image may lag behind the live camera.
        // Always export the exact pose associated with the accepted rendered frame.
        const QString documents=QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        const QString folder=QDir(documents.isEmpty()?QDir::homePath():documents)
            .filePath(QStringLiteral("CSE WARP/Anomalies"));
        if(!QDir().mkpath(folder)){
            QMessageBox::warning(this,QStringLiteral("Capture d'anomalie"),
                                 QStringLiteral("Dossier inaccessible : %1").arg(folder));
            return;
        }
        const QString stamp=QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-zzz");
        const QString base=QDir(folder).filePath(QStringLiteral("ANOMALIE_%1").arg(stamp));
        const QString imageFile=base+QStringLiteral(".png");
        const QString jsonFile=base+QStringLiteral(".json");
        QImage annotated=lastImage_.copy();
        {
            QPainter painter(&annotated);
            ImageView::drawCameraHud(painter,annotated.rect(),
                cse::camera_diagnostic::hudLines(lastRenderedPose_,
                    QStringLiteral("CAMÉRA DU RENDU / V%1").arg(CSE_WARP_PRODUCT_VERSION)));
        }
        if(!annotated.save(imageFile,"PNG")){
            QMessageBox::warning(this,QStringLiteral("Capture d'anomalie"),
                                 QStringLiteral("Échec de l'enregistrement PNG."));
            return;
        }
        QJsonObject report=sceneCameraReport(lastRenderedPose_,scenePath_,runtime_->title,
            QFileInfo(imageFile).fileName(),lastImage_.size(),githubRevision());
        report.insert("renderInProgressAtCapture",watcher_.isRunning());
        report.insert("liveCameraAtCapture",cse::camera_diagnostic::toJson(activeCameraPose()));
        report.insert("note",QStringLiteral(
            "camera correspond précisément au PNG enregistré; liveCameraAtCapture est informative."));
        QSaveFile file(jsonFile);
        if(!file.open(QIODevice::WriteOnly) ||
           file.write(QJsonDocument(report).toJson(QJsonDocument::Indented))<0 ||
           !file.commit()){
            QFile::remove(imageFile);
            QMessageBox::warning(this,QStringLiteral("Capture d'anomalie"),
                                 QStringLiteral("Échec de l'enregistrement JSON."));
            return;
        }
        statusBar()->showMessage(QStringLiteral("Anomalie sauvegardée : %1").arg(base),15000);
        QMessageBox::information(this,QStringLiteral("Anomalie enregistrée"),
            QStringLiteral("Capture PNG et coordonnées exactes disponibles dans :\n%1").arg(folder));
    }
    void restoreAnomalyCamera(){
        if(!runtime_||runtime_->cameras.isEmpty()){
            QMessageBox::information(this,QStringLiteral("Restaurer une caméra"),
                                     QStringLiteral("Charge d'abord la scène concernée."));
            return;
        }
        const QString path=QFileDialog::getOpenFileName(this,
            QStringLiteral("Restaurer une caméra d'anomalie"),
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                +QStringLiteral("/CSE WARP/Anomalies"),
            QStringLiteral("Rapport caméra CSE WARP (*.json)"));
        if(path.isEmpty())return;
        QFile file(path);
        if(!file.open(QIODevice::ReadOnly)){
            QMessageBox::warning(this,QStringLiteral("Restaurer une caméra"),
                                 QStringLiteral("Impossible d'ouvrir le rapport."));return;
        }
        QJsonParseError parsing;
        const auto doc=QJsonDocument::fromJson(file.readAll(),&parsing);
        const auto root=doc.object();
        if(parsing.error!=QJsonParseError::NoError ||
           root.value("format").toString()!=QString::fromLatin1(cse::camera_diagnostic::formatId)){
            QMessageBox::warning(this,QStringLiteral("Restaurer une caméra"),
                                 QStringLiteral("Format incompatible ou JSON invalide."));return;
        }
        const auto scene=root.value("scene").toObject();
        if(scene.value("manifestFile").toString()!=QFileInfo(scenePath_).fileName() ||
           scene.value("title").toString()!=runtime_->title){
            QMessageBox::warning(this,QStringLiteral("Scène différente"),
                QStringLiteral("La capture appartient à une autre scène. Charge d'abord cette scène pour éviter toute erreur architecturale."));
            return;
        }
        v16::CameraPreset pose;
        QString error;
        if(!cse::camera_diagnostic::fromJson(root.value("camera").toObject(),pose,error)){
            QMessageBox::warning(this,QStringLiteral("Restaurer une caméra"),error);return;
        }
        keysDown_.clear();
        // Preserve the exact screenshot pose without switching the
        // collision mode (which previously persisted "Vol libre" in QSettings).
        // On the next user movement, resynchronize feet with the real scene.
        freeCamera_=pose;
        resetScopeForCamera();
        walkingCollisionSyncPending_=true;
        const V dir=norm(pose.target-pose.eye);
        yaw_=std::atan2(dir.x,-dir.z);
        pitch_=std::asin(clampf(dir.y,-.99f,.99f));
        freeCameraActive_=true;
        updateExplorationSpeedIndicator();
        updateCameraHud();
        requestRender();
        canvas_->setFocus();
        statusBar()->showMessage(QStringLiteral("Point de vue d'anomalie restauré depuis %1").arg(path),12000);
    }
    void updateExplorationSpeedIndicator(){
        if(!explorationSpeedLabel_)return;
        if(!exploring_){
            explorationSpeedLabel_->hide();
            return;
        }
        const bool fast=keysDown_.contains(Qt::Key_Shift);
        const bool walking=walkingModeBox_&&walkingModeBox_->isChecked();
        explorationSpeedLabel_->setText(
            QStringLiteral("%1 · %2")
                .arg(walking?QStringLiteral("Marche"):QStringLiteral("Vol libre"))
                .arg(fast?QStringLiteral("Vitesse ×3 (Maj)")
                         :QStringLiteral("Vitesse ×1")));
        explorationSpeedLabel_->show();
    }
    void resetScopeForCamera(){
        rightMouseHeld_=false;
        scopeBlend_=0.f;
        scopeBaseFov_=freeCamera_.fov;
        if(canvas_)canvas_->setScopeOverlay(0.f);
    }
    void activateFreeCamera(){
        if(!runtime_||runtime_->cameras.isEmpty())return;
        const int idx=selectedSceneCameraIndex();
        freeCamera_=runtime_->cameras[idx];
        resetScopeForCamera();
        const V dir=norm(freeCamera_.target-freeCamera_.eye);
        yaw_=std::atan2(dir.x,-dir.z);
        pitch_=std::asin(clampf(dir.y,-.99f,.99f));
        freeCameraActive_=true;
        walkingCollisionSyncPending_=false;
        if(walkingModeBox_&&walkingModeBox_->isChecked()){
            bool grounded=walk::spawn(runtime_->renderScene,freeCamera_.eye,walkingState_);
            // Pavillon 01's overview cameras sit outside the 30 x 26 m
            // terrain. If no walkable surface lies below the selected view,
            // start on the front terrace beside the basin instead of leaving
            // the player suspended in the air.
            if(!grounded&&scenePath_.contains(QStringLiteral("pavillon01"),Qt::CaseInsensitive)){
                grounded=walk::spawn(runtime_->renderScene,V{-5.f,1.86f,9.1f},walkingState_);
                if(grounded){
                    statusBar()->showMessage(QStringLiteral(
                        "Exploration au sol : départ sur la terrasse devant le bassin."),6000);
                }
            }
            if(!grounded){
                statusBar()->showMessage(QStringLiteral(
                    "Aucun sol détecté sous cette caméra. Choisissez une vue extérieure ou décochez « Marcher au sol »."),9000);
            }
            freeCamera_.eye=walk::eye(walkingState_);
            updateLook();
        }
        updateCameraHud();
    }
    void updateLook(){
        const V forward{std::sin(yaw_)*std::cos(pitch_),std::sin(pitch_),
                        -std::cos(yaw_)*std::cos(pitch_)};
        freeCamera_.target=freeCamera_.eye+forward;
        updateCameraHud();
    }
    void captureMouseLook(){
        if(!exploring_||mouseCaptured_||!canvas_||
           (!isActiveWindow()&&!canvas_->isActiveWindow()))return;
        mouseCaptured_=true;
        canvas_->setCursor(Qt::BlankCursor);
        focusRenderViewport();
        QCursor::setPos(canvas_->mapToGlobal(canvas_->rect().center()));
    }
    void releaseMouseLook(){
        if(!mouseCaptured_)return;
        mouseCaptured_=false;
        if(canvas_)canvas_->unsetCursor();
        for(auto* view:backendWindows_)if(view)view->unsetCursor();
    }
    void setMotionResolution(bool active){
        const bool next=peripheralExperimentEnabled_&&active;
        if(peripheralDuringMotion_==next)return;
        peripheralDuringMotion_=next;
        setRasterPeripheralMultiresOverride(next?1:0);
    }
    void stopExploration(){
        jumpRequested_=false;
        if(diagnosticsDashboard_)diagnosticsDashboard_->hide();
        if(dashboardRenderViewportHidden_&&canvas_){canvas_->show();dashboardRenderViewportHidden_=false;}
        if(wristPanel_)wristPanel_->hide();
        if(diagnosticsRefreshTimer_)diagnosticsRefreshTimer_->stop();
        if(tabHoldTimer_)tabHoldTimer_->stop();
        tabPressed_=false;
        releaseMouseLook();
        setMotionResolution(false);
        if(qApp)qApp->removeEventFilter(this);
        exploring_=false;
        if(canvas_)canvas_->setFpsOverlay(0.0,false);
        if(nativeFpsLabel_)nativeFpsLabel_->setText(QStringLiteral("FPS —"));
        if(freeCameraActive_)freeCamera_.fov=scopeBaseFov_;
        resetScopeForCamera();
        if(explorationQualityOverride_){
            std::wstring error;
            if(setRasterQualitySettings(explorationOriginalQuality_,error))
                displayRasterSettings(explorationOriginalQuality_);
            explorationQualityOverride_=false;
        }
        frameTimer_.stop();
        keysDown_.clear();
        poolLadderMotion_={};
        leftMouseHeld_=false;
        rightMouseHeld_=false;
        lastMouseLookMotion_.invalidate();
        updateExplorationSpeedIndicator();
        if(!closingRequested_)restoreExplorationWindows();
        if(explorationButton_)explorationButton_->setText(QStringLiteral("Démarrer exploration (V17)"));
        if(explorationHelp_)explorationHelp_->setText(QStringLiteral(
            "ZQSD / flèches : marcher · souris : regarder librement · clic droit : lunette ×3\n"
            "F11 : plein écran · < bref : Pip-Boy · < maintenu : interface plein écran · Échap : arrêter · Ctrl maintenu : s’accroupir · Espace : sauter au sol · E : échelle · Maj : accélérer · Vol libre : Espace / Ctrl."));
        // A delayed multires GPU frame could still be on screen when Esc
        // stops exploration. Queue a final guaranteed full-resolution image.
        if(!closingRequested_&&!sceneLoading_&&runtime_)
            QTimer::singleShot(0,this,[this]{
                if(!exploring_&&!closingRequested_&&runtime_)requestRender();
            });
    }
    void toggleExploration(){
        if(exploring_){stopExploration();return;}
        if(!runtime_||runtime_->cameras.isEmpty())return;
        if(!supportsExplorationBackend(backendBox_->currentIndex())){
#ifdef _WIN32
            backendBox_->setCurrentIndex(int(cse::v17render::Backend::D3D11Raster));
#elif M3D_V17_VULKAN_ENABLED
            backendBox_->setCurrentIndex(int(cse::v17render::Backend::Vulkan));
#else
            return;
#endif
        }
        if(!freeCameraActive_)activateFreeCamera();
        // An Intel HD 620 cannot reasonably sustain 8x MSAA during continuous
        // navigation of the large V8 scene. Temporarily lower AA to 2x ONLY
        // while moving. Restore the user's precise settings on exit.
        const auto adapter=gpuAdapterLabel();
        if((!useDefaultShowcaseProfile() || qEnvironmentVariable("M3D_V17_HD620_INTERACTIVE_REDUCE")==QStringLiteral("1")) &&
           (adapter.contains(QStringLiteral("HD Graphics 620"),Qt::CaseInsensitive)
           ||adapter.contains(QStringLiteral("UHD Graphics 620"),Qt::CaseInsensitive))){
            const auto q=rasterQualitySettings();
            if(q.msaaSamples>2){
                auto interactive=q;
                interactive.msaaSamples=2;
                interactive.anisotropy=std::min<unsigned>(q.anisotropy,8);
                std::wstring error;
                if(setRasterQualitySettings(interactive,error)){
                    explorationOriginalQuality_=q;
                    explorationQualityOverride_=true;
                    displayRasterSettings(interactive);
                    statusBar()->showMessage(QStringLiteral(
                        "HD 620 : exploration MSAA 2x temporaire ; qualité initiale restaurée à l'arrêt"),7000);
                }
            }
        }
        exploring_=true;
        if(qApp)qApp->installEventFilter(this); // Tab can be received by any native renderer HWND.
        setMotionResolution(false);
        resetPacing();
        canvas_->setFpsOverlay(0.0,true);
        if(walkingModeBox_&&!walkingModeBox_->isChecked()){
            statusBar()->showMessage(QStringLiteral(
                "Vol libre : collisions désactivées. Cochez « Marcher au sol » pour bloquer murs et obstacles."),10000);
        }
        poolLadderMotion_={};
        motionClock_.start();
        lastMouseLookMotion_.invalidate();
        if(explorationButton_)explorationButton_->setText(QStringLiteral("Arrêter exploration"));
        updateCameraHud();
        frameTimer_.start();
        updateExplorationSpeedIndicator();
        arrangeExplorationWindows();
        captureMouseLook();
    }
    static V physicsMin(V a,V b){return{std::min(a.x,b.x),std::min(a.y,b.y),std::min(a.z,b.z)};}
    static V physicsMax(V a,V b){return{std::max(a.x,b.x),std::max(a.y,b.y),std::max(a.z,b.z)};}
    static bool refitPhysicsBvhNodes(Scene& scene,const std::vector<int>& postorder){
        if(postorder.empty())return false;
        for(int index:postorder){
            if(index<0||index>=int(scene.node.size()))return false;
            Node& node=scene.node[size_t(index)];
            V lo{std::numeric_limits<float>::infinity(),std::numeric_limits<float>::infinity(),std::numeric_limits<float>::infinity()};
            V hi{-std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity()};
            if(node.count>0){
                const int64_t end=int64_t(node.start)+int64_t(node.count);
                if(node.start<0||end>int64_t(scene.order.size()))return false;
                for(int64_t at=node.start;at<end;++at){
                    const uint32_t id=scene.order[size_t(at)];
                    if(id>=scene.obj.size())return false;
                    lo=physicsMin(lo,scene.obj[size_t(id)].mn);
                    hi=physicsMax(hi,scene.obj[size_t(id)].mx);
                }
            }else{
                if(node.left<0||node.right<0||
                   node.left>=int(scene.node.size())||node.right>=int(scene.node.size()))return false;
                lo=physicsMin(scene.node[size_t(node.left)].mn,scene.node[size_t(node.right)].mn);
                hi=physicsMax(scene.node[size_t(node.left)].mx,scene.node[size_t(node.right)].mx);
            }
            node.mn=lo;node.mx=hi;
            if(!std::isfinite(lo.x)||!std::isfinite(lo.y)||!std::isfinite(lo.z)||
               !std::isfinite(hi.x)||!std::isfinite(hi.y)||!std::isfinite(hi.z))return false;
        }
        return true;
    }
    template<class Bvh4>
    static bool refitPhysicsLumaTraceBvh4(const Scene& scene,Bvh4& bvh,const std::vector<uint32_t>& postorder){
        if(bvh.nodes.empty()||bvh.primitiveCount!=scene.order.size()||postorder.empty())return false;
        for(uint32_t index:postorder){
            if(index>=bvh.nodes.size())return false;
            auto& node=bvh.nodes[index];
            V lo{std::numeric_limits<float>::infinity(),std::numeric_limits<float>::infinity(),std::numeric_limits<float>::infinity()};
            V hi{-std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity()};
            if(node.primitiveCount){
                const uint64_t end=uint64_t(node.firstPrimitive)+uint64_t(node.primitiveCount);
                if(end>scene.order.size())return false;
                for(uint64_t at=node.firstPrimitive;at<end;++at){
                    const uint32_t id=scene.order[size_t(at)];
                    if(id>=scene.obj.size())return false;
                    lo=physicsMin(lo,scene.obj[size_t(id)].mn);
                    hi=physicsMax(hi,scene.obj[size_t(id)].mx);
                }
            }else{
                if(node.childCount<2||node.childCount>4)return false;
                const uint32_t children[4]={node.child0,node.child1,node.child2,node.child3};
                for(uint32_t i=0;i<node.childCount;++i){
                    if(children[i]>=bvh.nodes.size())return false;
                    const auto& child=bvh.nodes[children[i]];
                    lo=physicsMin(lo,V{child.minX,child.minY,child.minZ});
                    hi=physicsMax(hi,V{child.maxX,child.maxY,child.maxZ});
                }
            }
            if(!std::isfinite(lo.x)||!std::isfinite(lo.y)||!std::isfinite(lo.z)||
               !std::isfinite(hi.x)||!std::isfinite(hi.y)||!std::isfinite(hi.z))return false;
            node.minX=lo.x;node.minY=lo.y;node.minZ=lo.z;
            node.maxX=hi.x;node.maxY=hi.y;node.maxZ=hi.z;
        }
        return true;
    }
    void advanceSceneEnvironmentFromScript(){
        if(!runtime_||sceneLoading_||!dayNightCycleBox_||!dayNightCycleBox_->isChecked())return;
        const double seconds=double(dayNightClock_.elapsed())/1000.0;
        const double next=cse::weather::cycleHour(dayNightOriginHour_,seconds,
                                                   runtime_->solarPolicy.cycleSeconds);
        if(std::abs(next-sunHour_->value())<.05)return;
        applyingDayNightTick_=true;
        sunHour_->setValue(next);
        applyingDayNightTick_=false;
    }
    void updateSceneAudioFromScript(const cse::wos::Snapshot& snapshot){
        if(!radioPlaying_||!runtime_)return;
        const auto pose=activeCameraPose();
        const float eye[3]{snapshot.cameraPosition.x(),snapshot.cameraPosition.y(),
                           snapshot.cameraPosition.z()};
        const float target[3]{pose.target.x,pose.target.y,pose.target.z};
        bool insideGeode=false;
            const QVector3D listener(eye[0],eye[1],eye[2]);
            if(sceneAudioGeodesValid_)
                for(const auto& center:sceneAudioGeodeCenters_)
                    insideGeode=insideGeode||(listener-center).length()<5.15f;
            const bool insideBuilding=sceneAudioBuildingValid_&&
                listener.x()>sceneAudioBuildingMin_.x()&&listener.x()<sceneAudioBuildingMax_.x()&&
                listener.y()>sceneAudioBuildingMin_.y()&&listener.y()<sceneAudioBuildingMax_.y()&&
                listener.z()>sceneAudioBuildingMin_.z()&&listener.z()<sceneAudioBuildingMax_.z();
            radioAudio_.setSceneAcoustics(insideGeode?.42f:(insideBuilding?.68f:1.f),
                                          insideGeode?.78f:(insideBuilding?.16f:0.f));
            radioAudio_.update(eye,target);
    }
    void loadSceneScripts(const QString& scenePath,const QString& sceneRevision){
        std::string error;
        const QString root=QDir(QFileInfo(scenePath).absolutePath()).filePath(QStringLiteral("scripts"));
        sceneAudioGeodesValid_=false;
        sceneAudioBuildingValid_=false;
        std::array<QVector3D,2> audioLo{{
            QVector3D(std::numeric_limits<float>::infinity(),std::numeric_limits<float>::infinity(),std::numeric_limits<float>::infinity()),
            QVector3D(std::numeric_limits<float>::infinity(),std::numeric_limits<float>::infinity(),std::numeric_limits<float>::infinity())}};
        std::array<QVector3D,2> audioHi{{
            QVector3D(-std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity()),
            QVector3D(-std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity())}};
        std::array<bool,2> audioFound{{false,false}};
        QVector3D buildingLo(std::numeric_limits<float>::infinity(),std::numeric_limits<float>::infinity(),std::numeric_limits<float>::infinity());
        QVector3D buildingHi(-std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity());
        if(runtime_){
            const auto& scene=runtime_->renderScene;
            for(const auto& object:runtime_->objects){
                const QString id=object.id;
                const QString parent=object.parent.toLower();
                const bool acousticBuilding=parent.contains(QStringLiteral("building"))||
                    parent.contains(QStringLiteral("palace"))||parent.contains(QStringLiteral("hall"))||
                    parent.contains(QStringLiteral("batiment"))||parent.contains(QStringLiteral("bâtiment"))||
                    parent.contains(QStringLiteral("pavillon"))||parent.contains(QStringLiteral("facade"))||
                    parent.contains(QStringLiteral("colonnade"))||parent.contains(QStringLiteral("piscine"));
                const int begin=object.firstTriangle;
                const int end=begin+object.triangleCount;
                if(acousticBuilding&&begin>=0&&object.triangleCount>0&&end<=int(scene.obj.size())){
                    for(int i=begin;i<end;++i){
                        const auto& tri=scene.obj[size_t(i)];
                        buildingLo=QVector3D(std::min(buildingLo.x(),tri.mn.x),std::min(buildingLo.y(),tri.mn.y),std::min(buildingLo.z(),tri.mn.z));
                        buildingHi=QVector3D(std::max(buildingHi.x(),tri.mx.x),std::max(buildingHi.y(),tri.mx.y),std::max(buildingHi.z(),tri.mx.z));
                        sceneAudioBuildingValid_=true;
                    }
                }
                if(!id.startsWith(QStringLiteral("v653_zorb_facet_"))||!id.contains(QStringLiteral("_out")))continue;
                const int zone=id.endsWith(QStringLiteral("_left"))?1:0;
                const int facetBegin=object.firstTriangle;
                const int facetEnd=facetBegin+object.triangleCount;
                if(facetBegin<0||object.triangleCount<=0||facetEnd>int(scene.obj.size()))continue;
                for(int i=facetBegin;i<facetEnd;++i){
                    const auto& tri=scene.obj[size_t(i)];
                    audioLo[size_t(zone)]=QVector3D(std::min(audioLo[size_t(zone)].x(),tri.mn.x),
                        std::min(audioLo[size_t(zone)].y(),tri.mn.y),std::min(audioLo[size_t(zone)].z(),tri.mn.z));
                    audioHi[size_t(zone)]=QVector3D(std::max(audioHi[size_t(zone)].x(),tri.mx.x),
                        std::max(audioHi[size_t(zone)].y(),tri.mx.y),std::max(audioHi[size_t(zone)].z(),tri.mx.z));
                    audioFound[size_t(zone)]=true;
                }
            }
        }
        sceneAudioGeodesValid_=audioFound[0]&&audioFound[1];
        if(sceneAudioGeodesValid_)
            for(size_t zone=0;zone<2;++zone)
                sceneAudioGeodeCenters_[zone]=(audioLo[zone]+audioHi[zone])*.5f;
        if(sceneAudioBuildingValid_){
            sceneAudioBuildingMin_=buildingLo;
            sceneAudioBuildingMax_=buildingHi;
        }
        const bool ok=sceneScripts_.load(root.toStdString(),sceneRevision.toStdString(),&error);
        cse::runtime_log::write(QStringLiteral("Scripts"),cse::runtime_log::Level::Essential,
            ok?QStringLiteral("Bundle de scripts de scène chargé (%1).").arg(QString::fromStdString(sceneScripts_.status()))
              :QStringLiteral("Échec de chargement des scripts de scène : %1").arg(QString::fromStdString(error)));
        sceneScripts_.setEnabled(ok);
        if(sceneScriptsEnabledBox_){
            const QSignalBlocker block(sceneScriptsEnabledBox_);
            sceneScriptsEnabledBox_->setEnabled(ok);
            sceneScriptsEnabledBox_->setChecked(ok);
        }
        if(sceneScriptsStatusLabel_)
            sceneScriptsStatusLabel_->setText(ok?QString::fromStdString(sceneScripts_.status())
                :QStringLiteral("Scripts désactivés : %1").arg(QString::fromStdString(error)));
        if(ok)dayNightTimer_.stop();
    }
    void updatePhysicsPanel(){
        const auto snapshot=physicsWorker_.snapshot();
        if(physicsSimulationBox_){
            const QSignalBlocker block(physicsSimulationBox_);
            physicsSimulationBox_->setChecked(physicsSimulationEnabled_);
        }
        if(physicsWalkingCollisionBox_&&walkingModeBox_){
            const QSignalBlocker block(physicsWalkingCollisionBox_);
            physicsWalkingCollisionBox_->setChecked(walkingModeBox_->isChecked());
        }
        bool atTarget=snapshot.configured;
        bool allMotorsStoppedAtLimit=snapshot.configured;
        for(size_t i=0;i<snapshot.offsets.size();++i){
            const float target=snapshot.targetOpen?physicsOpenOffsets_[i]:0.f;
            atTarget=atTarget&&std::abs(snapshot.offsets[i]-target)<.005f;
            allMotorsStoppedAtLimit=allMotorsStoppedAtLimit&&snapshot.atLimit[i];
        }
        if(physicsStatusLabel_){
            if(!physicsReady_)
                physicsStatusLabel_->setText(QStringLiteral("Verrière indisponible : les trois vantaux de la coupole sont absents ou incomplets."));
            else if(!physicsSimulationEnabled_)
                physicsStatusLabel_->setText(QStringLiteral("Simulation physique suspendue."));
            else if(snapshot.moving){
                QString status=snapshot.targetOpen
                    ?QStringLiteral("Ouverture de la verrière en cours…")
                    :QStringLiteral("Fermeture de la verrière en cours…");
                for(size_t i=0;i<snapshot.atLimit.size();++i)
                    if(snapshot.atLimit[i])
                        status+=QStringLiteral(" — panneau coulissant %1 en butée").arg(int(i+1));
                physicsStatusLabel_->setText(status);
            }else if(atTarget&&allMotorsStoppedAtLimit){
                physicsStatusLabel_->setText(snapshot.targetOpen
                    ?QStringLiteral("Butée ouverte atteinte — moteurs coupés.")
                    :QStringLiteral("Butée fermée atteinte — moteurs coupés."));
            }else if(atTarget){
                physicsStatusLabel_->setText(snapshot.targetOpen
                    ?QStringLiteral("Verrière ouverte — moteurs à l’arrêt.")
                    :QStringLiteral("Verrière fermée — moteurs à l’arrêt."));
            }else
                physicsStatusLabel_->setText(QStringLiteral("Verrière arrêtée entre ses deux butées."));
        }
        if(verriereToggleButton_){
            verriereToggleButton_->setEnabled(physicsReady_&&physicsSimulationEnabled_);
            verriereToggleButton_->setText(snapshot.targetOpen
                ?QStringLiteral("Fermer la verrière (O)")
                :QStringLiteral("Ouvrir la verrière (O)"));
        }
    }
    void setPhysicsSimulationEnabled(bool enabled){
        physicsSimulationEnabled_=enabled;
        if(!physicsWorker_.setEnabled(enabled)&&physicsReady_)
            statusBar()->showMessage(QStringLiteral("Impossible de modifier l’état du moteur physique."),5000);
        if(!enabled)statusBar()->showMessage(QStringLiteral("Simulation physique suspendue."),3000);
        updatePhysicsPanel();
    }
    void bindVerrierePhysics(){
        ++physicsGeneration_;
        physicsTimer_.stop();
        physicsReady_=false;
        physicsTargetOpen_=false;
        physicsObjectIds_={};
        physicsFirstTriangles_={};
        physicsTriangleCounts_={};
        physicsBvhRefitOrder_.clear();
        physicsLumaTraceBvh4RefitOrder_.clear();
        physicsAppliedOffsets_={};
        physicsOpenOffsets_={};
        physicsEndStopSignals_={{true,true}};
        if(!runtime_){updatePhysicsPanel();return;}
        if(sceneObjectDescriptorPresent_&&(!sceneObjectScene_||!sceneCupolaTravelValid_)){
            statusBar()->showMessage(QStringLiteral("Verrière désactivée : descripteur V17.653 invalide (%1).")
                .arg(sceneObjectDescriptorError_.isEmpty()?QStringLiteral("courses absentes"):sceneObjectDescriptorError_),9000);
            updatePhysicsPanel();
            return;
        }

        const std::array<QString,3> legacyFallbackIds{{
            QStringLiteral("v600_cupola_leaf_0_inst"),
            QStringLiteral("v600_cupola_leaf_1_inst"),
            QStringLiteral("v600_cupola_leaf_2_inst")
        }};
        const std::array<QString,3> leafIds=sceneObjectDescriptorPresent_
            ?sceneCupolaLeafSourceIds_:legacyFallbackIds;
        std::array<const v16::ObjectInfo*,3> leaves{{nullptr,nullptr,nullptr}};
        for(const auto& candidate:runtime_->objects)
            for(size_t i=0;i<leafIds.size();++i)
                if(candidate.id.compare(leafIds[i],Qt::CaseInsensitive)==0)leaves[i]=&candidate;

        const Scene& scene=runtime_->renderScene;
        for(size_t i=0;i<leaves.size();++i){
            const auto* leaf=leaves[i];
            if(!leaf||leaf->firstTriangle<0||leaf->triangleCount<=0||
               leaf->firstTriangle+leaf->triangleCount>int(scene.obj.size())){
                statusBar()->showMessage(
                    QStringLiteral("Verrière physique indisponible : vantail %1 absent ou incomplet.")
                        .arg(leafIds[i]),7000);
                updatePhysicsPanel();
                return;
            }
        }
        auto minimumZ=[&scene](const v16::ObjectInfo& object){
            float value=std::numeric_limits<float>::infinity();
            const int end=object.firstTriangle+object.triangleCount;
            for(int i=object.firstTriangle;i<end;++i)
                value=std::min(value,scene.obj[size_t(i)].mn.z);
            return value;
        };
        const float fixedMinZ=minimumZ(*leaves[0]);
        for(size_t i=0;i<2;++i){
            const float mobileMinZ=minimumZ(*leaves[i+1]);
            const float geometryCourse=fixedMinZ-mobileMinZ;
            if(sceneCupolaTravelValid_&&
               std::abs(sceneCupolaTravel_[i]-geometryCourse)>.05f){
                statusBar()->showMessage(
                    QStringLiteral("Course V17.653 différente de la géométrie native pour le vantail %1.")
                        .arg(int(i+1)),8000);
                updatePhysicsPanel();
                return;
            }
            physicsOpenOffsets_[i]=sceneCupolaTravelValid_?sceneCupolaTravel_[i]:geometryCourse;
            if(!std::isfinite(physicsOpenOffsets_[i])||physicsOpenOffsets_[i]>=-.05f){
                statusBar()->showMessage(QStringLiteral("Course de coulissement invalide pour le vantail %1.").arg(int(i+1)),7000);
                updatePhysicsPanel();
                return;
            }
            physicsObjectIds_[i]=leaves[i+1]->id.toStdString();
            physicsFirstTriangles_[i]=leaves[i+1]->firstTriangle;
            physicsTriangleCounts_[i]=leaves[i+1]->triangleCount;
        }

        // Cache only the BVH nodes that contain moving-panel triangles, in
        // child-before-parent order. The full trees are scanned once per scene
        // load; each animation frame refits only these cached nodes.
        auto panelForTriangle=[this](uint32_t id)->int{
            for(size_t panel=0;panel<physicsFirstTriangles_.size();++panel){
                const uint64_t first=uint64_t(physicsFirstTriangles_[panel]);
                const uint64_t end=first+uint64_t(physicsTriangleCounts_[panel]);
                if(uint64_t(id)>=first&&uint64_t(id)<end)return int(panel);
            }
            return -1;
        };
        if(scene.root>=0){
            std::vector<uint8_t> state(scene.node.size(),0),affected(scene.node.size(),0);
            std::array<bool,2> found{{false,false}};
            auto collect=[&](auto&& self,int index)->int{
                if(index<0||index>=int(scene.node.size()))return -1;
                const size_t slot=size_t(index);
                if(state[slot]==1)return -1;
                if(state[slot]==2)return affected[slot]?1:0;
                state[slot]=1;
                const Node& node=scene.node[slot];
                bool touches=false;
                if(node.count<0)return -1;
                if(node.count>0){
                    const int64_t end=int64_t(node.start)+int64_t(node.count);
                    if(node.start<0||end>int64_t(scene.order.size()))return -1;
                    for(int64_t at=node.start;at<end;++at){
                        const uint32_t id=scene.order[size_t(at)];
                        if(id>=scene.obj.size())return -1;
                        const int panel=panelForTriangle(id);
                        if(panel>=0){touches=true;found[size_t(panel)]=true;}
                    }
                }else{
                    const int left=self(self,node.left);
                    const int right=self(self,node.right);
                    if(left<0||right<0)return -1;
                    touches=left>0||right>0;
                }
                state[slot]=2;
                affected[slot]=touches?1:0;
                if(touches)physicsBvhRefitOrder_.push_back(index);
                return touches?1:0;
            };
            const int rootTouches=collect(collect,scene.root);
            if(rootTouches<0||!found[0]||!found[1]){
                physicsBvhRefitOrder_.clear();
                statusBar()->showMessage(QStringLiteral("Préparation du BVH de la verrière impossible."),7000);
                updatePhysicsPanel();
                return;
            }
        }
        auto& bvh4=runtime_->lumaTraceBvh4;
        if(bvh4.primitiveCount){
            if(bvh4.nodes.empty()||bvh4.primitiveCount!=scene.order.size()){
                physicsBvhRefitOrder_.clear();
                statusBar()->showMessage(QStringLiteral("Préparation du BVH LumaTrace de la verrière impossible."),7000);
                updatePhysicsPanel();
                return;
            }
            std::vector<uint8_t> state(bvh4.nodes.size(),0),affected(bvh4.nodes.size(),0);
            std::array<bool,2> found{{false,false}};
            auto collect=[&](auto&& self,uint32_t index)->int{
                if(index>=bvh4.nodes.size())return -1;
                const size_t slot=size_t(index);
                if(state[slot]==1)return -1;
                if(state[slot]==2)return affected[slot]?1:0;
                state[slot]=1;
                const auto& node=bvh4.nodes[slot];
                bool touches=false;
                if(node.primitiveCount){
                    const uint64_t end=uint64_t(node.firstPrimitive)+uint64_t(node.primitiveCount);
                    if(end>scene.order.size())return -1;
                    for(uint64_t at=node.firstPrimitive;at<end;++at){
                        const uint32_t id=scene.order[size_t(at)];
                        if(id>=scene.obj.size())return -1;
                        const int panel=panelForTriangle(id);
                        if(panel>=0){touches=true;found[size_t(panel)]=true;}
                    }
                }else{
                    if(node.childCount<2||node.childCount>4)return -1;
                    const uint32_t children[4]={node.child0,node.child1,node.child2,node.child3};
                    for(uint32_t i=0;i<node.childCount;++i){
                        const int childTouches=self(self,children[i]);
                        if(childTouches<0)return -1;
                        touches=touches||childTouches>0;
                    }
                }
                state[slot]=2;
                affected[slot]=touches?1:0;
                if(touches)physicsLumaTraceBvh4RefitOrder_.push_back(index);
                return touches?1:0;
            };
            const int rootTouches=collect(collect,0);
            if(rootTouches<0||!found[0]||!found[1]){
                physicsBvhRefitOrder_.clear();
                physicsLumaTraceBvh4RefitOrder_.clear();
                statusBar()->showMessage(QStringLiteral("Préparation du BVH LumaTrace de la verrière impossible."),7000);
                updatePhysicsPanel();
                return;
            }
        }

        if(!physicsWorker_.configure(physicsObjectIds_,physicsSliderIds_,physicsOpenOffsets_)){
            physicsReady_=false;
            statusBar()->showMessage(QStringLiteral("Initialisation des rails de la verrière impossible."),7000);
            updatePhysicsPanel();
            return;
        }
        physicsReady_=true;
        cse::runtime_log::write(QStringLiteral("Physique"),cse::runtime_log::Level::Essential,
            QStringLiteral("Verrière prête : 3 vantaux repérés, 2 coulissants, courses %1 m / %2 m.")
                .arg(std::abs(physicsOpenOffsets_[0]),0,'f',3)
                .arg(std::abs(physicsOpenOffsets_[1]),0,'f',3));
        updatePhysicsPanel();
        statusBar()->showMessage(
            QStringLiteral("Verrière prête : 1 fixe, 2 coulissants; courses %1 m / %2 m (%3).")
                .arg(std::abs(physicsOpenOffsets_[0]),0,'f',2)
                .arg(std::abs(physicsOpenOffsets_[1]),0,'f',2)
                .arg(sceneCupolaTravelValid_?QStringLiteral("descripteur V17.653"):QStringLiteral("géométrie legacy")),6000);
    }
    void toggleVerriere(){
        if(!physicsReady_){
            statusBar()->showMessage(QStringLiteral("Verrière indisponible : chargez la scène avec les trois vantaux de la coupole."),5000);
            updatePhysicsPanel();
            return;
        }
        if(!physicsSimulationEnabled_){
            statusBar()->showMessage(QStringLiteral("Activez la simulation physique dans l’onglet Physique."),5000);
            return;
        }
        if(!physicsWorker_.toggleTarget()){
            statusBar()->showMessage(QStringLiteral("Commande des moteurs de la verrière refusée."),5000);return;
        }
        physicsTargetOpen_=physicsWorker_.snapshot().targetOpen;
        cse::runtime_log::write(QStringLiteral("Physique"),cse::runtime_log::Level::Essential,
            QStringLiteral("Commande verrière : %1. Courses cibles %2 m / %3 m.")
                .arg(physicsTargetOpen_?QStringLiteral("ouverture"):QStringLiteral("fermeture"))
                .arg(physicsTargetOpen_?std::abs(physicsOpenOffsets_[0]):0.f,0,'f',3)
                .arg(physicsTargetOpen_?std::abs(physicsOpenOffsets_[1]):0.f,0,'f',3));
        physicsEndStopSignals_={{false,false}};
        physicsClock_.restart();
        physicsGeometryLastSubmitMs_=-1000;
        physicsTimer_.start();
        updatePhysicsPanel();
        statusBar()->showMessage(physicsTargetOpen_
            ?QStringLiteral("Ouverture des deux vantaux coulissants…")
            :QStringLiteral("Fermeture des deux vantaux coulissants…"),3000);
    }
    void advanceVerrierePhysics(){
        if(!physicsReady_||!runtime_){physicsTimer_.stop();return;}
        const auto physics=physicsWorker_.snapshot();
        if(!physics.configured){physicsTimer_.stop();return;}
        physicsTargetOpen_=physics.targetOpen;
        const auto previousEndStops=physicsEndStopSignals_;
        physicsEndStopSignals_=physics.atLimit;
        for(size_t panel=0;panel<physicsEndStopSignals_.size();++panel)
            if(physicsEndStopSignals_[panel]&&!previousEndStops[panel])
                cse::runtime_log::write(QStringLiteral("Physique"),cse::runtime_log::Level::Detailed,
                    QStringLiteral("Butée %1 atteinte sur le vantail coulissant %2 ; moteur arrêté.")
                        .arg(physicsTargetOpen_?QStringLiteral("ouverte"):QStringLiteral("fermée"))
                        .arg(static_cast<int>(panel+1)));
        const auto offsets=physics.offsets;
        bool atTarget=true;
        bool allMotorsStoppedAtLimit=true;
        for(size_t i=0;i<physicsSliderIds_.size();++i){
            const float target=physicsTargetOpen_?physicsOpenOffsets_[i]:0.f;
            atTarget=atTarget&&std::abs(offsets[i]-target)<.005f;
            allMotorsStoppedAtLimit=allMotorsStoppedAtLimit&&physics.atLimit[i];
        }

        // Keep the Qt thread free while a renderer owns the shared scene. The
        // costly triangle edits and BVH refit run on the same serialized pool
        // as rendering, so no renderer can observe a half-updated geometry.
        if(watcher_.isRunning()||physicsGeometryWatcher_.isRunning()){
            updatePhysicsPanel();
            return;
        }
        bool geometryChanged=false;
        for(size_t panel=0;panel<physicsObjectIds_.size();++panel)
            geometryChanged=geometryChanged||
                std::abs(offsets[panel]-physicsAppliedOffsets_[panel])>1.e-5f;
        if(geometryChanged){
            // Keep the 60 Hz physics integration independent from scene geometry
            // publication. Full BVH refits and GPU invalidation are costly; cap
            // publication at 10 Hz so the renderer can show motion between updates.
            if(physicsClock_.isValid()&&
               physicsClock_.elapsed()-physicsGeometryLastSubmitMs_<100){
                updatePhysicsPanel();
                return;
            }
            physicsGeometryLastSubmitMs_=physicsClock_.isValid()?physicsClock_.elapsed():0;
            if(cse::runtime_log::enabled(cse::runtime_log::Level::Deep))
                cse::runtime_log::write(QStringLiteral("Physique"),cse::runtime_log::Level::Deep,
                    QStringLiteral("Requête de déplacement/refit BVH : vantaux à %1 m / %2 m.")
                        .arg(offsets[0],0,'f',3).arg(offsets[1],0,'f',3));
            const auto snapshot=runtime_;
            const auto objectIds=physicsObjectIds_;
            const auto firstTriangles=physicsFirstTriangles_;
            const auto triangleCounts=physicsTriangleCounts_;
            const auto previousOffsets=physicsAppliedOffsets_;
            const auto bvhOrder=physicsBvhRefitOrder_;
            const auto bvh4Order=physicsLumaTraceBvh4RefitOrder_;
            const uint64_t generation=physicsGeneration_;
            physicsGeometryPendingOffsets_=offsets;
            physicsGeometryGeneration_=generation;
            physicsGeometryWatcher_.setFuture(QtConcurrent::run(&renderPool_,
                [this,snapshot,objectIds,firstTriangles,triangleCounts,previousOffsets,
                 bvhOrder,bvh4Order,offsets]{
                    if(!snapshot)return false;
                    Scene& scene=snapshot->renderScene;
                    bool moved=false;
                    for(size_t panel=0;panel<objectIds.size();++panel){
                        const float delta=offsets[panel]-previousOffsets[panel];
                        if(std::abs(delta)<=1.e-5f)continue;
                        const int first=firstTriangles[panel];
                        const int end=first+triangleCounts[panel];
                        if(first<0||end>int(scene.obj.size()))return false;
                        for(int i=first;i<end;++i){
                            Obj& triangle=scene.obj[size_t(i)];
                            triangle.mn.z+=delta;triangle.mx.z+=delta;
                            triangle.a.z+=delta;triangle.b.z+=delta;triangle.c.z+=delta;
                            triangle.center.z+=delta;triangle.core.z+=delta;
                        }
                        for(auto& box:scene.sourceBoxes)
                            if(int(box.firstTriangle)<end&&
                               int(box.firstTriangle+box.triangleCount)>first){
                                box.mn.z+=delta;box.mx.z+=delta;
                            }
                        for(auto& plane:scene.opticalPlanes){
                            const bool affected=std::any_of(plane.triangles.begin(),plane.triangles.end(),
                                [&](uint32_t id){return id>=uint32_t(first)&&id<uint32_t(end);});
                            if(affected){
                                plane.lo.z+=delta;plane.hi.z+=delta;
                                plane.offset+=plane.normal.z*delta;
                            }
                        }
                        moved=true;
                    }
                    if(!moved)return true;
                    if(scene.root>=0&&!refitPhysicsBvhNodes(scene,bvhOrder))return false;
                    if(snapshot->lumaTraceBvh4.primitiveCount&&
                       !refitPhysicsLumaTraceBvh4(scene,snapshot->lumaTraceBvh4,bvh4Order))return false;
                    scene.markGpuGeometryChanged();
                    return true;
                }));
            updatePhysicsPanel();
            return;
        }
        if(atTarget&&allMotorsStoppedAtLimit){
            physicsTimer_.stop();
            updatePhysicsPanel();
            statusBar()->showMessage(physicsTargetOpen_
                ?QStringLiteral("Butée d’ouverture atteinte; moteurs coupés.")
                :QStringLiteral("Butée de fermeture atteinte; moteurs coupés."),5000);
        }else
            updatePhysicsPanel();
    }
    void frameTick(){
        if(!exploring_||!runtime_||!freeCameraActive_)return;
        advanceExplorationFrame(std::min(0.08f,float(motionClock_.restart())/1000.f));
    }
    void advanceExplorationFrame(float dt){
        const float nextScope=cse::scope::advance(scopeBlend_,rightMouseHeld_,dt);
        if(nextScope!=scopeBlend_){
            scopeBlend_=nextScope;
            freeCamera_.fov=cse::scope::effectiveFov(scopeBaseFov_,scopeBlend_);
            canvas_->setScopeOverlay(scopeBlend_);
            updateCameraHud();
        }
        V forward{std::sin(yaw_)*std::cos(pitch_),std::sin(pitch_),
                  -std::cos(yaw_)*std::cos(pitch_)};
        V horizontal=norm(V{forward.x,0,forward.z});
        V right=norm(cross(horizontal,V{0,1,0}));
        V move{};
        if(keysDown_.contains(Qt::Key_Z)||keysDown_.contains(Qt::Key_W)||keysDown_.contains(Qt::Key_Up))move=move+horizontal;
        if(keysDown_.contains(Qt::Key_S)||keysDown_.contains(Qt::Key_Down))move=move-horizontal;
        if(keysDown_.contains(Qt::Key_D)||keysDown_.contains(Qt::Key_Right))move=move+right;
        if(keysDown_.contains(Qt::Key_Q)||keysDown_.contains(Qt::Key_A)||keysDown_.contains(Qt::Key_Left))move=move-right;
        const bool mouseRecentlyMoved=lastMouseLookMotion_.isValid()&&
            lastMouseLookMotion_.elapsed()<180;
        const bool moving=length(move)>.01f||poolLadderMotion_.active();
        // The scoped sight remains fully sharp. On stopping, raster returns
        // to full resolution within 180ms, without any temporal reprojection.
        setMotionResolution((moving||mouseRecentlyMoved)&&
            !rightMouseHeld_&&scopeBlend_<.05f);
        if(walkingModeBox_&&walkingModeBox_->isChecked()){
            // A recalled anomaly camera can be above a floor or behind a wall.
            // Keep its precise eye position until the user actually navigates.
            // Never reuse stale feet from before camera teleportation.
            const bool wantsCrouch=keysDown_.contains(Qt::Key_Control);
            if(walkingCollisionSyncPending_ && length(move)<=.01f && !wantsCrouch && !jumpRequested_){
                if(!watcher_.isRunning()){requestRender();}else prepareLt2NextPose();
                return;
            }
            if(walkingCollisionSyncPending_){
                walk::spawn(runtime_->renderScene,freeCamera_.eye,walkingState_);
                freeCamera_.eye=walk::eye(walkingState_);
                walkingCollisionSyncPending_=false;
                updateLook();
            }
            if(poolLadderMotion_.active()){
                jumpRequested_=false;
                const bool climbing=poolLadderMotion_.up;
                const auto p=poolLadderMotion_.advance(dt);
                walkingState_.feet={p.x,p.y,p.z};
                freeCamera_.eye=walk::eye(walkingState_);
                updateLook();
                if(!poolLadderMotion_.active() && climbing){
                    // Re-establish dry ground contact after climbing over coping.
                    const V eye=walk::eye(walkingState_);
                    walk::spawn(runtime_->renderScene,eye,walkingState_);
                    freeCamera_.eye=walk::eye(walkingState_);
                    updateLook();
                }
                if(!watcher_.isRunning()){requestRender();}else prepareLt2NextPose();
                return;
            }
            const V currentFeet=walkingState_.feet;
            if(scenePath_.contains(QStringLiteral("benchmark-civic"),Qt::CaseInsensitive) &&
               cse::pool_ladder::inWater({currentFeet.x,currentFeet.y,currentFeet.z})){
                jumpRequested_=false;
                const float speed=cse::exploration::speedMetersPerSecond(false)*.55f;
                const V horizontalMotion=length(move)>.01f?norm(move)*(dt*speed):V{};
                const auto p=cse::pool_ladder::walkInWater(
                    {currentFeet.x,currentFeet.y,currentFeet.z},horizontalMotion.x,horizontalMotion.z);
                walkingState_.feet={p.x,p.y,p.z};
                freeCamera_.eye=walk::eye(walkingState_);
                updateLook();
                if(!watcher_.isRunning()){requestRender();}else prepareLt2NextPose();
                return;
            }
            walk::setCrouched(runtime_->renderScene,walkingState_,wantsCrouch);
            if(jumpRequested_){
                walk::jump(walkingState_);
                jumpRequested_=false;
            }
            // Geometry supplies floor height, stairs, slopes, gravity and landing.
            const float speed=cse::exploration::speedMetersPerSecond(
                keysDown_.contains(Qt::Key_Shift));
            const V displacement=length(move)>.01f?norm(move)*(dt*speed):V{};
            const V oldEye=freeCamera_.eye;
            const walk::State beforeStep=walkingState_;
            walk::advance(runtime_->renderScene,walkingState_,displacement,dt);
            // The water volume is reached ONLY through the actual ladder
            // interaction. Don't let numerical walker tunnelling bypass the
            // tiled coping (a V17.437 user-found regression).
            if(scenePath_.contains(QStringLiteral("benchmark-civic"),Qt::CaseInsensitive)
                && beforeStep.feet.y<1.0f && walkingState_.feet.y<1.0f){
                const auto dry=[](const V& feet){
                    return !(std::abs(feet.x)<24.92f &&
                        feet.z>-44.45f && feet.z<-19.55f);
                };
                if(dry(beforeStep.feet)&&!dry(walkingState_.feet))
                    walkingState_=beforeStep;
            }
            freeCamera_.eye=walk::eye(walkingState_);
            if(length(freeCamera_.eye-oldEye)>.00001f)updateLook();
        }else{
            if(keysDown_.contains(Qt::Key_Space))move.y+=1.f;
            if(keysDown_.contains(Qt::Key_Control))move.y-=1.f;
            if(length(move)>.01f){
                freeCamera_.eye=freeCamera_.eye+norm(move)*(dt*cse::exploration::speedMetersPerSecond(keysDown_.contains(Qt::Key_Shift)));
                updateLook();
            }
        }
        // Avoid queued stale frames. CPU draw/readback is still a V17-1
        // limitation and cannot yet guarantee the 25 ms target.
        if(!watcher_.isRunning()){requestRender();}else prepareLt2NextPose();
    }
    static bool supportsExplorationBackend(int index){
        // HLSL compute is available for slower full-quality camera exploration
        // through the existing QImage output. V17 raster remains the fast path.
        return index==1||index==4||index==5||index==6||index==7;
    }
protected:
    void closeEvent(QCloseEvent* event) override {
        // A synchronous D3D11 Map/readback cannot be forcibly cancelled.
        // Keep the UI visible while a worker is winding down instead of
        // leaving a hidden "zombie" process in Task Manager.
        if(watcher_.isRunning()||loadWatcher_.isRunning()||physicsGeometryWatcher_.isRunning()){
            closingRequested_=true;
            stopExploration();
            renderSerial_->fetch_add(1);
            statusBar()->showMessage(QStringLiteral(
                "Fermeture demandée : fin du calcul en cours… "
                "Si le pilote GPU est bloqué, utilisez le Gestionnaire des tâches."));
            event->ignore();
            return;
        }
        // The controls window owns the application lifetime. Closing it must
        // not leave any independent renderer window keeping Qt alive.
        for(auto* view:backendWindows_)if(view)view->hide();
        QMainWindow::closeEvent(event);
    }
    bool event(QEvent* e) override {
        if(e->type()==QEvent::WindowActivate&&exploring_){
            QTimer::singleShot(0,this,[this]{
                if(exploring_&&!closingRequested_)captureMouseLook();
            });
        }
        if(e->type()==QEvent::WindowDeactivate){
            // Output views are separate top-level windows. Give Qt one event
            // turn to activate the renderer before treating this as Alt+Tab.
            QTimer::singleShot(0,this,[this]{
                if(!isActiveWindow()&&(!canvas_||!canvas_->isActiveWindow())){
                    releaseMouseLook();
                    rightMouseHeld_=false;
                }
            });
        }
        return QMainWindow::event(e);
    }
    bool eventFilter(QObject* watched,QEvent* event) override{
        // Direct-render mode uses a separate top-level HWND. Its focus can move
        // between the Qt shell and renderer, and Qt also treats Tab as focus
        // traversal. Catch it at QApplication level while exploration is active.
        if(watched==canvas_&&event->type()==QEvent::KeyPress){
            auto* key=static_cast<QKeyEvent*>(event);
            if(key->key()==Qt::Key_O&&key->modifiers()==Qt::NoModifier){
                if(!key->isAutoRepeat()){
                    if(sceneScripts_.loaded()&&sceneScripts_.enabled())sceneScripts_.postInputKeyO();
                    else toggleVerriere();
                }
                key->accept();return true;
            }
        }
        if(exploring_ && (event->type()==QEvent::KeyPress ||
                          event->type()==QEvent::KeyRelease)){
            auto* key=static_cast<QKeyEvent*>(event);
            if(key->key()==Qt::Key_F1 && key->modifiers()==Qt::NoModifier){
                if(event->type()==QEvent::KeyPress&&!key->isAutoRepeat())toggleSnailVision();
                key->accept();return true;
            }
            if(isPipboyKey(key)){
                key->accept();
                const bool dashboardVisible=diagnosticsDashboard_ &&
                                            diagnosticsDashboard_->isVisible();
                if(dashboardVisible){
                    // Ignore auto-repeat so holding Tab to open the panel does
                    // not immediately close it on the next repeated key event.
                    if(!key->isAutoRepeat() && event->type()==QEvent::KeyPress)
                        closeDiagnosticsDashboard();
                    return true;
                }
                if(event->type()==QEvent::KeyPress)beginTabPress(key);
                else endTabPress(key);
                return true;
            }
        }
        if(watched==canvas_&&(event->type()==QEvent::Move||event->type()==QEvent::Resize||event->type()==QEvent::Hide||event->type()==QEvent::WindowStateChange)){
            if(nativeSnailOverlay_&&event->type()==QEvent::Hide)nativeSnailOverlay_->hide();
            else if(nativeSnailOverlay_)QTimer::singleShot(0,this,[this]{positionSnailOverlay();});
        }
        if(watched==canvas_&&event->type()==QEvent::WindowActivate&&exploring_)
            QTimer::singleShot(0,this,[this]{if(exploring_)captureMouseLook();});
        if(watched==canvas_&&event->type()==QEvent::Resize&&wristPanel_&&wristPanel_->isVisible())
            QTimer::singleShot(0,this,[this]{positionWristPanel();});
        if(watched==canvas_ && event->type()==QEvent::Resize &&
           nativeDirectSelected() && runtime_ && !sceneLoading_){
            // The backend's private swapchain must follow its top-level HWND.
            // Defer until Qt finishes the native resize transaction.
            QTimer::singleShot(0,this,[this]{
                if(nativeDirectSelected()&&!closingRequested_)requestRender();
            });
        }
        if(watched==canvas_ && exploring_){
            if(event->type()==QEvent::KeyPress || event->type()==QEvent::KeyRelease){
                auto* key=static_cast<QKeyEvent*>(event);
                if(key->key()==Qt::Key_Tab || key->key()==Qt::Key_Less){
                    if(event->type()==QEvent::KeyPress)beginTabPress(key);
                    else endTabPress(key);
                    key->accept();
                    return true;
                }
            }
            if(event->type()==QEvent::KeyPress || event->type()==QEvent::KeyRelease){
                if(event->type()==QEvent::KeyPress)
                    keyPressEvent(static_cast<QKeyEvent*>(event));
                else keyReleaseEvent(static_cast<QKeyEvent*>(event));
                return true;
            }
            if(event->type()==QEvent::MouseButtonPress){
                auto* e=static_cast<QMouseEvent*>(event);
                if(!mouseCaptured_)captureMouseLook();
                if(e->button()==Qt::RightButton){
                    rightMouseHeld_=true;
                    focusRenderViewport();
                    return true;
                }
                if(e->button()==Qt::LeftButton){
                    leftMouseHeld_=true;
                    focusRenderViewport();
                    return true;
                }
            }
            if(event->type()==QEvent::MouseButtonRelease){
                auto* e=static_cast<QMouseEvent*>(event);
                if(e->button()==Qt::RightButton){rightMouseHeld_=false;return true;}
                if(e->button()==Qt::LeftButton){leftMouseHeld_=false;return true;}
            }
            if(event->type()==QEvent::MouseMove && mouseCaptured_){
                auto* e=static_cast<QMouseEvent*>(event);
                const QPoint center=canvas_->rect().center();
                const QPoint delta=e->pos()-center;
                // Qt generates a synthetic move when the cursor is recentered.
                // Ignore it. No click is required to look around.
                if(delta.isNull())return true;
                const float dx=clampf(float(delta.x()),-160.f,160.f);
                const float dy=clampf(float(delta.y()),-160.f,160.f);
                const float sensitivity=.005f*cse::scope::mouseSensitivity(scopeBlend_);
                yaw_+=dx*sensitivity;
                pitch_=clampf(pitch_-dy*sensitivity,-1.48f,1.48f);
                lastMouseLookMotion_.restart();
                updateLook();
                QCursor::setPos(canvas_->mapToGlobal(center));
                return true;
            }
        }
        return QMainWindow::eventFilter(watched,event);
    }
    void toggleSnailVision(){
        if(!snailVision_&&!escargotSelected()){
            statusBar()->showMessage(QStringLiteral("Snail Vision : activez Z Escargot (F8)."),4000);return;
        }
        snailVision_=!snailVision_;
        // F1 must never change presentation mode, native HWND, focus or scene generation.
        if(!snailVision_&&nativeSnailOverlay_)nativeSnailOverlay_->hide();
        requestRender();
        statusBar()->showMessage(snailVision_?QStringLiteral("Snail Vision activé"):QStringLiteral("Snail Vision désactivé"),4000);
    }
    void keyPressEvent(QKeyEvent* e) override{
        if(e->key()==Qt::Key_O&&e->modifiers()==Qt::NoModifier){
            if(!e->isAutoRepeat()){
                if(sceneScripts_.loaded()&&sceneScripts_.enabled())sceneScripts_.postInputKeyO();
                else toggleVerriere();
            }
            e->accept();return;
        }
        if(e->key()==Qt::Key_F1&&e->modifiers()==Qt::NoModifier){
            if(!e->isAutoRepeat())toggleSnailVision();e->accept();return;
        }
        if(e->key()==Qt::Key_F8 && escargotBox_ && escargotBox_->isEnabled()){
            if(!e->isAutoRepeat())escargotBox_->setChecked(!escargotBox_->isChecked());
            e->accept();return;
        }
        if(e->key()==Qt::Key_F11 && immersiveAction_){
            immersiveAction_->setChecked(!immersiveAction_->isChecked());
            e->accept();return;
        }
        if(exploring_){
            if(e->key()==Qt::Key_Escape){
                stopExploration();
                if(immersiveAction_&&immersiveAction_->isChecked())
                    immersiveAction_->setChecked(false);
                e->accept();return;
            }
            if(isPipboyKey(e)){
                beginTabPress(e);
                e->accept();return;
            }
            if(e->key()==Qt::Key_E && !e->isAutoRepeat() &&
               walkingModeBox_ && walkingModeBox_->isChecked() &&
               scenePath_.contains(QStringLiteral("benchmark-civic"),Qt::CaseInsensitive)){
                if(walkingCollisionSyncPending_&&runtime_){
                    walk::spawn(runtime_->renderScene,freeCamera_.eye,walkingState_);
                    freeCamera_.eye=walk::eye(walkingState_);
                    walkingCollisionSyncPending_=false;
                    updateLook();
                }
                const V feet=walkingState_.feet;
                if(poolLadderMotion_.begin({feet.x,feet.y,feet.z})){
                    keysDown_.clear();
                    statusBar()->showMessage(poolLadderMotion_.up
                        ?QStringLiteral("Piscine : montée de l'échelle en cours…")
                        :QStringLiteral("Piscine : descente de l'échelle en cours…"),3000);
                    e->accept();return;
                }
            }
            if(!e->isAutoRepeat()){
                keysDown_.insert(e->key());
                if(e->key()==Qt::Key_Space && walkingModeBox_ &&
                   walkingModeBox_->isChecked() && !poolLadderMotion_.active())
                    jumpRequested_=true;
                if(e->key()==Qt::Key_Shift)updateExplorationSpeedIndicator();
            }
            e->accept();return;
        }
        QMainWindow::keyPressEvent(e);
    }
    void keyReleaseEvent(QKeyEvent* e) override{
        if(exploring_){
            if(e->key()==Qt::Key_Tab || e->key()==Qt::Key_Less){endTabPress(e);e->accept();return;}
            if(!e->isAutoRepeat()){keysDown_.remove(e->key());if(e->key()==Qt::Key_Shift)updateExplorationSpeedIndicator();}
            e->accept();return;
        }
        QMainWindow::keyReleaseEvent(e);
    }
private:
    QToolBar* camerasToolbar_=nullptr;
    QPushButton* renderButton_=nullptr;
    QTreeWidget* sceneTree_=nullptr;
    QTreeWidget* resourceTree_=nullptr;
    QComboBox* cameraBox_=nullptr;
    QVector<QAction*> quickCameraActions_;
    QComboBox* backendBox_=nullptr;
    QComboBox* ltProfileBox_=nullptr;
    QComboBox* qualityBox_=nullptr;
    QComboBox* rasterPresetBox_=nullptr;
    QComboBox* rasterMsaaBox_=nullptr;
    QLabel* vulkanQualityNote_=nullptr;
    QComboBox* rasterAnisoBox_=nullptr;
    QComboBox* rasterLodBox_=nullptr;
    QCheckBox* rasterCullBox_=nullptr;
    QCheckBox* rasterDynamicLodBox_=nullptr;
    QComboBox* giSamples_=nullptr;
    QComboBox* giBounces_=nullptr;
    QComboBox* computeGiProfileBox_=nullptr;
    QCheckBox* progressiveGi_=nullptr;
    QCheckBox* denoiseGi_=nullptr;
    QCheckBox* edgeAa_=nullptr;
    QSlider* azimuth_=nullptr;
    QDoubleSpinBox* sunHour_=nullptr;
    QCheckBox* cloudAnimationBox_=nullptr;
    bool lumaTraceCloudDefaultApplied_=false;
    QCheckBox* dayNightCycleBox_=nullptr;
    QCheckBox* exteriorLightsBox_=nullptr;
    QCheckBox* hybridLightBox_=nullptr;
    QCheckBox* filmicToneBox_=nullptr;
    QCheckBox* colorEnergyBox_=nullptr;
    QDoubleSpinBox* colorExposureBox_=nullptr;
    QPushButton* bakeGiButton_=nullptr;
    QProcess* bakeGiProcess_=nullptr;
    QString bakingScenePath_;
    QDoubleSpinBox* roughness_=nullptr;
    QDoubleSpinBox* metallic_=nullptr;
    QLabel* materialLabel_=nullptr;
    QLabel* renderTimeLabel_=nullptr;
    QFutureWatcher<Result> watcher_;
    QTimer renderWaitNotice_;
    uint64_t renderWaitToken_=0;
    QString renderWaitBackend_;
    QThreadPool renderPool_;
    QString lt2BenchOutput_,lt2BenchError_;
    QSize lt2ProfileSize_;
    int lt2ProfileMsaa_=0;
    QElapsedTimer lt2BenchClock_;
    QJsonArray lt2BenchRows_;
    int lt2BenchPhase_=-1,lt2BenchFramesInPhase_=0;
    qint64 lt2BenchLastFrameMs_=-1;
    v16::CameraPreset lt2BenchBase_{};
    cse::lt2::CameraPreparation lt2Preparation_;
    std::shared_ptr<m3d::lt2::Exchange> lt2VisibilityExchange_=std::make_shared<m3d::lt2::Exchange>();
    bool lt2EscargotPreference_=true,lt25EscargotPreference_=true;
    bool dx11EscargotPreference_=true,vulkan008cEscargotPreference_=false;
    QFutureWatcher<SceneLoadOutcome> loadWatcher_;
    QLabel* sceneLoadLabel_=nullptr;
    QProgressBar* sceneLoadProgress_=nullptr;
    QElapsedTimer firstImageClock_,applicationStartupClock_;
    bool firstApplicationFrame_=true;
    QTimer startupProgressTimer_;
    QString startupStage_;
    bool firstImagePending_=false;
    void refreshStartupProgress(){
        if(!firstImagePending_||!firstImageClock_.isValid())return;
        const QString elapsed=QString::number(firstImageClock_.elapsed()/1000.0,'f',1);
        sceneLoadLabel_->setText(QStringLiteral("%1 — %2 s").arg(startupStage_,elapsed));
    }
    void finishStartupProgress(const QString& result){
        if(!firstImagePending_)return;
        qInfo().noquote()<<"[WARP startup]"<<result<<"total_scene_to_first_frame_ms="<<firstImageClock_.elapsed();
        firstImagePending_=false;
        startupProgressTimer_.stop();
        sceneLoadLabel_->hide();
        sceneLoadProgress_->hide();
    }
    bool sceneLoading_=false;
    uint64_t sceneLoadGeneration_=0;
    QString queuedScenePath_;
    QString startupFallbackPath_;
    QString profileRoot_,commonScenePath_,emergencyScenePath_,requestedProfile_,profileNotice_;
    cse::scene_profiles::Remote* profileRemote_=nullptr;
    quint64 profileRequest_=0;
    bool profileResolving_=false,profileUnavailable_=false;
    bool profileViewRestorePending_=false;
    v16::CameraPreset profileCameraPose_;
    float profileSolarHour_=14.75f;
    void preserveProfileViewForBackend(int index){
        if(profileRoot_.isEmpty()||!runtime_||runtime_->cameras.isEmpty()||
           cse::scene_profiles::profileForBackend(index)==requestedProfile_||
           profileViewRestorePending_)return;
        profileCameraPose_=activeCameraPose();
        profileSolarHour_=dayNightCycleBox_&&dayNightCycleBox_->isChecked()&&dayNightClock_.isValid()
            ?float(cse::weather::cycleHour(dayNightOriginHour_,
                 double(dayNightClock_.elapsed())/1000.0,runtime_->solarPolicy.cycleSeconds))
            :float(sunHour_?sunHour_->value():runtime_->daylightHour);
        profileViewRestorePending_=true;
    }
    void resolveBackendScene(int index){
        if(profileRoot_.isEmpty()||closingRequested_)return;
        const QString profile=cse::scene_profiles::profileForBackend(index);
        if(profile==requestedProfile_&&!profileUnavailable_&&(sceneLoading_||runtime_)){
            if(!sceneLoading_&&!profileResolving_)requestRender();return;
        }
        requestedProfile_=profile;profileNotice_.clear();profileUnavailable_=false;
        const quint64 token=++profileRequest_;
        profileResolving_=true;
        if(exploring_)stopExploration();
        renderSerial_->fetch_add(1);++sceneLoadGeneration_;queuedScenePath_.clear();pending_=false;
        sceneLoading_=true;
        cameraBox_->setEnabled(false);if(explorationButton_)explorationButton_->setEnabled(false);
        if(profile==QStringLiteral("nru")){
            profileResolving_=false;
            const QString dedicated=cse::scene_profiles::nruScene(profileRoot_);
            if(!dedicated.isEmpty()){openScene(dedicated);return;}
            profileUnavailable_=true;sceneLoading_=false;finishStartupProgress(QStringLiteral("nru_unavailable"));
            const QString msg=QStringLiteral("NRU : aucune scène image compatible installée/publiée. MASTER interdite.");
            canvas_->setNativePresentation(false);canvas_->setImage({});canvas_->setPlaceholder(msg);
            statusBar()->showMessage(msg);if(sceneRevisionLabel_)sceneRevisionLabel_->setText(QStringLiteral("NRU indisponible"));
            return;
        }
        const QString master=cse::scene_profiles::best(profileRoot_,QStringLiteral("master"),commonScenePath_);
        const QString local=cse::scene_profiles::best(profileRoot_,profile,commonScenePath_);
        if(!profileRemote_)profileRemote_=new cse::scene_profiles::Remote(this);
        statusBar()->showMessage(QStringLiteral("Scène %1 : vérification de la publication…").arg(profile));
        firstImageClock_.start();firstImagePending_=true;startupStage_=QStringLiteral("Vérification / téléchargement du profil");
        sceneLoadProgress_->setRange(0,0);refreshStartupProgress();startupProgressTimer_.start();sceneLoadProgress_->show();sceneLoadLabel_->show();
        profileRemote_->resolve(profile,local,[this,token,profile,master](QString selected,QString note){
            if(token!=profileRequest_||closingRequested_||profileRoot_.isEmpty())return;
            profileResolving_=false;
            if(selected.isEmpty()&&!master.isEmpty()){
                selected=master;profileNotice_=QStringLiteral("%1 indisponible — MASTER locale de secours").arg(profile.toUpper());
            }else if(!note.isEmpty())profileNotice_=note;
            if(selected.isEmpty()){
                profileUnavailable_=true;sceneLoading_=false;finishStartupProgress(QStringLiteral("profile_unavailable"));
                const QString msg=QStringLiteral("Aucune scène %1 ni MASTER compatible : %2").arg(profile,note);
                canvas_->setNativePresentation(false);canvas_->setImage({});canvas_->setPlaceholder(msg);
                statusBar()->showMessage(msg);if(sceneRevisionLabel_)sceneRevisionLabel_->setText(QStringLiteral("Scène indisponible"));
                return;
            }
            const QString fallback=selected==master?QString{}:master;
            openScene(selected,fallback);
        });
    }
    void leaveManagedProfiles(){++profileRequest_;profileRoot_.clear();requestedProfile_.clear();profileNotice_.clear();profileResolving_=false;profileUnavailable_=false;}
    QString zReflectHud_,lastZReflectLog_;
    std::shared_ptr<std::atomic<uint64_t>> renderSerial_=std::make_shared<std::atomic<uint64_t>>(0);
    std::shared_ptr<v16::Runtime> runtime_;
    std::shared_ptr<const v16::SceneDatabase> sceneDatabase_;
    // The sun and scene geometry do not change when navigating cameras.
    // Reuse an identical shadow map across CPU renders of the same runtime.
    std::shared_ptr<cse::v17render::CpuShadowCache> cpuShadows_=
        std::make_shared<cse::v17render::CpuShadowCache>();
    bool pending_=false, updatingControls_=false, closingRequested_=false;
    QElapsedTimer pacingClock_;
    qint64 lastPresentMs_=-1;
    double lastCompletedRenderMs_=0.0;
    uint64_t pacingRejected_=0, pacingQueued_=0;
    static constexpr int pacingCapacity_=5000;
    cse::pacing::History pacingSamples_{pacingCapacity_};
    int selectedMaterial_=-1;
    QString scenePath_;
    QString materialsPath_;
    int currentAnomaly_=-1;
    v16::CameraPreset beforeAnomalyCamera_{};
    bool hasBeforeAnomalyCamera_=false;
    QLabel* anomalyPanelLabel_=nullptr;
    QLabel* sceneRevisionLabel_=nullptr;
    QLabel* systemMemoryLabel_=nullptr;
    QProgressBar* systemMemoryBar_=nullptr;
    QTimer* memoryRefreshTimer_=nullptr;
    cse::diagnostics::Dashboard* diagnosticsDashboard_=nullptr;
    QTimer* diagnosticsRefreshTimer_=nullptr;
    QTimer* tabHoldTimer_=nullptr;
    cse::diagnostics::WristPanel* wristPanel_=nullptr;
    bool tabPressed_=false;
    bool dashboardRenderViewportHidden_=false;
    QString sceneRevision_;
    V17SceneUpdateChecker* sceneUpdateChecker_=nullptr;
    QTimer* sceneUpdateTimer_=nullptr;

    void updateMemoryBanner(){
        if(!systemMemoryLabel_||!systemMemoryBar_)return;
        const int percent=systemMemoryLoadPercent();
        if(percent<0){systemMemoryLabel_->setText(QStringLiteral("RAM n/d"));systemMemoryBar_->setValue(0);return;}
        systemMemoryLabel_->setText(QStringLiteral("RAM %1 %").arg(percent));
        systemMemoryBar_->setValue(percent);
    }

    void ensureDiagnosticsWidgets(){
        if(!diagnosticsDashboard_){
            diagnosticsDashboard_=new cse::diagnostics::Dashboard(this);
            diagnosticsDashboard_->setReturnHandler([this]{closeDiagnosticsDashboard();});
            diagnosticsDashboard_->setExitHandler([this]{stopExploration();});
        }
        if(!wristPanel_)wristPanel_=new cse::diagnostics::WristPanel(this);
        if(!diagnosticsRefreshTimer_){
            diagnosticsRefreshTimer_=new QTimer(this);
            diagnosticsRefreshTimer_->setInterval(750);
            connect(diagnosticsRefreshTimer_,&QTimer::timeout,this,
                    [this]{refreshDiagnosticsDashboard();});
        }
    }
    void refreshDiagnosticsDashboard(){
        if(!diagnosticsDashboard_&&!wristPanel_)return;
        cse::diagnostics::DashboardData data;
        data.engineVersion=QStringLiteral("V%1").arg(CSE_WARP_PRODUCT_VERSION);
        data.engineRevision=githubRevision();
        data.sceneName=runtime_?runtime_->title:QString{};
        data.sceneRevision=sceneRevision_;
        data.backend=backendBox_?backendBox_->currentText():QString{};
        data.presentation=canvas_&&canvas_->nativePresentation()
            ?QStringLiteral("GPU direct · swapchain")
            :QStringLiteral("Qt · image de présentation");
        data.renderWidth=canvas_?canvas_->width():0;
        data.renderHeight=canvas_?canvas_->height():0;
        data.fps=fpsFiltered_;
        data.lastRenderMs=lastCompletedRenderMs_;
        data.systemMemoryPercent=systemMemoryLoadPercent();
        data.sceneLoading=sceneLoading_;
        data.exploring=exploring_;
        if(runtime_){
            data.sourceObjects=int(runtime_->objects.size());
            data.triangles=int(runtime_->renderScene.obj.size());
            data.materials=int(runtime_->renderScene.mat.size());
            data.lights=int(runtime_->renderScene.lights.size());
            data.textureResolution=runtime_->textureResolution;
            for(const auto& material:runtime_->renderScene.mat)
                if(material.imageAlbedo)++data.imageTextures;
        }
        if(freeCameraActive_){
            const auto pose=activeCameraPose();
            data.cameraPosition=QStringLiteral("X %1   Y %2   Z %3 m")
                .arg(pose.eye.x,0,'f',2).arg(pose.eye.y,0,'f',2).arg(pose.eye.z,0,'f',2);
        }
        data.solarHour=sunHour_?sunHour_->value():0.0;
        const int backend=backendBox_?backendBox_->currentIndex():-1;
        if(backend>=0&&backend<int(nativeDirectFailed_.size())&&
           nativeDirectFailed_[size_t(backend)]){
            data.diagnosticStatus=QStringLiteral("Échec du swapchain direct");
            data.diagnosticDetail=nativeDirectFailureReason_[size_t(backend)];
        }else if(backend==4||backend==5||backend==6){
            data.diagnosticStatus=QStringLiteral("Aucun échec de présentation signalé");
            data.diagnosticDetail=QStringLiteral(
                "Ce panneau suit les erreurs de présentation native DX11/Vulkan/LumaTrace.");
        }else{
            data.diagnosticStatus=QStringLiteral("Sans swapchain direct");
            data.diagnosticDetail=QStringLiteral(
                "Le backend sélectionné n’utilise pas la présentation native directe.");
        }
        if(diagnosticsDashboard_)diagnosticsDashboard_->setData(data);
        if(wristPanel_&&wristPanel_->isVisible()){
            wristPanel_->setData(data);
            positionWristPanel();
        }
    }
    void positionWristPanel(){
        if(!wristPanel_||!canvas_)return;
        const QPoint topLeft=canvas_->mapToGlobal(QPoint(
            20,std::max(12,canvas_->height()-wristPanel_->height()-20)));
        wristPanel_->move(topLeft);
    }
    void showWristPipboy(){
        if(!exploring_||!canvas_){
            statusBar()->showMessage(QStringLiteral(
                "Le Pip-Boy est disponible pendant l’exploration."),3500);
            return;
        }
        ensureDiagnosticsWidgets();
        if(diagnosticsDashboard_->isVisible()){
            closeDiagnosticsDashboard();
            return;
        }
        if(wristPanel_->isVisible()){
            wristPanel_->hide();
            if(diagnosticsRefreshTimer_)diagnosticsRefreshTimer_->stop();
            return;
        }
        positionWristPanel();
        wristPanel_->show();
        wristPanel_->raise();
        refreshDiagnosticsDashboard();
        diagnosticsRefreshTimer_->start();
    }
    static bool isPipboyKey(const QKeyEvent* event){
        if(!event)return false;
        return event->key()==Qt::Key_Tab || event->key()==Qt::Key_Less ||
               event->text()==QStringLiteral("<") ||
               (event->key()==Qt::Key_Comma &&
                event->modifiers().testFlag(Qt::ShiftModifier));
    }
    void beginTabPress(QKeyEvent* event){
        if(!event||event->isAutoRepeat()||tabPressed_)return;
        tabPressed_=true;
        ensureDiagnosticsWidgets();
        if(!tabHoldTimer_){
            tabHoldTimer_=new QTimer(this);
            tabHoldTimer_->setSingleShot(true);
            tabHoldTimer_->setInterval(550);
            connect(tabHoldTimer_,&QTimer::timeout,this,[this]{
                if(!tabPressed_||!exploring_)return;
                tabPressed_=false;
                openDiagnosticsDashboard();
            });
        }
        tabHoldTimer_->start();
    }
    void endTabPress(QKeyEvent* event){
        if(!event||event->isAutoRepeat()||!tabPressed_)return;
        tabPressed_=false;
        if(tabHoldTimer_)tabHoldTimer_->stop();
        showWristPipboy();
    }
    void closeDiagnosticsDashboard(){
        if(!diagnosticsDashboard_||!diagnosticsDashboard_->isVisible())return;
        diagnosticsDashboard_->hide();
        if(dashboardRenderViewportHidden_&&canvas_){canvas_->show();dashboardRenderViewportHidden_=false;}
        if(exploring_&&!closingRequested_){
            ensureDiagnosticsWidgets();
            positionWristPanel();
            wristPanel_->show();
            wristPanel_->raise();
            refreshDiagnosticsDashboard();
            diagnosticsRefreshTimer_->start();
            QTimer::singleShot(0,this,[this]{
                if(exploring_&&!closingRequested_){
                    focusRenderViewport();
                    captureMouseLook();
                }
            });
        }else if(diagnosticsRefreshTimer_)diagnosticsRefreshTimer_->stop();
    }
    void openDiagnosticsDashboard(){
        if(!exploring_||!canvas_){
            statusBar()->showMessage(QStringLiteral(
                "Le tableau de bord est disponible pendant l’exploration."),4500);
            return;
        }
        ensureDiagnosticsWidgets();
        if(diagnosticsDashboard_->isVisible())return;
        wristPanel_->hide();
        releaseMouseLook();
        // Direct GPU presentation owns a separate native top-level HWND which
        // can stay above Qt windows. Hide only its viewport while the full-screen
        // dashboard is open, then restore it when returning to exploration.
        dashboardRenderViewportHidden_=canvas_->isVisible();
        if(dashboardRenderViewportHidden_){
            canvas_->hide();
#if defined(_WIN32)
            if(canvas_->testAttribute(Qt::WA_WState_Created))
                ShowWindow(reinterpret_cast<HWND>(canvas_->winId()),SW_HIDE);
#endif
        }
        if(QScreen* screen=canvas_->screen()){
            diagnosticsDashboard_->setGeometry(screen->geometry());
        }
        diagnosticsDashboard_->showFullScreen();
        diagnosticsDashboard_->raise();
        diagnosticsDashboard_->activateWindow();
#if defined(_WIN32)
        // The direct renderer may own a native topmost HWND. Force the Qt
        // dashboard above it after the fullscreen transition has completed.
        SetWindowPos(reinterpret_cast<HWND>(diagnosticsDashboard_->winId()),HWND_TOPMOST,
                     0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_SHOWWINDOW);
#endif
        diagnosticsDashboard_->setFocus(Qt::OtherFocusReason);
        refreshDiagnosticsDashboard();
        diagnosticsRefreshTimer_->start();
    }
    void toggleDiagnosticsDashboard(){
        if(diagnosticsDashboard_&&diagnosticsDashboard_->isVisible()){
            closeDiagnosticsDashboard();
            return;
        }
        openDiagnosticsDashboard();
    }

    static bool useDefaultShowcaseProfile(){
        const auto args=QCoreApplication::arguments();
        return qEnvironmentVariable("CSE_WARP_VK_PROFILE_MODE")!=QStringLiteral("1") &&
            qEnvironmentVariable("M3D_V17_LEGACY_STARTUP")!=QStringLiteral("1") &&
            std::none_of(args.cbegin(),args.cend(),[](const QString& a){return a.startsWith(QStringLiteral("--smoke-"));});
    }
    void displayRasterSettings(const RasterQualitySettings& q){
        const QSignalBlocker msaaBlocker(rasterMsaaBox_);
        const QSignalBlocker anisoBlocker(rasterAnisoBox_);
        const QSignalBlocker lodBlocker(rasterLodBox_);
        const QSignalBlocker cullBlocker(rasterCullBox_);
        const QSignalBlocker dynamicBlocker(rasterDynamicLodBox_);
        rasterMsaaBox_->setCurrentIndex(rasterMsaaBox_->findData(int(q.msaaSamples)));
        rasterAnisoBox_->setCurrentIndex(rasterAnisoBox_->findData(int(q.anisotropy)));
        rasterLodBox_->setCurrentIndex(rasterLodBox_->findData(int(q.lodQualityPercent)));
        rasterCullBox_->setChecked(q.frustumCulling);
        rasterDynamicLodBox_->setChecked(q.dynamicLod);
        rasterLodBox_->setEnabled(q.dynamicLod);
    }
    void applyRasterSettings(bool userCustom){
        if(!rasterPresetBox_||!rasterMsaaBox_)return;
        if(userCustom){
            const QSignalBlocker blocker(rasterPresetBox_);
            rasterPresetBox_->setCurrentIndex(4);
        }
        RasterQualitySettings q;
        q.msaaSamples=rasterMsaaBox_->currentData().toUInt();
        q.anisotropy=rasterAnisoBox_->currentData().toUInt();
        q.lodQualityPercent=rasterLodBox_->currentData().toUInt();
        q.frustumCulling=rasterCullBox_->isChecked();
        q.dynamicLod=rasterDynamicLodBox_->isChecked();
        rasterLodBox_->setEnabled(q.dynamicLod);
        std::wstring error;
        if(!setRasterQualitySettings(q,error)){
            statusBar()->showMessage(QString::fromStdWString(error),7000);
            return;
        }
        QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
        settings.setValue(QStringLiteral("Raster/Preset"),rasterPresetBox_->currentIndex());
        settings.setValue(QStringLiteral("Raster/MSAA"),q.msaaSamples);
        settings.setValue(QStringLiteral("Raster/Anisotropy"),q.anisotropy);
        settings.setValue(QStringLiteral("Raster/LODPercent"),q.lodQualityPercent);
        settings.setValue(QStringLiteral("Raster/Culling"),q.frustumCulling);
        settings.setValue(QStringLiteral("Raster/DynamicLOD"),q.dynamicLod);
        cse::runtime_log::write(QStringLiteral("Fonctionnalités"),
            userCustom?cse::runtime_log::Level::Detailed:cse::runtime_log::Level::Deep,
            QStringLiteral("Qualité raster : %1, MSAA %2×, anisotropie %3×, LOD %4 %, culling %5, LOD dynamique %6.")
                .arg(rasterPresetBox_->currentText()).arg(q.msaaSamples).arg(q.anisotropy)
                .arg(q.lodQualityPercent)
                .arg(q.frustumCulling?QStringLiteral("ON"):QStringLiteral("OFF"))
                .arg(q.dynamicLod?QStringLiteral("ON"):QStringLiteral("OFF")));
        if(runtime_&&backendBox_&&
           (backendBox_->currentIndex()==int(cse::v17render::Backend::D3D11Raster)||backendBox_->currentIndex()==int(cse::v17render::Backend::Vulkan)||
            backendBox_->currentIndex()==int(cse::v17render::Backend::LumaTrace)))requestRender();
    }
    void stopRadio(){
        audioTimer_.stop();
        ++radioAttempt_;
        radioStreamPending_=false;
        radioUsingStream_=false;
        if(radioReply_){
            QObject::disconnect(radioReply_,nullptr,this,nullptr);
            radioReply_->abort();
            radioReply_->deleteLater();
            radioReply_=nullptr;
        }
        if(radioPlayer_){
            radioPlayer_->stop();
            radioPlayer_->setSource(QUrl{});
        }
        radioAudio_.stop();
        radioPlaying_=false;
        if(radioToggleButton_)radioToggleButton_->setText(QStringLiteral("Activer la radio"));
        if(radioStatusLabel_)radioStatusLabel_->setText(QStringLiteral("Radio arrêtée"));
    }
    void setRadioVolume(int value){
        const float gain=float(value)/500.f;
        radioAudio_.setVolume(gain);
        if(radioOutput_)radioOutput_->setVolume(gain);
    }
    bool loadSpeakerLayout(){
        const QString path=QDir(QCoreApplication::applicationDirPath()).filePath(
            QStringLiteral("audio/speaker_layout.json"));
        QFile file(path);
        if(!file.open(QIODevice::ReadOnly))return false;
        const auto doc=QJsonDocument::fromJson(file.readAll());
        if(!doc.isObject())return false;
        const QJsonArray sources=doc.object().value(QStringLiteral("loudspeakers")).toArray();
        if(sources.size()!=4)return false;
        for(int i=0;i<4;++i){
            if(!sources[i].isObject())return false;
            const auto obj=sources[i].toObject();
            const auto pos=obj.value(QStringLiteral("position")).toArray();
            const auto front=obj.value(QStringLiteral("front")).toArray();
            if(pos.size()!=3||front.size()!=3)return false;
            for(int axis=0;axis<3;++axis){
                const double p=pos[axis].toDouble(std::numeric_limits<double>::quiet_NaN());
                const double f=front[axis].toDouble(std::numeric_limits<double>::quiet_NaN());
                if(!std::isfinite(p)||!std::isfinite(f))return false;
                radioSpeakers_[i].position[axis]=float(p);
                radioSpeakers_[i].front[axis]=float(f);
            }
        }
        return true;
    }
    void fallbackToLocalRadio(const QString& reason){
        if(!radioStreamPending_&&!radioUsingStream_)return;
        cse::runtime_log::write(QStringLiteral("Réseau"),cse::runtime_log::Level::Essential,
            QStringLiteral("Flux radio indisponible : %1. Bascule vers l’audio local.").arg(reason));
        ++radioAttempt_;
        radioStreamPending_=false;
        radioUsingStream_=false;
        if(radioReply_){
            QObject::disconnect(radioReply_,nullptr,this,nullptr);
            radioReply_->abort();
            radioReply_->deleteLater();
            radioReply_=nullptr;
        }
        if(radioPlayer_){
            radioPlayer_->stop();
            radioPlayer_->setSource(QUrl{});
        }
        const QString path=QDir(QCoreApplication::applicationDirPath()).filePath(
            QStringLiteral("audio/pripyat_radio.wav"));
        if(!QFileInfo::exists(path)||!loadSpeakerLayout()){
            radioPlaying_=false;
            if(radioToggleButton_)radioToggleButton_->setText(QStringLiteral("Activer la radio"));
            if(radioStatusLabel_)radioStatusLabel_->setText(
                QStringLiteral("Flux Internet indisponible (%1) et WAV local absent ou configuration des 4 HP invalide.")
                    .arg(reason));
            return;
        }
        setRadioVolume(radioVolumeSlider_?radioVolumeSlider_->value():65);
        radioPlaying_=radioAudio_.start(path.toStdWString(),radioSpeakers_);
        if(radioPlaying_)audioTimer_.start();
        else audioTimer_.stop();
        if(radioToggleButton_)radioToggleButton_->setText(radioPlaying_
            ?QStringLiteral("Arrêter la radio"):QStringLiteral("Activer la radio"));
        if(radioStatusLabel_)radioStatusLabel_->setText(radioPlaying_
            ?QStringLiteral("Flux Internet indisponible (%1) · lecture du WAV local, spatialisé sur 4 HP.")
                .arg(reason)
            :QStringLiteral("Flux Internet indisponible (%1) · échec de lecture du WAV local.")
                .arg(reason));
    }
    void playRadio(){
        audioTimer_.stop();
        radioAudio_.stop();
        if(!radioNetwork_)radioNetwork_=new QNetworkAccessManager(this);
        if(!radioPlayer_){
            radioPlayer_=new QMediaPlayer(this);
            radioOutput_=new QAudioOutput(this);
            radioPlayer_->setAudioOutput(radioOutput_);
            connect(radioPlayer_,&QMediaPlayer::playbackStateChanged,this,
                [this](QMediaPlayer::PlaybackState state){
                    if(state!=QMediaPlayer::PlayingState||!radioStreamPending_||
                       radioPlayerAttempt_!=radioAttempt_)return;
                    radioStreamPending_=false;
                    radioUsingStream_=true;
                    radioPlaying_=true;
                    cse::runtime_log::write(QStringLiteral("Réseau"),cse::runtime_log::Level::Essential,
                        QStringLiteral("Flux radio Internet actif."));
                    if(radioToggleButton_)radioToggleButton_->setText(QStringLiteral("Arrêter la radio"));
                    if(radioStatusLabel_)radioStatusLabel_->setText(
                        QStringLiteral("Radio soviétique en direct · flux Internet actif."));
                });
            connect(radioPlayer_,&QMediaPlayer::errorOccurred,this,
                [this](QMediaPlayer::Error,const QString& error){
                    if((radioStreamPending_||radioUsingStream_)&&
                       radioPlayerAttempt_==radioAttempt_)
                        fallbackToLocalRadio(error.isEmpty()
                            ?QStringLiteral("erreur de lecture du flux"):error);
                });
        }
        setRadioVolume(radioVolumeSlider_?radioVolumeSlider_->value():65);
        radioStreamPending_=true;
        radioUsingStream_=false;
        radioPlaying_=true;
        if(radioToggleButton_)radioToggleButton_->setText(QStringLiteral("Arrêter la radio"));
        if(radioStatusLabel_)radioStatusLabel_->setText(
            QStringLiteral("Connexion à la radio soviétique en ligne…"));
        const quint64 attempt=++radioAttempt_;
        QNetworkRequest request(QUrl(QStringLiteral(
            "https://www.radioguide.fm/listen/russia/vsesouznoe-radio.m3u")));
        request.setHeader(QNetworkRequest::UserAgentHeader,
            QStringLiteral("CSE-WARP-V17/1.0"));
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
            QNetworkRequest::NoLessSafeRedirectPolicy);
        cse::runtime_log::write(QStringLiteral("Réseau"),cse::runtime_log::Level::Detailed,
            QStringLiteral("GET %1").arg(request.url().toString(QUrl::RemoveQuery)));
        QNetworkReply* reply=radioNetwork_->get(request);
        radioReply_=reply;
        connect(reply,&QNetworkReply::finished,this,[this,attempt,reply]{
            if(radioReply_==reply)radioReply_=nullptr;
            const auto error=reply->error();
            const int httpStatus=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            cse::runtime_log::write(QStringLiteral("Réseau"),
                error==QNetworkReply::NoError?cse::runtime_log::Level::Detailed:cse::runtime_log::Level::Essential,
                QStringLiteral("GET playlist terminé : HTTP %1, %2%3.")
                    .arg(httpStatus).arg(error==QNetworkReply::NoError?QStringLiteral("succès"):QStringLiteral("erreur"))
                    .arg(error==QNetworkReply::NoError?QString():QStringLiteral(" — ")+reply->errorString()));
            const QString payload=QString::fromUtf8(reply->readAll());
            const QUrl playlistUrl=reply->url();
            reply->deleteLater();
            if(attempt!=radioAttempt_||!radioStreamPending_)return;
            if(error!=QNetworkReply::NoError){
                fallbackToLocalRadio(reply->errorString());
                return;
            }
            QUrl streamUrl;
            const auto lines=payload.split(QRegularExpression(QStringLiteral("[\\r\\n]+")),
                                           Qt::SkipEmptyParts);
            for(QString line:lines){
                line=line.trimmed();
                if(line.isEmpty()||line.startsWith(QLatin1Char('#'))||
                   line.startsWith(QLatin1Char('[')))continue;
                const qsizetype equals=line.indexOf(QLatin1Char('='));
                if(equals>0&&line.left(equals).trimmed().startsWith(
                    QStringLiteral("File"),Qt::CaseInsensitive))
                    line=line.mid(equals+1).trimmed();
                QUrl candidate(line);
                if(candidate.isRelative())candidate=playlistUrl.resolved(candidate);
                const QString scheme=candidate.scheme().toLower();
                if(candidate.isValid()&&(scheme==QStringLiteral("http")||
                   scheme==QStringLiteral("https"))){streamUrl=candidate;break;}
            }
            if(streamUrl.isEmpty()){
                fallbackToLocalRadio(QStringLiteral("playlist M3U/PLS illisible"));
                return;
            }
            radioPlayerAttempt_=attempt;
            radioPlayer_->setSource(streamUrl);
            radioPlayer_->play();
        });
        QTimer::singleShot(15000,this,[this,attempt]{
            if(attempt==radioAttempt_&&radioStreamPending_)
                fallbackToLocalRadio(QStringLiteral("délai de connexion dépassé"));
        });
    }
    void refreshRadioForScene(const QString& path){
        stopRadio();
        const QString lower=path.toLower();
        const bool isSquare=lower.contains(QStringLiteral("benchmark-civic"))
            ||lower.contains(QStringLiteral("pripyat"))
            ||lower.contains(QStringLiteral("energetik"));
        if(isSquare&&radioAutoplayEnabled_)playRadio();
    }

    void selectAnomaly(int index){
        if(index<0||index>=int(cse::anomalies::records.size()))return;
        if(!runtime_||runtime_->cameras.isEmpty()){
            QMessageBox::information(this,QStringLiteral("Anomalies"),
                QStringLiteral("Chargez la scene du palais avant de consulter le registre."));
            return;
        }
        if(!scenePath_.contains(QStringLiteral("benchmark-civic"),Qt::CaseInsensitive)){
            QMessageBox::warning(this,QStringLiteral("Anomalies"),
                QStringLiteral("Les positions sont relevees dans le palais benchmark-civic. Ouvrez cette scene avant de les utiliser."));
            return;
        }
        const auto& a=cse::anomalies::records[size_t(index)];
        if(!hasBeforeAnomalyCamera_){
            beforeAnomalyCamera_=activeCameraPose();
            hasBeforeAnomalyCamera_=true;
        }
        currentAnomaly_=index;
        if(a.cameraKnown){
            // Camera recalls preserve a precise reference view. Do not
            // silently disable walking/collisions or overwrite QSettings.
            // Only resynchronize the walking state on the next movement.
            keysDown_.clear();
            poolLadderMotion_={};
            const float yr=a.yaw*PI/180.f;
            const float pr=a.pitch*PI/180.f;
            freeCamera_.eye={a.x,a.y,a.z};
            walkingCollisionSyncPending_=true;
            freeCamera_.fov=a.fov;
            resetScopeForCamera();
            freeCamera_.id=QString::fromLatin1(a.id);
            freeCamera_.name=QString::fromUtf8(a.title);
            yaw_=yr;pitch_=pr;
            freeCameraActive_=true;
            updateLook();
            requestRender();
            canvas_->setFocus();
        }else{
            // ANO-014 has no measured coordinates; keep the current pose.
            // The user can select exterior camera 01 or walk to any paving joint.
            statusBar()->showMessage(QStringLiteral(
                "ANO-014 : pas de coordonnees mesurees. Selectionnez une vue exterieure puis marchez sur les joints."),13000);
        }
        updateAnomalyPanel();
    }
    void updateAnomalyPanel(){
        if(!anomalyPanelLabel_)return;
        if(currentAnomaly_<0){
            anomalyPanelLabel_->setText(QStringLiteral(
                "Choisissez ANO-005 a ANO-014 depuis le menu Anomalies."));
            return;
        }
        const auto& a=cse::anomalies::records[size_t(currentAnomaly_)];
        anomalyPanelLabel_->setText(
            QStringLiteral("%1 - %2\n%3\n%4")
              .arg(QString::fromLatin1(a.id),
                   QString::fromUtf8(a.title),
                   QString::fromUtf8(a.check),
                   a.correctedCandidate?QStringLiteral("Modification codee : a valider")
                                       :QStringLiteral("Anomalie encore ouverte")));
        anomalyPanelLabel_->setWordWrap(true);
        statusBar()->showMessage(
            QStringLiteral("%1 : %2").arg(QString::fromLatin1(a.id),QString::fromUtf8(a.check)),
            12000);
    }
    void saveAnomalyVerdict(const QString& verdict){
        if(currentAnomaly_<0)return;
        const auto& a=cse::anomalies::records[size_t(currentAnomaly_)];
        // Separate file per attempt: do not overwrite the evidence from another
        // version or previous review. No external storage or telemetry.
        const QString root=QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
            +QStringLiteral("/CSE-WARP-Anomalies");
        if(!QDir().mkpath(root)){
            QMessageBox::warning(this,QStringLiteral("Anomalies"),
                QStringLiteral("Impossible de creer le dossier : %1").arg(root));
            return;
        }
        const QString timestamp=QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz"));
        const QString path=root+QStringLiteral("/")
            +QString::fromLatin1(a.id)+QStringLiteral("-V%1-").arg(CSE_WARP_PRODUCT_VERSION)
            +timestamp+QStringLiteral(".json");
        const QJsonObject record{
            {QStringLiteral("format"),QStringLiteral("cse-warp-anomaly-review-v1")},
            {QStringLiteral("version"),QStringLiteral(CSE_WARP_PRODUCT_VERSION)},
            {QStringLiteral("anomalyId"),QString::fromLatin1(a.id)},
            {QStringLiteral("title"),QString::fromUtf8(a.title)},
            {QStringLiteral("expected"),QString::fromUtf8(a.check)},
            {QStringLiteral("verdict"),verdict},
            {QStringLiteral("scene"),QFileInfo(scenePath_).fileName()},
            {QStringLiteral("timestamp"),QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
            {QStringLiteral("referencePoseKnown"),a.cameraKnown},
            {QStringLiteral("camera"),cse::camera_diagnostic::toJson(activeCameraPose())}
        };
        QSaveFile file(path);
        if(!file.open(QIODevice::WriteOnly)||
            file.write(QJsonDocument(record).toJson(QJsonDocument::Indented))<0||
            !file.commit()){
            QMessageBox::warning(this,QStringLiteral("Anomalies"),
               QStringLiteral("Echec d'enregistrement : %1").arg(path));
            return;
        }
        statusBar()->showMessage(QStringLiteral("%1 : verdict %2 sauvegarde : %3")
            .arg(QString::fromLatin1(a.id),verdict,path),14000);
    }
    void returnBeforeAnomaly(){
        if(!hasBeforeAnomalyCamera_)return;
        const auto pose=beforeAnomalyCamera_;
        // Return to the old camera without changing the selected navigation
        // mode or disabling obstacle collisions in saved preferences.
        freeCamera_=pose;
        resetScopeForCamera();
        walkingCollisionSyncPending_=true;
        const V dir=norm(pose.target-pose.eye);
        yaw_=std::atan2(dir.x,-dir.z);
        pitch_=std::asin(clampf(dir.y,-.99f,.99f));
        freeCameraActive_=true;
        hasBeforeAnomalyCamera_=false;
        currentAnomaly_=-1;
        updateAnomalyPanel();
        updateCameraHud();
        requestRender();
        canvas_->setFocus();
    }

    void createTelemetryMenu(){
        auto* telemetryMenu=menuBar()->addMenu(QStringLiteral("Z Telemetry"));
        auto* telemetryEnable=telemetryMenu->addAction(QStringLiteral("Activer la collecte locale et l'envoi a la fermeture"));
        telemetryEnable->setCheckable(true);
        auto startTelemetry=[this]{
            return cse::telemetry::session().start(QJsonObject{
                {"version",QStringLiteral(CSE_WARP_PRODUCT_VERSION)},{"build",QStringLiteral(CSE_WARP_CI_BUILD)},
                {"commit",QStringLiteral(CSE_WARP_GIT_SHA)},{"os",QSysInfo::prettyProductName()},
                {"architecture",QSysInfo::currentCpuArchitecture()},
                {"gpu",gpuAdapterLabel()},{"scene",sceneRevisionLabel_?sceneRevisionLabel_->text():QString()},
                {"telemetry_revision",QStringLiteral(CSE_WARP_TELEMETRY_REVISION)},{"qt",QString::fromLatin1(qVersion())},{"logical_cores",QThread::idealThreadCount()},
                {"lumatrace_cpu",QStringLiteral(CSE_WARP_COMPONENT_LUMATRACE)},{"lumatrace_gpu",QStringLiteral(CSE_WARP_COMPONENT_LUMATRACE_GPU)},
                {"dx11",QStringLiteral(CSE_WARP_COMPONENT_DIRECTX11)},{"vulkan",QStringLiteral(CSE_WARP_COMPONENT_VULKAN)},{"escargot",QStringLiteral(CSE_WARP_COMPONENT_ESCARGOT)}});
        };
        // Opt-in only. Do not collect in CI/smoke without a saved user preference.
        const bool telemetryWanted=!qEnvironmentVariableIsSet("CSE_WARP_LT2_BENCH_OUTPUT")&&cse::telemetry::prefs().value(QStringLiteral("enabled"),false).toBool();
        telemetryEnable->setChecked(telemetryWanted);
        if(telemetryWanted&&!startTelemetry())telemetryEnable->setChecked(false);
        auto* telemetryTick=new QTimer(this);
        connect(telemetryTick,&QTimer::timeout,this,[]{cse::telemetry::session().tick();});
        telemetryTick->start(250);
        connect(telemetryEnable,&QAction::toggled,this,[this,startTelemetry,telemetryEnable](bool on){
            if(on&&!startTelemetry()){
                const QSignalBlocker block(telemetryEnable);telemetryEnable->setChecked(false);
                QMessageBox::warning(this,QStringLiteral("Z Telemetry"),QStringLiteral("Journal indisponible ou utilise par un autre moteur."));return;
            }
            cse::telemetry::prefs().setValue(QStringLiteral("enabled"),on);
            if(!on)cse::telemetry::session().stop();
        });
        auto* telemetryToken=telemetryMenu->addAction(QStringLiteral("Configurer le jeton GitHub…"));
        connect(telemetryToken,&QAction::triggered,this,[this]{
            bool ok=false;const auto token=QInputDialog::getText(this,QStringLiteral("Z Telemetry"),
                QStringLiteral("Jeton limite au depot telemetry (vide pour effacer)"),QLineEdit::Password,QString(),&ok);
            if(!ok)return;
            const bool stored=cse::telemetry::session().setToken(token);
            QMessageBox::information(this,QStringLiteral("Z Telemetry"),stored?QStringLiteral("Identifiant protege enregistre."):QStringLiteral("Identifiant disponible pour cette session uniquement; stockage protege indisponible."));
        });
        auto* telemetryTest=telemetryMenu->addAction(QStringLiteral("Tester la connexion (requete reseau)"));
        connect(telemetryTest,&QAction::triggered,this,[this]{
            if(exploring_||watcher_.isRunning()){QMessageBox::information(this,QStringLiteral("Z Telemetry"),QStringLiteral("Arretez le rendu avant le test."));return;}
            const int code=cse::telemetry::session().test();
            QMessageBox::information(this,QStringLiteral("Z Telemetry"),QStringLiteral("Lecture du depot : HTTP %1 (200 = accessible; ecriture a confirmer a la fermeture)").arg(code));
        });
    }
    void createMenusAndToolbar(){
        auto* file=menuBar()->addMenu(QStringLiteral("Fichier"));
        auto* copyPoseAction=file->addAction(QStringLiteral("Copier la position caméra (JSON)"));
        copyPoseAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+C")));
        connect(copyPoseAction,&QAction::triggered,this,[this]{copyLiveCamera();});
        file->addSeparator();
        auto* open=file->addAction(QStringLiteral("Ouvrir une scène V16 (scene.json)…"));
        connect(open,&QAction::triggered,this,[this]{
            const QString chosen=QFileDialog::getOpenFileName(
                this,QStringLiteral("Scène V16"),QFileInfo(scenePath_).absolutePath(),
                QStringLiteral("Manifeste V16 (scene.json);;JSON (*.json)"));
            if(!chosen.isEmpty()){leaveManagedProfiles();openScene(chosen);}
        });
        auto* benchmarkScenes=file->addMenu(QStringLiteral("Scènes benchmark architecturales"));
        for(const auto& profile:QVector<QPair<QString,QString>>{
            {QStringLiteral("Léger — 20 000 triangles"),QStringLiteral("scene.json")},
            {QStringLiteral("Lourd — 150 000 triangles"),QStringLiteral("scene-lourd.json")},
            {QStringLiteral("Extrême — 500 000+ triangles"),QStringLiteral("scene-extreme.json")}}){
            auto* action=benchmarkScenes->addAction(profile.first);
            const QString sceneFile=profile.second;
            connect(action,&QAction::triggered,this,[this,sceneFile]{
                const QString target=QCoreApplication::applicationDirPath()
                    +QStringLiteral("/benchmark-civic/")+sceneFile;
                if(!QFileInfo::exists(target)){
                    QMessageBox::warning(this,QStringLiteral("Scène benchmark manquante"),
                        QStringLiteral("La scène n'est pas installée : %1").arg(target));
                    return;
                }
                if(sceneFile==QStringLiteral("scene-extreme.json")&&
                    QMessageBox::question(this,QStringLiteral("Profil extrême"),
                        QStringLiteral("Ce niveau contient au moins 500 000 triangles. "
                                       "Il utilise beaucoup de RAM et peut être lent sur Intel HD 620. "
                                       "Charger la scène sans lancer automatiquement son rendu ?"))
                          !=QMessageBox::Yes)return;
                openScene(target);
            });
        }
        benchmarkScenes->menuAction()->setVisible(false);
        auto* saveMaterialsAction=file->addAction(QStringLiteral("Enregistrer les matériaux PBR…"));
        connect(saveMaterialsAction,&QAction::triggered,this,[this]{saveMaterials();});
        auto* save=file->addAction(QStringLiteral("Exporter l'image PNG…"));
        connect(save,&QAction::triggered,this,[this]{
            if(lastImage_.isNull()){QMessageBox::information(this,"PNG","Aucune image calculée.");return;}
            const QString path=QFileDialog::getSaveFileName(this,"Exporter PNG","pavillon01-v16.png","PNG (*.png)");
            if(!path.isEmpty()&&!lastImage_.save(path,"PNG"))
                QMessageBox::warning(this,"PNG","Échec de l'enregistrement.");
        });
        auto* quit=file->addAction(QStringLiteral("Quitter"));
        connect(quit,&QAction::triggered,this,&QWidget::close);

        // One-click camera presets are independent from the detailed settings panel.
        auto* camerasMenu=menuBar()->addMenu(QStringLiteral("Caméras"));
        camerasToolbar_=addToolBar(QStringLiteral("Caméras · 1 à 6"));
        camerasToolbar_->setMovable(false);
        camerasToolbar_->setToolButtonStyle(Qt::ToolButtonTextOnly);
        for(int i=0;i<6;++i){
            auto* action=new QAction(QString::number(i+1),this);
            action->setShortcut(QKeySequence(QString::number(i+1)));
            action->setShortcutContext(Qt::ApplicationShortcut);
            action->setEnabled(false);
            const int index=i;
            connect(action,&QAction::triggered,this,[this,index]{
                if(!runtime_||index>=cameraBox_->count())return;
                const bool changed=cameraBox_->currentIndex()!=index;
                cameraBox_->setCurrentIndex(index);
                azimuth_->setValue(0);
                if(!changed)requestRender();
            });
            quickCameraActions_.append(action);
            camerasToolbar_->addAction(action);
            camerasMenu->addAction(action);
        }
        camerasToolbar_->addSeparator();
        sceneRevisionLabel_=new QLabel(QStringLiteral("Scène —"),camerasToolbar_);
        sceneRevisionLabel_->setMinimumWidth(108);
        sceneRevisionLabel_->setToolTip(QStringLiteral("Révision du manifeste de la scène chargée"));
        camerasToolbar_->addWidget(sceneRevisionLabel_);
        systemMemoryLabel_=new QLabel(QStringLiteral("RAM —"),camerasToolbar_);
        systemMemoryLabel_->setToolTip(QStringLiteral("Charge de la mémoire physique système"));
        camerasToolbar_->addWidget(systemMemoryLabel_);
        systemMemoryBar_=new QProgressBar(camerasToolbar_);
        systemMemoryBar_->setRange(0,100); systemMemoryBar_->setTextVisible(false);
        systemMemoryBar_->setFixedSize(68,12);
        camerasToolbar_->addWidget(systemMemoryBar_);
        memoryRefreshTimer_=new QTimer(this);
        connect(memoryRefreshTimer_,&QTimer::timeout,this,[this]{updateMemoryBanner();});
        memoryRefreshTimer_->start(1500); updateMemoryBanner();
        tabHoldTimer_=new QTimer(this);
        tabHoldTimer_->setSingleShot(true);
        tabHoldTimer_->setInterval(550);
        connect(tabHoldTimer_,&QTimer::timeout,this,[this]{
            if(!tabPressed_||!exploring_)return;
            tabPressed_=false;
            openDiagnosticsDashboard();
        });
        auto* displayMenu=menuBar()->addMenu(QStringLiteral("Affichage"));
        auto* diagnosticsAction=displayMenu->addAction(
            QStringLiteral("Tableau de bord moteur plein écran  ·  maintenir <"));
        connect(diagnosticsAction,&QAction::triggered,this,[this]{toggleDiagnosticsDashboard();});
        // Historical anomaly camera records remain available to regression tests.
        // The obsolete review menu and dock are no longer exposed to users.
        auto* toolsMenu=menuBar()->addMenu(QStringLiteral("Outils"));
        auto* pacingAction=toolsMenu->addAction(QStringLiteral("Exporter benchmark fluidité (CSV + JSON)"));
        connect(pacingAction,&QAction::triggered,this,[this]{exportPacing();});
        auto* benchmarkAction=toolsMenu->addAction(
            QStringLiteral("Benchmark V%1 — performances…").arg(CSE_WARP_PRODUCT_VERSION));
        connect(benchmarkAction,&QAction::triggered,this,[this]{
            if(scenePath_.isEmpty()){
                QMessageBox::information(this,QStringLiteral("Benchmark"),QStringLiteral("Charger une scène avant de lancer le benchmark."));
                return;
            }
            const QString appDir=QCoreApplication::applicationDirPath();
            const QStringList candidates{
                appDir+QStringLiteral("/outils/benchmark/moteur3d_v17_benchui.exe"),
                appDir+QStringLiteral("/tools/benchmark/moteur3d_v17_benchui.exe"),
                appDir+QStringLiteral("/moteur3d_v17_benchui.exe")
            };
            QString path;
            for(const QString& candidate:candidates){
                if(QFileInfo::exists(candidate)){path=candidate;break;}
            }
            if(path.isEmpty()){
                QMessageBox::warning(this,QStringLiteral("Benchmark indisponible"),
                    QStringLiteral("Programme de benchmark introuvable. Chemins vérifiés : %1")
                        .arg(candidates.join(QStringLiteral("\n"))));
                return;
            }
            // The benchmark is another process: the DLL's atomic settings
            // cannot be shared implicitly. Transfer the active Raster quality
            // explicitly so all image/performance comparisons use the exact
            // same MSAA, anisotropy, LOD and culling configuration.
            const auto q=rasterQualitySettings();
            const QStringList arguments{
                scenePath_,
                QStringLiteral("--raster-msaa"),QString::number(q.msaaSamples),
                QStringLiteral("--raster-anisotropy"),QString::number(q.anisotropy),
                QStringLiteral("--raster-lod-percent"),QString::number(q.lodQualityPercent),
                QStringLiteral("--raster-culling"),QString::number(q.frustumCulling?1:0),
                QStringLiteral("--raster-lod-enabled"),QString::number(q.dynamicLod?1:0)
            };
            if(!QProcess::startDetached(path,arguments,QCoreApplication::applicationDirPath()))
                QMessageBox::critical(this,QStringLiteral("Benchmark"),QStringLiteral("Impossible d'ouvrir la fenêtre de benchmark."));
        });
        toolsMenu->menuAction()->setVisible(false);
        createTelemetryMenu();
        auto* helpMenu=menuBar()->addMenu(QStringLiteral("Aide"));
        auto* aboutAction=helpMenu->addAction(
            QStringLiteral("À propos de CSE WARP V%1…").arg(CSE_WARP_PRODUCT_VERSION));
        connect(aboutAction,&QAction::triggered,this,[this]{
            const QString gpu=gpuAdapterLabel();
            const QString revision=githubRevision();
            const QString compileDate=QString::fromLatin1(__DATE__ " " __TIME__);
            const auto quality=rasterQualitySettings();
            const bool zEnabled=cse::v17render::isRaster(backendBox_->currentIndex())
                &&qEnvironmentVariable("M3D_V17_DISABLE_Z_PREPASS")!=QStringLiteral("1")
                &&qEnvironmentVariable("M3D_V17_EXPERIMENT_Z_PREPASS")!=QStringLiteral("0");
            const bool lightEnabled=qEnvironmentVariable("M3D_V17_DISABLE_LIGHT_AABB_CULL")!=QStringLiteral("1")
                &&qEnvironmentVariable("M3D_V17_EXPERIMENT_LIGHT_AABB_CULL")!=QStringLiteral("0");
            const QString backend=backendBox_?backendBox_->currentText():QStringLiteral("indéterminé");
            const QString sceneRevision=sceneRevisionLabel_?sceneRevisionLabel_->text():QStringLiteral("Scène —");
            QString details=QStringLiteral(
                "CSE WARP Beta X / V%1\\n"
                "Révision GitHub : %2\\n"
                "Compilation : %3\\n"
                "Système : %4\\n"
                "Adaptateur principal DXGI : %5\\n"
                "Rendu sélectionné : %6\\n"
                "Qt : %7\\n"
                "MSAA : %8x | Anisotropie : %9x | PBR : %10 px\\n"
                "Z-prepass GPU : %11 | Rejet de volume des lampes : %12\\n"
                "Build GitHub Actions : %13\\nScène : %14\\n"
                "Composants : PBR-%15, CPU-%16, DX11-%17, Vulkan-%18\\n"
                "LumaTrace CPU/BVH4-%19 ; GPU-%20 ; Z Escargot-%21 ; Z Telemetry-%22\n"
                "HUD caméra / export PNG et position caméra JSON : disponibles")
                .arg(CSE_WARP_PRODUCT_VERSION)
                .arg(revision).arg(compileDate).arg(QSysInfo::prettyProductName())
                .arg(gpu).arg(backend).arg(QString::fromLatin1(qVersion()))
                .arg(quality.msaaSamples).arg(quality.anisotropy)
                .arg(textureResolution_).arg(zEnabled?QStringLiteral("ON"):QStringLiteral("OFF"))
                .arg(lightEnabled?QStringLiteral("ON"):QStringLiteral("OFF"))
                .arg(QStringLiteral(CSE_WARP_CI_BUILD)).arg(sceneRevision)
                .arg(QStringLiteral(CSE_WARP_COMPONENT_PBR))
                .arg(QStringLiteral(CSE_WARP_COMPONENT_CPU_LIGHTING))
                .arg(QStringLiteral(CSE_WARP_COMPONENT_DIRECTX11))
                .arg(QStringLiteral(CSE_WARP_COMPONENT_VULKAN))
                .arg(QStringLiteral(CSE_WARP_COMPONENT_LUMATRACE)).arg(QStringLiteral(CSE_WARP_COMPONENT_LUMATRACE_GPU))
                .arg(QStringLiteral(CSE_WARP_COMPONENT_ESCARGOT)).arg(QStringLiteral(CSE_WARP_TELEMETRY_REVISION));
            details+=QStringLiteral("\nLumaTrace2-%1 ; Z MEMORY-%2 ; GPU Analyzer-%3").arg(QStringLiteral(CSE_WARP_COMPONENT_LT2)).arg(QStringLiteral(CSE_WARP_COMPONENT_ZMEMORY)).arg(QStringLiteral(CSE_WARP_COMPONENT_ZGPU));
            details+=QStringLiteral("\nInterface WARP-%1 | Profils-%2 | Cache DXBC-%3 | GENESIS-%4 (laboratoire)").arg(QStringLiteral(CSE_WARP_COMPONENT_UI),QStringLiteral(CSE_WARP_COMPONENT_SCENE_PROFILES),QStringLiteral(CSE_WARP_COMPONENT_SHADER_CACHE),QStringLiteral(CSE_WARP_COMPONENT_GENESIS));
            QMessageBox message(this);
            message.setWindowTitle(QStringLiteral("À propos de CSE WARP V%1").arg(CSE_WARP_PRODUCT_VERSION));
            message.setIcon(QMessageBox::Information);
            message.setTextFormat(Qt::RichText);
            message.setText(QStringLiteral(
                "<h3>CSE WARP Beta X — V%1</h3>"
                "<p><b>Révision :</b> %2<br/><b>Compilation :</b> %3</p>"
                "<p><b>GPU principal (DXGI) :</b> %4<br/><b>Rendu :</b> %5</p>"
                "<p><b>Navigation :</b> HUD position X/Y/Z, cap, inclinaison et FOV.<br/>"
                "<b>Diagnostic architectural :</b> capture PNG + position JSON restaurable.<br/>"
                "<b>Raster :</b> Z-prepass %6, rejet des lumières hors portée %7.</p>"
                "<p><b>Configuration :</b> Qt %8 ; MSAA %9x ; PBR %10 px.</p>"
                "<p><b>Build GitHub Actions :</b> %11<br/><b>Scène :</b> %12</p>"
                "<p><b>Révisions moteur :</b> PBR-%13 ; CPU-%14 ; DX11-%15 ; Vulkan-%16</p>"
                "<p><b>LumaTrace :</b> CPU/BVH4-%17 ; GPU-%18<br/><b>Z Escargot :</b> %19<br/><b>Z Telemetry :</b> %20</p>"
                "<p><b>LT2 :</b> %21 ; <b>Z MEMORY :</b> %22 ; <b>GPU Analyzer :</b> %23</p>"
                "<p><b>Interface WARP :</b> %24 | Profils %25 | Cache DXBC %26 | GENESIS %27 (laboratoire)</p>")
                .arg(CSE_WARP_PRODUCT_VERSION).arg(revision.toHtmlEscaped())
                .arg(compileDate.toHtmlEscaped()).arg(gpu.toHtmlEscaped())
                .arg(backend.toHtmlEscaped())
                .arg(zEnabled?QStringLiteral("ON"):QStringLiteral("OFF"))
                .arg(lightEnabled?QStringLiteral("ON"):QStringLiteral("OFF"))
                .arg(QString::fromLatin1(qVersion()))
                .arg(quality.msaaSamples).arg(textureResolution_)
                .arg(QStringLiteral(CSE_WARP_CI_BUILD)).arg(sceneRevision.toHtmlEscaped())
                .arg(QStringLiteral(CSE_WARP_COMPONENT_PBR))
                .arg(QStringLiteral(CSE_WARP_COMPONENT_CPU_LIGHTING))
                .arg(QStringLiteral(CSE_WARP_COMPONENT_DIRECTX11))
                .arg(QStringLiteral(CSE_WARP_COMPONENT_VULKAN))
                .arg(QStringLiteral(CSE_WARP_COMPONENT_LUMATRACE)).arg(QStringLiteral(CSE_WARP_COMPONENT_LUMATRACE_GPU))
                .arg(QStringLiteral(CSE_WARP_COMPONENT_ESCARGOT)).arg(QStringLiteral(CSE_WARP_TELEMETRY_REVISION))
                .arg(QStringLiteral(CSE_WARP_COMPONENT_LT2)).arg(QStringLiteral(CSE_WARP_COMPONENT_ZMEMORY)).arg(QStringLiteral(CSE_WARP_COMPONENT_ZGPU)).arg(QStringLiteral(CSE_WARP_COMPONENT_UI)).arg(QStringLiteral(CSE_WARP_COMPONENT_SCENE_PROFILES)).arg(QStringLiteral(CSE_WARP_COMPONENT_SHADER_CACHE)).arg(QStringLiteral(CSE_WARP_COMPONENT_GENESIS)));
            auto* copy=message.addButton(QStringLiteral("Copier les informations système"),QMessageBox::ActionRole);
            message.addButton(QMessageBox::Ok);
            message.exec();
            if(message.clickedButton()==copy)QGuiApplication::clipboard()->setText(details);
        });

    }
    void createPhysicsDock(){
        physicsDock_=new QDockWidget(QStringLiteral("Moteur physique"),this);
        physicsDock_->setObjectName(QStringLiteral("v17PhysicsDock"));
        physicsDock_->setFeatures(QDockWidget::DockWidgetMovable|
                                  QDockWidget::DockWidgetFloatable|
                                  QDockWidget::DockWidgetClosable);
        auto* panel=new QWidget(physicsDock_);
        auto* vertical=new QVBoxLayout(panel);
        vertical->setContentsMargins(10,10,10,10);

        vertical->addWidget(new QLabel(QStringLiteral("Simulation logicielle : 1 vantail fixe et 2 coulissants sur rails; aucun matériel réel n’est commandé."),panel));
        physicsSimulationBox_=new QCheckBox(QStringLiteral("Activer la simulation physique"),panel);
        physicsSimulationBox_->setChecked(physicsSimulationEnabled_);
        physicsSimulationBox_->setToolTip(QStringLiteral("Suspend ou reprend le moteur physique de la verrière."));
        vertical->addWidget(physicsSimulationBox_);
        connect(physicsSimulationBox_,&QCheckBox::toggled,this,[this](bool enabled){
            cse::runtime_log::write(QStringLiteral("Physique"),cse::runtime_log::Level::Essential,
                enabled?QStringLiteral("Moteur physique activé."):QStringLiteral("Moteur physique suspendu."));
            setPhysicsSimulationEnabled(enabled);
        });

        physicsWalkingCollisionBox_=new QCheckBox(QStringLiteral("Collisions au sol en mode marche"),panel);
        physicsWalkingCollisionBox_->setToolTip(QStringLiteral("Active les collisions avec le sol, les marches et les obstacles pendant la marche."));
        physicsWalkingCollisionBox_->setChecked(walkingModeBox_&&walkingModeBox_->isChecked());
        vertical->addWidget(physicsWalkingCollisionBox_);
        connect(physicsWalkingCollisionBox_,&QCheckBox::toggled,this,[this](bool enabled){
            cse::runtime_log::write(QStringLiteral("Physique"),cse::runtime_log::Level::Detailed,
                enabled?QStringLiteral("Collisions de marche activées."):QStringLiteral("Collisions de marche désactivées."));
            if(walkingModeBox_)walkingModeBox_->setChecked(enabled);
        });
        if(walkingModeBox_)
            connect(walkingModeBox_,&QCheckBox::toggled,physicsWalkingCollisionBox_,&QCheckBox::setChecked);

        auto* verriereGroup=new QGroupBox(QStringLiteral("Verrière motorisée"),panel);
        auto* verriereLayout=new QVBoxLayout(verriereGroup);
        physicsStatusLabel_=new QLabel(QStringLiteral("Chargement de la scène…"),verriereGroup);
        physicsStatusLabel_->setWordWrap(true);
        verriereLayout->addWidget(physicsStatusLabel_);
        verriereToggleButton_=new QPushButton(QStringLiteral("Ouvrir la verrière (O)"),verriereGroup);
        verriereToggleButton_->setEnabled(false);
        verriereLayout->addWidget(verriereToggleButton_);
        connect(verriereToggleButton_,&QPushButton::clicked,this,[this]{toggleVerriere();});
        vertical->addWidget(verriereGroup);
        auto* scriptsGroup=new QGroupBox(QStringLiteral("Scripts et environnement de scène"),panel);
        auto* scriptsLayout=new QVBoxLayout(scriptsGroup);
        scriptsLayout->addWidget(new QLabel(QStringLiteral(
            "WOS v0.2 — scripts de la scène, exécutés sur leur propre thread."),scriptsGroup));
        sceneScriptsEnabledBox_=new QCheckBox(QStringLiteral("Activer les scripts de scène"),scriptsGroup);
        sceneScriptsEnabledBox_->setEnabled(false);
        scriptsLayout->addWidget(sceneScriptsEnabledBox_);
        sceneScriptsStatusLabel_=new QLabel(QStringLiteral("Aucun bundle WOS trouvé."),scriptsGroup);
        sceneScriptsStatusLabel_->setWordWrap(true);
        scriptsLayout->addWidget(sceneScriptsStatusLabel_);
        connect(sceneScriptsEnabledBox_,&QCheckBox::toggled,this,[this](bool enabled){
            cse::runtime_log::write(QStringLiteral("Scripts"),cse::runtime_log::Level::Essential,
                enabled?QStringLiteral("Scripts de scène activés."):QStringLiteral("Scripts de scène désactivés."));
            sceneScripts_.setEnabled(enabled);
            if(enabled)dayNightTimer_.stop();
            else if(dayNightCycleBox_&&dayNightCycleBox_->isChecked())dayNightTimer_.start();
            if(sceneScriptsStatusLabel_)
                sceneScriptsStatusLabel_->setText(QString::fromStdString(sceneScripts_.status()));
        });
        scriptsLayout->addWidget(new QLabel(QStringLiteral("Heure solaire"),scriptsGroup));
        scriptsLayout->addWidget(sunHour_);
        scriptsLayout->addWidget(dayNightCycleBox_);
        scriptsLayout->addWidget(exteriorLightsBox_);
        vertical->addWidget(scriptsGroup);
        vertical->addWidget(new QLabel(QStringLiteral("Le panneau peut être déplacé ou détaché en glissant son onglet."),panel));
        vertical->addStretch(1);

        physicsDock_->setWidget(panel);
        addDockWidget(Qt::RightDockWidgetArea,physicsDock_);
        if(renderControlsDock_)tabifyDockWidget(renderControlsDock_,physicsDock_);
        physicsDock_->raise();
        updatePhysicsPanel();
    }
    void createSceneExplorerDock(){
        auto* left=new QDockWidget(QStringLiteral("Explorateur de scène"),this);
        sceneExplorerDock_=left;
        auto* tabs=new QTabWidget;
        sceneTree_=new QTreeWidget;
        sceneTree_->setHeaderLabels({QStringLiteral("Hiérarchie"),QStringLiteral("Matériau")});
        resourceTree_=new QTreeWidget;
        resourceTree_->setHeaderLabels({QStringLiteral("Ressource"),QStringLiteral("Origine")});
        tabs->addTab(sceneTree_,QStringLiteral("Objets"));
        tabs->addTab(resourceTree_,QStringLiteral("Ressources"));
        left->setWidget(tabs);
        addDockWidget(Qt::LeftDockWidgetArea,left);
        left->resize(360,720);

    }
    void createRenderSettingsDock(){
        auto* right=new QDockWidget(QStringLiteral("Rendu et matériaux"),this);
        renderControlsDock_=right;
        auto* controls=new QWidget;
        auto* vertical=new QVBoxLayout(controls);
        radioToggleButton_=new QPushButton(QStringLiteral("Activer la radio"),controls);
        radioStatusLabel_=new QLabel(QStringLiteral("Radio arrêtée"),controls);
        radioStatusLabel_->setWordWrap(true);
        vertical->addWidget(new QLabel(QStringLiteral("SON AMBIANT — RADIO UKRAINIENNE"),controls));
        vertical->addWidget(radioToggleButton_);
        vertical->addWidget(radioStatusLabel_);
        radioVolumeSlider_=new QSlider(Qt::Horizontal,controls);
        radioVolumeSlider_->setRange(0,100);
        radioVolumeSlider_->setValue(65);
        radioVolumeSlider_->setToolTip(QStringLiteral("Volume de la radio 3D (0 à 100 %)"));
        vertical->addWidget(new QLabel(QStringLiteral("Volume radio"),controls));
        vertical->addWidget(radioVolumeSlider_);
        connect(radioVolumeSlider_,&QSlider::valueChanged,this,[this](int value){
            setRadioVolume(value);
        });
        connect(radioToggleButton_,&QPushButton::clicked,this,[this]{
            if(radioPlaying_){radioAutoplayEnabled_=false;stopRadio();}
            else{radioAutoplayEnabled_=true;playRadio();}
        });
        auto* form=new QFormLayout;
        cameraBox_=new QComboBox;
        backendBox_=new QComboBox;
        directDisplayBox_=new QCheckBox(QStringLiteral(
            "Affichage GPU direct natif (DX11 / Vulkan / LumaTrace)"));
#ifdef _WIN32
        // Vulkan direct presentation uses an engine-owned Win32 surface on the
        // private top-level HWND, isolated from every other renderer window.
        directDisplayBox_->setCheckState(Qt::Checked);
        directDisplayBox_->setToolTip(QStringLiteral(
            "DX11, Vulkan et LumaTrace présentent dans leur HWND dédié. Décocher pour afficher "
            "le rendu de ce backend via QImage."));
#else
        directDisplayBox_->setChecked(false);
        directDisplayBox_->setEnabled(false);
#endif
        bool spvCompute=false;
#ifdef CSE_WARP_SPV_COMPUTE
        spvCompute=qEnvironmentVariable("CSE_WARP_COMPUTE_SPIRV")==QStringLiteral("1");
#endif
        backendBox_->addItems({
            QStringLiteral("CPU Ray Tracing PBR + GI"),
            spvCompute?QStringLiteral("Vulkan Compute SPIR-V"):QStringLiteral("DirectX 11 Compute"),
            QStringLiteral("CPU GI — profil historique 2 rebonds"),
            QStringLiteral("CPU GI — profil historique 4 rebonds"),
            QStringLiteral("DirectX 11 Raster"),
            QStringLiteral("Vulkan Raster"),
            QStringLiteral("LumaTrace"),
            QStringLiteral("NoRender Ultimate 012 (indisponible)")
        });
        // The row indices are preserved for old settings and telemetry. New
        // requests carry the canonical backend name, independent of UI labels.
        for(const auto& descriptor:cse::v17render::backendCatalog){
            const auto key=descriptor.key;
            backendBox_->setItemData(int(descriptor.id),
                QString::fromLatin1(key.data(),qsizetype(key.size())),Qt::UserRole);
        }
        const int nruIndex=int(cse::v17render::Backend::NoRenderUltimate);
        backendBox_->setItemData(nruIndex,0,Qt::UserRole-1);
        backendBox_->setItemData(nruIndex,QStringLiteral("NRU012 retiré des essais WARP ; successeur en développement séparé."),Qt::ToolTipRole);
#ifndef _WIN32
        if(!spvCompute)backendBox_->setItemData(1,0,Qt::UserRole-1);
        backendBox_->setItemData(4,0,Qt::UserRole-1);
        backendBox_->setItemData(6,0,Qt::UserRole-1);
#endif
#if !M3D_V17_VULKAN_ENABLED
        backendBox_->setItemData(5,0,Qt::UserRole-1);
        backendBox_->setItemData(5,QStringLiteral("Vulkan SDK absent lors de la compilation"),Qt::ToolTipRole);
#endif
#ifdef _WIN32
        // V17.031: LumaTrace showcase by default; explicit legacy/smoke paths stay DX11.
        backendBox_->setCurrentIndex(int(useDefaultShowcaseProfile()?cse::v17render::Backend::LumaTrace:cse::v17render::Backend::D3D11Raster));
#elif M3D_V17_VULKAN_ENABLED
        backendBox_->setCurrentIndex(int(cse::v17render::Backend::Vulkan));
#endif
        const QString sceneProfile=qEnvironmentVariable("CSE_WARP_SCENE_PROFILE");
        if(sceneProfile==QStringLiteral("dx11"))backendBox_->setCurrentIndex(int(cse::v17render::Backend::D3D11Raster));
        else if(sceneProfile==QStringLiteral("vulkan"))backendBox_->setCurrentIndex(int(cse::v17render::Backend::Vulkan));
        else if(sceneProfile==QStringLiteral("lt"))backendBox_->setCurrentIndex(int(cse::v17render::Backend::LumaTrace));
        else if(sceneProfile==QStringLiteral("master"))backendBox_->setCurrentIndex(int(cse::v17render::Backend::Cpu));
        if(qEnvironmentVariable("CSE_WARP_NRU_DX11")==QStringLiteral("1"))backendBox_->setCurrentIndex(int(cse::v17render::Backend::D3D11Raster));
        if(spvCompute)backendBox_->setCurrentIndex(int(cse::v17render::Backend::D3D11Compute));
        // Keep the backend choice visible at 1366px: renderer names
        // previously consumed the entire top toolbar and hid the renderer.
        addToolBarBreak(Qt::TopToolBarArea);
        auto* backendToolbar=addToolBar(QStringLiteral("Moteur"));
        backendToolbar->setMovable(false);
        auto* fastBackend=new QComboBox(backendToolbar);
        fastBackend->setObjectName(QStringLiteral("v17QuickRenderer"));
        fastBackend->setMinimumWidth(220);
        fastBackend->setMaximumWidth(330);
        for(int i=0;i<backendBox_->count();++i){
            fastBackend->addItem(backendBox_->itemText(i));
            fastBackend->setItemData(i,backendBox_->itemData(i,Qt::UserRole),Qt::UserRole);
            fastBackend->setItemData(i,backendBox_->itemData(i,Qt::UserRole-1),
                                    Qt::UserRole-1);
            fastBackend->setItemData(i,backendBox_->itemData(i,Qt::ToolTipRole).isValid()
                ?backendBox_->itemData(i,Qt::ToolTipRole):QVariant(backendBox_->itemText(i)),Qt::ToolTipRole);
        }
        fastBackend->setCurrentIndex(backendBox_->currentIndex());
        backendToolbar->addWidget(fastBackend);
        auto* quickRender=backendToolbar->addAction(QStringLiteral("Actualiser"));
        connect(quickRender,&QAction::triggered,this,[this]{requestRender();});
        connect(fastBackend,qOverload<int>(&QComboBox::currentIndexChanged),
                backendBox_,&QComboBox::setCurrentIndex);
        connect(backendBox_,qOverload<int>(&QComboBox::currentIndexChanged),
                fastBackend,&QComboBox::setCurrentIndex);
        qualityBox_=new QComboBox;
        // Keep native and Full HD side by side. Store explicit width/height
        // instead of deriving them from an index or assuming exact 16:9.
        qualityBox_->addItem(QStringLiteral("Viewport adaptatif — taille de la fenêtre moteur"),QSize());
        qualityBox_->addItem(QStringLiteral("Dell natif 1366 × 768"),QSize(1366,768));
        qualityBox_->addItem(QStringLiteral("Full HD 1920 × 1080"),QSize(1920,1080));
        qualityBox_->addItem(QStringLiteral("QHD 2560 × 1440"),QSize(2560,1440));
        qualityBox_->addItem(QStringLiteral("4K UHD 3840 × 2160"),QSize(3840,2160));
        qualityBox_->setCurrentIndex(0); // Full-panel display by default; Dell 1366x768 remains available.
        giSamples_=new QComboBox;
        for(int n:{4,8,16,32,64,128,256})
            giSamples_->addItem(QStringLiteral("%1 échantillons / pixel").arg(n),n);
        giSamples_->setCurrentIndex(2); // 16 spp default; 128/256 for clean glass/water stills.
        const bool initialGi=cse::v17render::isGi(backendBox_->currentIndex());
        giSamples_->setEnabled(initialGi);
        giBounces_=new QComboBox;
        giBounces_->addItem(QStringLiteral("Automatique (2/4)"),0);
        for(int n=1;n<=8;++n)giBounces_->addItem(QString::number(n),n);
        giBounces_->setEnabled(initialGi);
        computeGiProfileBox_=new QComboBox;
        computeGiProfileBox_->addItem(QStringLiteral("1 — Low Profile — 1 rebond / 1 échantillon"),
                                      int(cse::v17render::ComputeGiProfile::Low));
        computeGiProfileBox_->addItem(QStringLiteral("2 — Premium Profile — 2 rebonds / 2 échantillons"),
                                      int(cse::v17render::ComputeGiProfile::Premium));
        computeGiProfileBox_->addItem(QStringLiteral("3 — HighEnd Profile — 3 rebonds / 4 échantillons"),
                                      int(cse::v17render::ComputeGiProfile::HighEnd));
        computeGiProfileBox_->setToolTip(QStringLiteral(
            "Profil du moteur GPU D3D11 Compute. Les rebonds sont calculés dans le shader; "
            "le GI adaptatif réduit leur coût à l’écran et repasse en pleine résolution si le GPU ne le permet pas."));
        QSettings computeProfileSettings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
        computeGiProfileBox_->setCurrentIndex(std::clamp(
            computeProfileSettings.value(QStringLiteral("Compute/GIProfile"),1).toInt(),0,2));
        computeGiProfileBox_->setEnabled(backendBox_->currentIndex()==
                                          int(cse::v17render::Backend::D3D11Compute));
        progressiveGi_=new QCheckBox(QStringLiteral("GI progressive (afficher les passes)"));
        progressiveGi_->setChecked(true);
        progressiveGi_->setEnabled(initialGi);
        denoiseGi_=new QCheckBox(QStringLiteral("Débruitage GI bilatéral (optionnel)"));
        denoiseGi_->setChecked(true);
        denoiseGi_->setEnabled(initialGi);
        sunHour_=new QDoubleSpinBox;
        sunHour_->setRange(0.0,23.99);
        sunHour_->setDecimals(2);
        sunHour_->setSingleStep(.25);
        sunHour_->setSuffix(QStringLiteral(" h"));
        sunHour_->setValue(14.75);
        sunHour_->setToolTip(QStringLiteral("Soleil et éclairage de 00 h à 24 h — aube, jour, crépuscule, nuit"));
        cloudAnimationBox_=new QCheckBox(QStringLiteral("Nuages animés sur le ciel"));
        cloudAnimationBox_->setChecked(backendBox_->currentIndex()!=int(cse::v17render::Backend::LumaTrace));
        lumaTraceCloudDefaultApplied_=backendBox_->currentIndex()==int(cse::v17render::Backend::LumaTrace);
        m3d::setRasterCloudsEnabled(cloudAnimationBox_->isChecked());
        cloudAnimationBox_->setToolTip(QStringLiteral(
            "Véritables cirrus calculés par le shader DirectX11. La scène reste nette."));
        dayNightCycleBox_=new QCheckBox(QStringLiteral("Simulation jour/nuit"));
        dayNightCycleBox_->setChecked(false);
        dayNightCycleBox_->setToolTip(QStringLiteral(
            "Fait progresser le soleil, le ciel, les ombres et les éclairages du bâtiment."));
        exteriorLightsBox_=new QCheckBox(QStringLiteral("Éclairage extérieur automatique (façade + allée)"));
        exteriorLightsBox_->setToolTip(QStringLiteral(
            "Le capteur solaire active les lumières sous le seuil du soir et les éteint le jour.\n"
            "Hystérésis intégrée pour éviter les clignotements au crépuscule."));
        // Two independent controls avoid coupling global illumination and
        // output tone mapping. Preserve the existing hybrid preference, while
        // the new filmic shoulder defaults OFF to avoid V17.309 wash-out.
        hybridLightBox_=new QCheckBox(QStringLiteral("Rebonds indirects 3D (bêta)"));
        hybridLightBox_->setToolTip(QStringLiteral(
            "Sondes précalculées, ciel plus froid, rebonds colorés et zones abritées.\n"
            "Ne change pas le traitement tonal."));
        // Calibrated linear-light energy path. Does not modify sRGB textures
        // or flatten dielectric reflections; legacy lighting remains A/B.
        colorEnergyBox_=new QCheckBox(QStringLiteral("Couleurs fidèles et lumière équilibrée"));
        colorEnergyBox_->setToolTip(QStringLiteral(
            "Équilibre l'éclairage ambiant, le soleil et les reflets du béton\n"
            "dans l'espace linéaire, sans filtre de saturation ni flou PBR."));
        colorExposureBox_=new QDoubleSpinBox;
        colorExposureBox_->setRange(.65,1.45);
        colorExposureBox_->setDecimals(2);
        colorExposureBox_->setSingleStep(.05);
        colorExposureBox_->setToolTip(QStringLiteral(
            "Réglage fin de l'exposition du nouveau modèle. 1,00 = neutre.\n"
            "Préserve la teinte et la saturation des matériaux."));
        filmicToneBox_=new QCheckBox(QStringLiteral("Compression tonale filmique (optionnelle)"));
        filmicToneBox_->setToolTip(QStringLiteral(
            "Adoucit les hautes lumières sans remonter les demi-teintes.\n"
            "Indépendant des sondes indirectes."));
        QSettings hybridPrefs(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
        hybridLightBox_->setChecked(hybridPrefs.value(QStringLiteral("Raster/HybridLighting"),true).toBool());
        filmicToneBox_->setChecked(hybridPrefs.value(QStringLiteral("Raster/FilmicTonemap"),useDefaultShowcaseProfile()).toBool());
        colorEnergyBox_->setChecked(hybridPrefs.value(QStringLiteral("Raster/ColorEnergyBalance"),true).toBool());
        colorExposureBox_->setValue(hybridPrefs.value(QStringLiteral("Raster/ColorExposure"),useDefaultShowcaseProfile()?0.85:1.0).toDouble());
        colorExposureBox_->setEnabled(colorEnergyBox_->isChecked());
        m3d::setRasterHybridLightingEnabled(hybridLightBox_->isChecked());
        m3d::setRasterFilmicTonemapEnabled(filmicToneBox_->isChecked());
        m3d::setRasterColorEnergyBalanceEnabled(colorEnergyBox_->isChecked());
        m3d::setRasterColorExposure(float(colorExposureBox_->value()));
        azimuth_=new QSlider(Qt::Horizontal);
        azimuth_->setRange(-180,180);
        azimuth_->setValue(0);
        form->addRow(QStringLiteral("Caméra"),cameraBox_);
        form->addRow(QStringLiteral("Méthode de rendu"),backendBox_);
        ltProfileBox_=new QComboBox;
        ltProfileBox_->setObjectName(QStringLiteral("v17LumaTraceProfile"));
        ltProfileBox_->addItem(QStringLiteral("LT1 — LumaTrace 1"),1);
        ltProfileBox_->addItem(QStringLiteral("LT2 — LumaTrace 2"),2);
        ltProfileBox_->addItem(QStringLiteral("LT2.5 — LumaTrace 2.5"),25);
        ltProfileBox_->setCurrentIndex(std::max(0,ltProfileBox_->findData(defaultLtProfile())));
        ltProfileBox_->setEnabled(backendBox_->currentIndex()==int(cse::v17render::Backend::LumaTrace));
        ltProfileBox_->setToolTip(QStringLiteral(
            "LT1 : chemin historique, sans Z Escargot. LT2 : spirale et module Escargot courant. "
            "LT2.5 : LT2 avec V15 / MEMORY 004 et caches LT2.5."));
        form->addRow(QStringLiteral("Version LumaTrace"),ltProfileBox_);
        form->addRow(directDisplayBox_);
        escargotBox_=new QCheckBox();
        escargotBox_->setObjectName(QStringLiteral("v17EscargotF16"));
        updateEscargotModeLabel(backendBox_->currentIndex());
        const bool explicitEscargot=qEnvironmentVariableIsSet("CSE_WARP_ESCARGOT");
        const bool enabledEscargot=qEnvironmentVariableIntValue("CSE_WARP_ESCARGOT")==1;
        const bool defaultEscargot=explicitEscargot?enabledEscargot:true;
        lt2EscargotPreference_=lt25EscargotPreference_=dx11EscargotPreference_=defaultEscargot;
        // The historical Vulkan SPIR-V 008C path remains opt-in.
        vulkan008cEscargotPreference_=explicitEscargot&&enabledEscargot;
        escargotBox_->setEnabled(supportsEscargotBackend(backendBox_->currentIndex()));
        escargotBox_->setChecked(supportsEscargotBackend(backendBox_->currentIndex())&&escargotPreference());
#ifdef _WIN32
        m3d::setLumaTrace2Enabled(selectedLtProfile()!=1);
#endif
        form->addRow(escargotBox_);
        connect(ltProfileBox_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){
            if(!backendBox_||backendBox_->currentIndex()!=int(cse::v17render::Backend::LumaTrace))return;
            cse::runtime_log::write(QStringLiteral("Backend"),cse::runtime_log::Level::Essential,
                QStringLiteral("Profil LumaTrace sélectionné : %1.").arg(ltProfileBox_->currentText()));
#ifdef _WIN32
            m3d::setLumaTrace2Enabled(selectedLtProfile()!=1);
#endif
            const bool supported=supportsEscargotBackend(backendBox_->currentIndex());
            escargotBox_->setEnabled(supported);
            {const QSignalBlocker blocked(escargotBox_);
             escargotBox_->setChecked(supported&&escargotPreference());}
            updateEscargotModeLabel(backendBox_->currentIndex());
            renderSerial_->fetch_add(1);
            lt2Preparation_.discard();lt2VisibilityExchange_->publishOptical({});
            updateRendererStamp();
            requestRender();
        });
        connect(escargotBox_,&QCheckBox::toggled,this,[this](bool checked){
            if(!backendBox_||!supportsEscargotBackend(backendBox_->currentIndex()))return;
            const int backend=backendBox_->currentIndex();
            cse::runtime_log::write(QStringLiteral("Fonctionnalités"),cse::runtime_log::Level::Essential,
                QStringLiteral("Z Escargot %1 sur %2.")
                    .arg(checked?QStringLiteral("activé"):QStringLiteral("désactivé"),
                         backendBox_->itemText(backend)));
            if(backend==int(cse::v17render::Backend::LumaTrace)){
                if(selectedLtProfile()==2)lt2EscargotPreference_=checked;
                else if(selectedLtProfile()==25)lt25EscargotPreference_=checked;
            }else if(backend==int(cse::v17render::Backend::Vulkan))vulkan008cEscargotPreference_=checked;
            else if(backend==int(cse::v17render::Backend::D3D11Raster))dx11EscargotPreference_=checked;
            // F8 and F1 never change the normal HWND/swapchain.
            renderSerial_->fetch_add(1);
            if(nativeSnailOverlay_)nativeSnailOverlay_->hide();
            updateRendererStamp();
            requestRender();
        });
        form->addRow(QStringLiteral("Résolution"),qualityBox_);
        form->addRow(QStringLiteral("Échantillons CPU PBR + GI"),giSamples_);
        form->addRow(QStringLiteral("Nombre de rebonds CPU"),giBounces_);
        form->addRow(QStringLiteral("Profil GI Compute"),computeGiProfileBox_);
        form->addRow(cloudAnimationBox_);
        QSettings exteriorPrefs(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
        exteriorLightsBox_->setChecked(exteriorPrefs.value(QStringLiteral("Lighting/ExteriorAuto"),true).toBool());
        m3d::setExteriorLightingEnabled(exteriorLightsBox_->isChecked());
        form->addRow(hybridLightBox_);
        form->addRow(colorEnergyBox_);
        form->addRow(QStringLiteral("Exposition linéaire"),colorExposureBox_);
        form->addRow(filmicToneBox_);
        form->addRow(QStringLiteral("Rotation caméra"),azimuth_);
        vertical->addLayout(form);
        vertical->addWidget(progressiveGi_);
        vertical->addWidget(denoiseGi_);
        edgeAa_=new QCheckBox(QStringLiteral("Antialiasing des contours"));
        edgeAa_->setChecked(true);
        vertical->addWidget(edgeAa_);
        // One quality source for Qt and embedding host applications.
        // All controls update an atomic engine snapshot; the GPU worker
        // applies the new settings only at the next frame boundary.
        auto* rasterQuality=new QGroupBox(QStringLiteral("Qualité raster GPU"));
        auto* rasterForm=new QFormLayout(rasterQuality);
        rasterPresetBox_=new QComboBox;
        rasterPresetBox_->addItems({
            QStringLiteral("Performance"),
            QStringLiteral("Équilibrée"),
            QStringLiteral("Élevée — qualité historique"),
            QStringLiteral("Ultra — finesse maximale"),
            QStringLiteral("Personnalisée")
        });
        rasterForm->addRow(QStringLiteral("Préréglage"),rasterPresetBox_);
        rasterMsaaBox_=new QComboBox;
        for(int v:{1,2,4,8})
            rasterMsaaBox_->addItem(QStringLiteral("MSAA %1×").arg(v),v);
        rasterForm->addRow(QStringLiteral("Anti-aliasing GPU"),rasterMsaaBox_);
        rasterAnisoBox_=new QComboBox;
        for(int v:{1,2,4,8,16})
            rasterAnisoBox_->addItem(QStringLiteral("Anisotropie %1×").arg(v),v);
        rasterForm->addRow(QStringLiteral("Textures PBR"),rasterAnisoBox_);
        vulkanQualityNote_=new QLabel(QStringLiteral("Vulkan : MSAA et anisotropie issus des réglages communs, limités aux capacités du GPU. Le changement de ces deux réglages recrée le contexte Vulkan. LOD dynamique non aligné sur DX11."));
        vulkanQualityNote_->setWordWrap(true);rasterForm->addRow(vulkanQualityNote_);
        vulkanQualityNote_->setVisible(backendBox_->currentIndex()==int(cse::v17render::Backend::Vulkan));
        connect(backendBox_,qOverload<int>(&QComboBox::currentIndexChanged),vulkanQualityNote_,[this](int index){vulkanQualityNote_->setVisible(index==5);});
        rasterLodBox_=new QComboBox;
        for(int v:{50,60,75,85,100,125,150,180,200})
            rasterLodBox_->addItem(QStringLiteral("Qualité LOD %1 %").arg(v),v);
        rasterForm->addRow(QStringLiteral("Distance détails"),rasterLodBox_);
        rasterCullBox_=new QCheckBox(QStringLiteral("Ne pas calculer les objets hors caméra"));
        rasterForm->addRow(rasterCullBox_);
        rasterDynamicLodBox_=new QCheckBox(QStringLiteral("LOD adaptatif des objets éloignés"));
        rasterForm->addRow(rasterDynamicLodBox_);
        vertical->addWidget(rasterQuality);
        QSettings stored(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
        int initialPreset=std::clamp(stored.value(QStringLiteral("Raster/Preset"),2).toInt(),0,4);
        // An embedding host may configure the raster API BEFORE launching
        // Qt. Respect it unless the user already saved UI preferences.
        auto initialQuality=stored.contains(QStringLiteral("Raster/Preset"))
            ?rasterQualityProfile(RasterQualityProfile(std::min(initialPreset,3)))
            :rasterQualitySettings();
        if(!stored.contains(QStringLiteral("Raster/Preset"))){
            initialPreset=4;
            for(int candidate=0;candidate<4;++candidate){
                const auto q=rasterQualityProfile(RasterQualityProfile(candidate));
                if(q.msaaSamples==initialQuality.msaaSamples &&
                   q.anisotropy==initialQuality.anisotropy &&
                   q.lodQualityPercent==initialQuality.lodQualityPercent &&
                   q.frustumCulling==initialQuality.frustumCulling &&
                   q.dynamicLod==initialQuality.dynamicLod){
                    initialPreset=candidate;break;
                }
            }
        }
        if(initialPreset==4){
            initialQuality.msaaSamples=stored.value(QStringLiteral("Raster/MSAA"),4).toUInt();
            initialQuality.anisotropy=stored.value(QStringLiteral("Raster/Anisotropy"),16).toUInt();
            initialQuality.lodQualityPercent=stored.value(QStringLiteral("Raster/LODPercent"),100).toUInt();
            initialQuality.frustumCulling=stored.value(QStringLiteral("Raster/Culling"),true).toBool();
            initialQuality.dynamicLod=stored.value(QStringLiteral("Raster/DynamicLOD"),true).toBool();
        }
        if(useDefaultShowcaseProfile()&&!stored.contains(QStringLiteral("Raster/Preset"))){
            initialPreset=3;
            initialQuality=rasterQualityProfile(RasterQualityProfile::Ultra);
            initialQuality.msaaSamples=8;
            initialQuality.anisotropy=16;
            initialQuality.lodQualityPercent=200;
            initialQuality.frustumCulling=true;
            initialQuality.dynamicLod=false;
        }
        if(rasterMsaaBox_->findData(int(initialQuality.msaaSamples))<0||
           rasterAnisoBox_->findData(int(initialQuality.anisotropy))<0||
           rasterLodBox_->findData(int(initialQuality.lodQualityPercent))<0){
            initialPreset=2;initialQuality=rasterQualityProfile(RasterQualityProfile::High);
        }
        rasterPresetBox_->setCurrentIndex(initialPreset);
        displayRasterSettings(initialQuality);
        std::wstring qualityError;
        setRasterQualitySettings(initialQuality,qualityError);
        connect(rasterPresetBox_,qOverload<int>(&QComboBox::currentIndexChanged),
                this,[this](int selected){
            if(selected>=0&&selected<4)
                displayRasterSettings(rasterQualityProfile(RasterQualityProfile(selected)));
            applyRasterSettings(false);
        });
        for(auto* combo:{rasterMsaaBox_,rasterAnisoBox_,rasterLodBox_}){
            connect(combo,qOverload<int>(&QComboBox::currentIndexChanged),
                    this,[this](int){applyRasterSettings(true);});
        }
        connect(rasterCullBox_,&QCheckBox::toggled,this,
                [this](bool){applyRasterSettings(true);});
        connect(rasterDynamicLodBox_,&QCheckBox::toggled,this,
                [this](bool){applyRasterSettings(true);});
        // Presentation only: keep legacy row IDs, persisted settings and
        // benchmark controls intact. Advanced diagnostics are opt-in.
        auto* advancedRender=new QCheckBox(QStringLiteral("Réglages avancés / diagnostics"));
        advancedRender->setObjectName(QStringLiteral("v17AdvancedRendererControls"));
        advancedRender->setChecked(qEnvironmentVariableIntValue("CSE_WARP_ADVANCED_UI")==1);
        vertical->addWidget(advancedRender);
        auto refreshRenderControls=[this,form,rasterForm,rasterQuality,fastBackend,advancedRender](){
            const int index=backendBox_->currentIndex();
            const bool advanced=advancedRender->isChecked();
            const bool cpu=cse::v17render::isCpu(index);
            const bool raster=cse::v17render::isRaster(index);
            const bool compute=index==int(cse::v17render::Backend::D3D11Compute);
            const bool lt=cse::v17render::isLumaTrace(index);
            auto row=[](QFormLayout* layout,QWidget* field,bool show){
                field->setVisible(show);
                if(auto* label=layout->labelForField(field))label->setVisible(show);
            };
            for(auto* combo:{backendBox_,fastBackend}){
                if(auto* view=qobject_cast<QListView*>(combo->view()))
                    for(int i:{2,3})view->setRowHidden(i,!advanced&&i!=index);
            }
            row(form,directDisplayBox_,raster&&advanced);
            row(form,ltProfileBox_,lt);
            row(form,escargotBox_,supportsEscargotBackend(index));
            row(form,giSamples_,cpu);
            row(form,giBounces_,cpu);
            row(form,computeGiProfileBox_,compute);
            progressiveGi_->setVisible(cpu);
            denoiseGi_->setVisible(cpu&&advanced);
            edgeAa_->setVisible(cpu&&advanced);
            row(form,hybridLightBox_,raster&&advanced);
            row(form,colorEnergyBox_,raster&&advanced);
            row(form,colorExposureBox_,raster);
            row(form,filmicToneBox_,raster&&advanced);
            row(form,cloudAnimationBox_,raster&&advanced);
            rasterQuality->setVisible(raster);
            row(rasterForm,rasterCullBox_,advanced);
            row(rasterForm,rasterDynamicLodBox_,advanced);
            row(rasterForm,vulkanQualityNote_,index==int(cse::v17render::Backend::Vulkan)&&advanced);
        };
        connect(advancedRender,&QCheckBox::toggled,this,[refreshRenderControls](bool){refreshRenderControls();});
        connect(backendBox_,qOverload<int>(&QComboBox::currentIndexChanged),this,[refreshRenderControls](int){refreshRenderControls();});
        refreshRenderControls();
        explorationButton_=new QPushButton(QStringLiteral("Démarrer exploration (V17)"));
        vertical->addWidget(explorationButton_);
        walkingModeBox_=new QCheckBox(QStringLiteral("Marcher au sol (yeux à 1,70 m, escaliers et obstacles)"));
        walkingModeBox_->setToolTip(QStringLiteral(
            "Marche à hauteur d'homme, monte les marches de 34 cm au maximum,\n"
            "descend les paliers et bloque les murs. Décochez pour voler librement."));
        QSettings walkPreferences(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
        walkingModeBox_->setChecked(walkPreferences.value(QStringLiteral("Exploration/WalkingV17_600"),true).toBool());
        vertical->addWidget(walkingModeBox_);
        explorationHelp_=new QLabel(QStringLiteral(
            "ZQSD / flèches : marcher · souris libre : orienter la caméra · clic droit : zoom ×3\\n"
            "F11 : plein écran · < bref : Pip-Boy · < maintenu : interface plein écran · Échap : arrêter · E : échelle."));
        explorationHelp_->setWordWrap(true);
        vertical->addWidget(explorationHelp_);
        connect(explorationButton_,&QPushButton::clicked,this,[this]{toggleExploration();});
        bakeGiButton_=new QPushButton(QStringLiteral("Précalculer la table GI (ray tracing CPU)"));
        bakeGiButton_->setToolTip(QStringLiteral(
            "Calcule les vrais rebonds sur les surfaces et écrit une table GI pour 25 heures solaires.\n"
            "Opération hors ligne dans un programme séparé, sans ralentir chaque image."));
        bakeGiButton_->setEnabled(false);
        vertical->addWidget(bakeGiButton_);
        bakeGiProcess_=new QProcess(this);
        connect(bakeGiButton_,&QPushButton::clicked,this,[this]{
            if(scenePath_.isEmpty()||bakeGiProcess_->state()!=QProcess::NotRunning)return;
            const QString appDir=QCoreApplication::applicationDirPath();
            QString exe=appDir+QStringLiteral("/outils/gi/moteur3d_v17_gibake.exe");
            // V17 distributables historically placed auxiliary tools beside
            // the main executable. Prefer the organized path, then accept that
            // existing package layout so GI bake works with either archive.
            if(!QFileInfo::exists(exe))
                exe=appDir+QStringLiteral("/moteur3d_v17_gibake.exe");
            if(!QFileInfo::exists(exe)){
                QMessageBox::warning(this,QStringLiteral("Précalcul GI"),
                    QStringLiteral("Exécutable moteur3d_v17_gibake.exe introuvable dans outils/gi ni à côté de l'application."));
                return;
            }
            bakingScenePath_=scenePath_;
            bakeGiButton_->setEnabled(false);
            bakeGiButton_->setText(QStringLiteral("Calcul de la table GI en cours…"));
            statusBar()->showMessage(QStringLiteral(
                "Précalcul hors ligne : rayons et rebonds sur les surfaces de la scène…"));
            bakeGiProcess_->setProgram(exe);
            bakeGiProcess_->setArguments({bakingScenePath_,
                                         bakingScenePath_+QStringLiteral(".m3dgi")});
            bakeGiProcess_->start();
        });
        connect(bakeGiProcess_,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),
                this,[this](int exitCode,QProcess::ExitStatus exitStatus){
            bakeGiButton_->setText(QStringLiteral("Précalculer la table GI (ray tracing CPU)"));
            bakeGiButton_->setEnabled(bool(runtime_));
            if(exitStatus!=QProcess::NormalExit||exitCode!=0){
                statusBar()->showMessage(QStringLiteral(
                    "Échec précalcul GI : %1").arg(QString::fromUtf8(
                        bakeGiProcess_->readAllStandardError()).left(200)),15000);
                return;
            }
            if(bakingScenePath_!=scenePath_)return; // scene switched during bake
            setRasterGiCachePath(std::filesystem::path(
                (scenePath_+QStringLiteral(".m3dgi")).toStdWString()));
            statusBar()->showMessage(QStringLiteral(
                "Table GI enregistrée pour %1 — rebonds chargés au prochain rendu.")
                .arg(QFileInfo(scenePath_).fileName()),16000);
            requestRender();
        });
        connect(walkingModeBox_,&QCheckBox::toggled,this,[this](bool enabled){
            updateExplorationSpeedIndicator();
            QSettings preferences(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
            preferences.setValue(QStringLiteral("Exploration/WalkingV17_600"),enabled);
            if(exploring_&&freeCameraActive_&&runtime_){
                if(enabled){
                    walk::spawn(runtime_->renderScene,freeCamera_.eye,walkingState_);
                    walkingCollisionSyncPending_=false;
                    freeCamera_.eye=walk::eye(walkingState_);
                    updateLook();
                }
                requestRender();
            }
        });
        renderButton_=new QPushButton(QStringLiteral("Calculer l'image"));
        vertical->addWidget(renderButton_);
        auto* materials=new QGroupBox(QStringLiteral("Matériau sélectionné"));
        auto* matForm=new QFormLayout(materials);
        materialLabel_=new QLabel(QStringLiteral("Sélectionner un matériau dans le catalogue"));
        materialLabel_->setWordWrap(true);
        roughness_=new QDoubleSpinBox;
        roughness_->setRange(.01,1.0);roughness_->setSingleStep(.05);roughness_->setDecimals(2);
        metallic_=new QDoubleSpinBox;
        metallic_->setRange(0,1);metallic_->setSingleStep(.05);metallic_->setDecimals(2);
        matForm->addRow(materialLabel_);
        matForm->addRow(QStringLiteral("Rugosité ×"),roughness_);
        matForm->addRow(QStringLiteral("Métallicité"),metallic_);
        vertical->addWidget(materials);
        vertical->addStretch(1);
        auto* rightScroll=new QScrollArea;
        rightScroll->setWidgetResizable(true);
        rightScroll->setWidget(controls);
        right->setWidget(rightScroll);
        addDockWidget(Qt::RightDockWidgetArea,right);
        right->setMinimumWidth(295);
        // Organize Scene / Rendering as tabs on one right sidebar.
        // Both panels remain accessible; the 3D viewport gets the former
        // left-dock width back (important at 1366x768 on the Dell).
        setDockOptions(dockOptions() | QMainWindow::AllowTabbedDocks);
        removeDockWidget(sceneExplorerDock_);
        addDockWidget(Qt::RightDockWidgetArea,sceneExplorerDock_);
        tabifyDockWidget(right,sceneExplorerDock_);
        right->raise();
        // F11 controls the dedicated render window, leaving these controls
        // available behind it.
    }
    void connectUiActions(){
        // Hidden application-wide Easter egg; no Ctrl/E conflict.
        auto* snailAction=new QAction(this);
        snailAction->setShortcut(QKeySequence(Qt::Key_F1));
        snailAction->setShortcutContext(Qt::ApplicationShortcut);
        snailAction->setAutoRepeat(false);
        addAction(snailAction);
        for(auto* view:backendWindows_)if(view)view->addAction(snailAction);
        connect(snailAction,&QAction::triggered,this,[this]{toggleSnailVision();});
        auto* viewMenu=menuBar()->addMenu(QStringLiteral("Affichage"));
        auto* runtimeLogAction=viewMenu->addAction(QStringLiteral("Journal d’exécution…"));
        runtimeLogAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+L")));
        connect(runtimeLogAction,&QAction::triggered,this,[this]{
            if(!runtimeLogWindow_)runtimeLogWindow_=new cse::runtime_log::Window(this);
            runtimeLogWindow_->show();
            runtimeLogWindow_->raise();
            runtimeLogWindow_->activateWindow();
        });
        if(physicsDock_)viewMenu->addAction(physicsDock_->toggleViewAction());
        auto* rendererHudAction=viewMenu->addAction(QStringLiteral("Afficher le HUD de la fenêtre de rendu (F2)"));
        rendererHudAction->setCheckable(true);
        QSettings rendererHudSettings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
        rendererHudVisible_=rendererHudSettings.value(QStringLiteral("Render/ShowHUD"),true).toBool();
        rendererHudAction->setChecked(rendererHudVisible_);
        rendererHudAction->setShortcut(QKeySequence(Qt::Key_F2));
        rendererHudAction->setShortcutContext(Qt::ApplicationShortcut);
        addAction(rendererHudAction);
        for(auto* view:backendWindows_)if(view)view->addAction(rendererHudAction);
        connect(rendererHudAction,&QAction::toggled,this,[this](bool visible){
            rendererHudVisible_=visible;
            QSettings cfg(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
            cfg.setValue(QStringLiteral("Render/ShowHUD"),visible);
            updateRendererStamp();
            if(canvas_)canvas_->setHudVisible(visible);
        });
        auto* hudToggle=viewMenu->addAction(QStringLiteral("Afficher les coordonnées caméra (HUD)"));
        hudToggle->setCheckable(true);
        QSettings hudSettings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
        cameraHudEnabled_=hudSettings.value(QStringLiteral("Camera/ShowHUD"),true).toBool();
        hudToggle->setChecked(cameraHudEnabled_);
        connect(hudToggle,&QAction::toggled,this,[this](bool enabled){
            cameraHudEnabled_=enabled;
            QSettings cfg(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
            cfg.setValue(QStringLiteral("Camera/ShowHUD"),enabled);
            updateCameraHud();
            updateRendererStamp();
        });
        immersiveAction_=viewMenu->addAction(QStringLiteral("Plein écran 3D (F11)"));
        immersiveAction_->setCheckable(true);
        immersiveAction_->setShortcut(QKeySequence(Qt::Key_F11));
        immersiveAction_->setShortcutContext(Qt::ApplicationShortcut);
        // Application shortcut keeps F11 available while a render window has focus.
        addAction(immersiveAction_);
        for(auto* view:backendWindows_)if(view)view->addAction(immersiveAction_);
        connect(immersiveAction_,&QAction::toggled,this,[this](bool enabled){
            if(!canvas_)return;
            if(enabled){canvas_->showFullScreen();canvas_->raise();}
            else canvas_->showNormal();
            QTimer::singleShot(0,this,[this]{
                if(exploring_){
                    releaseMouseLook();
                    canvas_->setFocus();
                    captureMouseLook();
                }
                if(nativeDirectSelected() || (qualityBox_&&qualityBox_->currentIndex()==0))
                    requestRender();
            });
        });

        connect(renderButton_,&QPushButton::clicked,this,[this]{requestRender();});
        connect(cameraBox_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){
            azimuth_->setValue(0);
            if(exploring_)activateFreeCamera();
            else freeCameraActive_=false;
            updateCameraHud();
            requestRender();
        });
        connect(backendBox_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int index){
            if(index>=0&&index<backendBox_->count())
                cse::runtime_log::write(QStringLiteral("Backend"),cse::runtime_log::Level::Essential,
                    QStringLiteral("Backend sélectionné : %1 (%2).")
                        .arg(backendBox_->itemText(index),backendBox_->itemData(index,Qt::UserRole).toString()));
            preserveProfileViewForBackend(index);
            if(exploring_ && !supportsExplorationBackend(index))stopExploration();
            if(ltProfileBox_)ltProfileBox_->setEnabled(index==int(cse::v17render::Backend::LumaTrace));
            if(index==int(cse::v17render::Backend::LumaTrace)){
#ifdef _WIN32
                m3d::setLumaTrace2Enabled(selectedLtProfile()!=1);
#endif
            }
            if(escargotBox_){
                const bool supported=supportsEscargotBackend(index);
                escargotBox_->setEnabled(supported);
                const QSignalBlocker blocked(escargotBox_);
                escargotBox_->setChecked(supported&&escargotPreference());
            }
            if(index==6&&!lumaTraceCloudDefaultApplied_){
                lumaTraceCloudDefaultApplied_=true;
                cloudAnimationBox_->setChecked(false);
            }
            const bool gi=cse::v17render::isGi(index);
            if(escargotBox_)escargotBox_->setEnabled(supportsEscargotBackend(index));
            updateEscargotModeLabel(index);
            directDisplayBox_->setEnabled(index==4||index==6||(index==5&&vulkanDirectAvailable()));
            directDisplayBox_->setToolTip(index==6
                ?QStringLiteral("LumaTrace : présentation DX11 native. Les nuages sont coupés par défaut ; réactivez la case Nuages pour comparer.")
                :(index==5
                ?(vulkanDirectAvailable()
                    ?QStringLiteral("Vulkan : swapchain Win32 dans sa fenêtre dédiée.")
                    :QStringLiteral("Vulkan Win32 WSI indisponible dans cette compilation."))
                :QStringLiteral("DX11 : swapchain dans sa fenêtre dédiée. Décochez pour afficher l’image Qt.")));
            giSamples_->setEnabled(gi);
            giBounces_->setEnabled(gi);
            computeGiProfileBox_->setEnabled(
                index==int(cse::v17render::Backend::D3D11Compute));
            progressiveGi_->setEnabled(gi);
            denoiseGi_->setEnabled(gi);
            selectBackendOutputWindow();
            if(!profileRoot_.isEmpty()){resolveBackendScene(index);return;}
            restoreExplorationViewportFocus();
            requestRender();
        });
        connect(directDisplayBox_,&QCheckBox::toggled,this,[this](bool enabled){
            cse::runtime_log::write(QStringLiteral("Fonctionnalités"),cse::runtime_log::Level::Essential,
                enabled?QStringLiteral("Présentation GPU directe activée."):QStringLiteral("Présentation GPU directe désactivée."));
            if(backendBox_){
                const int index=backendBox_->currentIndex();
                if(index>=0&&index<int(nativeDirectFailed_.size())){
                    nativeDirectFailed_[size_t(index)]=false;
                    nativeDirectFailureReason_[size_t(index)].clear();
                }
            }
            nativeReadyAttempts_=0;
            selectBackendOutputWindow();
            updateRendererStamp();
            restoreExplorationViewportFocus();
            requestRender();
        });
        connect(qualityBox_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){requestRender();});
        connect(computeGiProfileBox_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){
            cse::runtime_log::write(QStringLiteral("Fonctionnalités"),cse::runtime_log::Level::Detailed,
                QStringLiteral("Profil GI Compute : %1.").arg(computeGiProfileBox_->currentText()));
            QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
            settings.setValue(QStringLiteral("Compute/GIProfile"),computeGiProfileBox_->currentData());
            if(backendBox_&&backendBox_->currentIndex()==
               int(cse::v17render::Backend::D3D11Compute))requestRender();
        });
        connect(giSamples_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){if(cse::v17render::isCpu(backendBox_->currentIndex()))requestRender();});
        connect(giBounces_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){if(cse::v17render::isCpu(backendBox_->currentIndex()))requestRender();});
        connect(progressiveGi_,&QCheckBox::toggled,this,[this](bool enabled){
            cse::runtime_log::write(QStringLiteral("Fonctionnalités"),cse::runtime_log::Level::Detailed,
                enabled?QStringLiteral("Rendu GI progressif activé."):QStringLiteral("Rendu GI progressif désactivé."));
            if(cse::v17render::isCpu(backendBox_->currentIndex()))requestRender();
        });
        connect(denoiseGi_,&QCheckBox::toggled,this,[this](bool enabled){
            cse::runtime_log::write(QStringLiteral("Fonctionnalités"),cse::runtime_log::Level::Detailed,
                enabled?QStringLiteral("Dénoyautage GI activé."):QStringLiteral("Dénoyautage GI désactivé."));
            if(cse::v17render::isCpu(backendBox_->currentIndex()))requestRender();
        });
        connect(edgeAa_,&QCheckBox::toggled,this,[this](bool enabled){
            cse::runtime_log::write(QStringLiteral("Fonctionnalités"),cse::runtime_log::Level::Detailed,
                enabled?QStringLiteral("Antialiasing des contours activé."):QStringLiteral("Antialiasing des contours désactivé."));
            requestRender();
        });
        connect(azimuth_,&QSlider::sliderReleased,this,[this]{updateCameraHud();requestRender();});
        connect(exteriorLightsBox_,&QCheckBox::toggled,this,[this](bool enabled){
            cse::runtime_log::write(QStringLiteral("Fonctionnalités"),cse::runtime_log::Level::Essential,
                enabled?QStringLiteral("Éclairage extérieur automatique activé."):QStringLiteral("Éclairage extérieur automatique désactivé."));
            m3d::setExteriorLightingEnabled(enabled);
            QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
            settings.setValue(QStringLiteral("Lighting/ExteriorAuto"),enabled);
            if(runtime_)requestRender();
        });
        connect(hybridLightBox_,&QCheckBox::toggled,this,[this](bool enabled){
            cse::runtime_log::write(QStringLiteral("Fonctionnalités"),cse::runtime_log::Level::Detailed,
                enabled?QStringLiteral("Rebonds indirects 3D activés."):QStringLiteral("Rebonds indirects 3D désactivés."));
            m3d::setRasterHybridLightingEnabled(enabled);
            QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
            settings.setValue(QStringLiteral("Raster/HybridLighting"),enabled);
            if(backendBox_&&(backendBox_->currentIndex()==int(cse::v17render::Backend::D3D11Raster)||backendBox_->currentIndex()==int(cse::v17render::Backend::Vulkan)||backendBox_->currentIndex()==int(cse::v17render::Backend::LumaTrace)))requestRender();
        });
        connect(colorEnergyBox_,&QCheckBox::toggled,this,[this](bool enabled){
            cse::runtime_log::write(QStringLiteral("Fonctionnalités"),cse::runtime_log::Level::Detailed,
                enabled?QStringLiteral("Équilibrage de couleur et d’énergie activé."):QStringLiteral("Équilibrage de couleur et d’énergie désactivé."));
            m3d::setRasterColorEnergyBalanceEnabled(enabled);
            colorExposureBox_->setEnabled(enabled);
            QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
            settings.setValue(QStringLiteral("Raster/ColorEnergyBalance"),enabled);
            if(backendBox_&&(backendBox_->currentIndex()==int(cse::v17render::Backend::D3D11Raster)||backendBox_->currentIndex()==int(cse::v17render::Backend::Vulkan)||backendBox_->currentIndex()==int(cse::v17render::Backend::LumaTrace)))requestRender();
        });
        connect(colorExposureBox_,qOverload<double>(&QDoubleSpinBox::valueChanged),
                this,[this](double value){
            cse::runtime_log::write(QStringLiteral("Fonctionnalités"),cse::runtime_log::Level::Detailed,
                QStringLiteral("Exposition linéaire réglée à %1.").arg(value,0,'f',2));
            m3d::setRasterColorExposure(float(value));
            QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
            settings.setValue(QStringLiteral("Raster/ColorExposure"),value);
            if(backendBox_&&(backendBox_->currentIndex()==int(cse::v17render::Backend::D3D11Raster)||backendBox_->currentIndex()==int(cse::v17render::Backend::Vulkan)||backendBox_->currentIndex()==int(cse::v17render::Backend::LumaTrace))&&colorEnergyBox_->isChecked())
                requestRender();
        });
        connect(filmicToneBox_,&QCheckBox::toggled,this,[this](bool enabled){
            cse::runtime_log::write(QStringLiteral("Fonctionnalités"),cse::runtime_log::Level::Detailed,
                enabled?QStringLiteral("Compression tonale filmique activée."):QStringLiteral("Compression tonale filmique désactivée."));
            m3d::setRasterFilmicTonemapEnabled(enabled);
            QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
            settings.setValue(QStringLiteral("Raster/FilmicTonemap"),enabled);
            if(backendBox_&&(backendBox_->currentIndex()==int(cse::v17render::Backend::D3D11Raster)||backendBox_->currentIndex()==int(cse::v17render::Backend::Vulkan)||backendBox_->currentIndex()==int(cse::v17render::Backend::LumaTrace)))requestRender();
        });
        // DX11/QImage: lightweight, independent 30 Hz sky compositor.
        // Native Vulkan has no QImage at all: present a new GPU frame when
        // stationary so clouds and the solar sky do not freeze outside explore.
        // Coalesce idle refreshes (20 Hz cap); exploring already renders
        // continuously, and the in-flight guard prevents render queue buildup.
        skyAnimationTimer_.setInterval(33);
        connect(&skyAnimationTimer_,&QTimer::timeout,this,[this]{
            if(sceneLoading_||!runtime_||!backendBox_)return;
            if(nativeDirectSelected()){
                if(!exploring_&&(cloudAnimationBox_->isChecked()||
                                  dayNightCycleBox_->isChecked())&&
                   !watcher_.isRunning()&&!pending_){
                    const qint64 now=skyMotionClock_.elapsed();
                    if(now-lastVulkanIdleSkyRequestMs_>=50){
                        lastVulkanIdleSkyRequestMs_=now;
                        requestRender();
                    }
                }
                return;
            }
            if(!hasRenderedPose_||lastImage_.isNull()||
               (backendBox_->currentIndex()!=int(cse::v17render::Backend::D3D11Raster) && backendBox_->currentIndex()!=int(cse::v17render::Backend::Vulkan) &&
                backendBox_->currentIndex()!=int(cse::v17render::Backend::LumaTrace)))return;
            if(!cloudAnimationBox_->isChecked()&&!dayNightCycleBox_->isChecked()&&
               canvas_->hasSkyFrame())return;
            const auto camera=v16::makeCamera(lastRenderedPose_,
                                               lastImage_.width(),lastImage_.height());
            const float hour=dayNightCycleBox_->isChecked()
                ?float(cse::weather::cycleHour(dayNightOriginHour_,
                       double(dayNightClock_.elapsed())/1000.0,runtime_->solarPolicy.cycleSeconds))
                :float(sunHour_->value());
            const double seconds=double(skyMotionClock_.elapsed())/1000.0;
            canvas_->drawSky(camera,hour,seconds,
                cloudAnimationBox_->isChecked(),dayNightCycleBox_->isChecked(),runtime_->solarPolicy);
        });
        skyAnimationTimer_.start();
        // Weather animation deliberately faster than the old almost-static sky.
        m3d::setRasterCloudTimeScale(24.f);
        connect(cloudAnimationBox_,&QCheckBox::toggled,this,[this](bool enabled){
            cse::runtime_log::write(QStringLiteral("Fonctionnalités"),cse::runtime_log::Level::Detailed,
                enabled?QStringLiteral("Animation des nuages activée."):QStringLiteral("Animation des nuages désactivée."));
            m3d::setRasterCloudsEnabled(enabled);
            m3d::setRasterCloudTimeScale(!enabled?0.f:
                (dayNightCycleBox_->isChecked()?240.f:24.f));
            canvas_->invalidateSky();
            if(backendBox_&&(backendBox_->currentIndex()==int(cse::v17render::Backend::D3D11Raster)||
                             backendBox_->currentIndex()==int(cse::v17render::Backend::Vulkan)||
                             backendBox_->currentIndex()==int(cse::v17render::Backend::LumaTrace)))requestRender();
        });
        dayNightTimer_.setInterval(1500); // Update simulated time without queuing a render every tick
        connect(&dayNightTimer_,&QTimer::timeout,this,[this]{
            if(!runtime_ || sceneLoading_)return;
            // Simulated time advances independently of GPU frame duration.
            // Elapsed time is absolute since the start, never accumulated
            // from successful frames. Long HD620 GPU frames cannot freeze
            // or stretch the 6-minute day/night cycle.
            const double seconds=double(dayNightClock_.elapsed())/1000.0;
            const double next=cse::weather::cycleHour(dayNightOriginHour_,seconds,runtime_->solarPolicy.cycleSeconds);
            if(std::abs(next-sunHour_->value())<.01)return;
            applyingDayNightTick_=true;
            sunHour_->setValue(next);
            applyingDayNightTick_=false;
        });
        connect(dayNightCycleBox_,&QCheckBox::toggled,this,[this](bool enabled){
            cse::runtime_log::write(QStringLiteral("Fonctionnalités"),cse::runtime_log::Level::Essential,
                enabled?QStringLiteral("Cycle jour/nuit activé."):QStringLiteral("Cycle jour/nuit désactivé."));
            if(enabled){
                dayNightOriginHour_=sunHour_->value();
                dayNightClock_.start();
                if(sceneScripts_.loaded()&&sceneScripts_.enabled())dayNightTimer_.stop();
                else dayNightTimer_.start();
            }else dayNightTimer_.stop();
            m3d::setRasterCloudTimeScale(!cloudAnimationBox_->isChecked()?0.f:
                (enabled?240.f:24.f));
            if(!enabled&&runtime_){
                {std::lock_guard<std::mutex> lock(cpuShadows_->mutex);cpuShadows_->hour=-1.f;}
                const int backend=backendBox_?backendBox_->currentIndex():-1;
                if(backend==4||backend==5||backend==6)requestRender();
            }
        });
        connect(sunHour_,qOverload<double>(&QDoubleSpinBox::valueChanged),this,[this](double hour){
            // A deliberate manual time change reanchors the running clock.
            if(!applyingDayNightTick_)
                cse::runtime_log::write(QStringLiteral("Fonctionnalités"),cse::runtime_log::Level::Detailed,
                    QStringLiteral("Heure solaire réglée à %1 h.").arg(hour,0,'f',2));
            if(dayNightCycleBox_ && dayNightCycleBox_->isChecked() &&
               !applyingDayNightTick_){
                dayNightOriginHour_=hour;
                dayNightClock_.restart();
            }
            if(!runtime_)return;
            // No UI-thread wait for a slow DX11 frame. Only the latest hour
            // is queued, and in-flight frames retain their captured hour.
            runtime_->daylightHour=float(hour);
            canvas_->invalidateSky();
            // Automatic cycle renders are restricted to the two live raster
            // backends. CPU GI and CPU direct can take seconds or minutes per
            // image; queuing those on every solar tick looks like a frozen UI.
            if(applyingDayNightTick_){
                const int backend=backendBox_?backendBox_->currentIndex():-1;
                if(backend!=4&&backend!=5&&backend!=6)return;
                const qint64 now=dayNightClock_.elapsed();
                if(watcher_.isRunning()||now-lastDayNightRenderMs_<5000)return;
                lastDayNightRenderMs_=now;
            }
            requestRender();
        });
        connect(roughness_,qOverload<double>(&QDoubleSpinBox::valueChanged),this,[this](double){modifyMaterial();});
        connect(metallic_,qOverload<double>(&QDoubleSpinBox::valueChanged),this,[this](double){modifyMaterial();});
        connect(resourceTree_,&QTreeWidget::itemClicked,this,[this](QTreeWidgetItem* item,int){
            const QString key=item->data(0,Qt::UserRole).toString();
            if(runtime_&&runtime_->materialIndex.contains(key))chooseMaterial(runtime_->materialIndex.value(key),key);
        });
        connect(sceneTree_,&QTreeWidget::itemClicked,this,[this](QTreeWidgetItem* item,int){
            const QString key=item->data(0,Qt::UserRole).toString();
            if(runtime_&&runtime_->materialIndex.contains(key))chooseMaterial(runtime_->materialIndex.value(key),key);
        });    }
    void createUi(){
        createMenusAndToolbar();
        createSceneExplorerDock();
        createRenderSettingsDock();
        createPhysicsDock();
        connectUiActions();
    }
    QImage lastImage_;
    void chooseMaterial(int id,const QString& name){
        if(!runtime_||id<0||id>=int(runtime_->renderScene.mat.size()))return;
        selectedMaterial_=id;updatingControls_=true;
        materialLabel_->setText(name);
        const auto& m=runtime_->renderScene.mat[size_t(id)];
        roughness_->setValue(m.roughnessScale);
        metallic_->setValue(m.metallic);
        updatingControls_=false;
    }
    void modifyMaterial(){
        if(updatingControls_||!runtime_||selectedMaterial_<0)return;
        // Only mutate scene resources once the previous render no longer reads them.
        renderSerial_->fetch_add(1);
        if(watcher_.isRunning())watcher_.waitForFinished();
        cpuShadows_->drainPrefetch();
        lt2Preparation_.discard();lt2VisibilityExchange_->publishOptical({});
        auto& m=runtime_->renderScene.mat[size_t(selectedMaterial_)];
        m.roughnessScale=float(roughness_->value());
        m.metallic=float(metallic_->value());
        cse::runtime_log::write(QStringLiteral("Fonctionnalités"),cse::runtime_log::Level::Detailed,
            QStringLiteral("Matériau %1 modifié : rugosité %2, métallicité %3.")
                .arg(materialLabel_->text()).arg(m.roughnessScale,0,'f',3).arg(m.metallic,0,'f',3));
        // Required for GPU fast-path cache invalidation. The shadow map itself
        // depends only on geometry/sun, not on metallicity or roughness.
        runtime_->renderScene.markGpuParametersChanged();
        requestRender();
    }
    void saveMaterials(){
        if(materialsPath_.isEmpty()||!runtime_){QMessageBox::warning(this,"Matériaux","Aucun catalogue chargé.");return;}
        if(watcher_.isRunning())watcher_.waitForFinished();
        QFile file(materialsPath_);
        if(!file.open(QIODevice::ReadOnly)){QMessageBox::critical(this,"Matériaux",file.errorString());return;}
        const auto document=QJsonDocument::fromJson(file.readAll());
        file.close();
        if(!document.isObject()){QMessageBox::critical(this,"Matériaux","Fichier JSON invalide.");return;}
        QJsonObject root=document.object();
        QJsonArray materials=root.value("materials").toArray();
        for(int i=0;i<materials.size();++i){
            auto j=materials[i].toObject();
            const QString id=j.value("id").toString();
            if(!runtime_->materialIndex.contains(id))continue;
            const auto& m=runtime_->renderScene.mat[size_t(runtime_->materialIndex.value(id))];
            j.insert("roughnessScale",double(m.roughnessScale));
            j.insert("metallic",double(m.metallic));
            materials[i]=j;
        }
        root.insert("materials",materials);
        QSaveFile output(materialsPath_);
        if(!output.open(QIODevice::WriteOnly)){
            QMessageBox::critical(this,"Matériaux",output.errorString());return;
        }
        const auto content=QJsonDocument(root).toJson(QJsonDocument::Indented);
        if(output.write(content)!=content.size()||!output.commit()){
            QMessageBox::critical(this,"Matériaux","Écriture du catalogue impossible.");return;
        }
        statusBar()->showMessage(QStringLiteral("Matériaux enregistrés dans %1").arg(materialsPath_),15000);
    }
    void openScene(const QString& path,const QString& fallbackPath={}){
        if(path.isEmpty())return;
        cse::runtime_log::write(QStringLiteral("Scène"),cse::runtime_log::Level::Essential,
            QStringLiteral("Chargement demandé : %1").arg(QDir::toNativeSeparators(path)));
        startupFallbackPath_=fallbackPath;
        lt2Preparation_.discard();lt2VisibilityExchange_->publishOptical({});
        if(exploring_)stopExploration();
        freeCameraActive_=false;
        // Invalidates previous scene/camera frame without waiting on its GPU.
        renderSerial_->fetch_add(1);
        pending_=false;
        queuedScenePath_=path;
        ++sceneLoadGeneration_;
        sceneLoading_=true;
        firstImageClock_.start();
        firstImagePending_=true;
        startupStage_=QStringLiteral("Chargement");
        sceneLoadProgress_->setRange(0,100);
        sceneLoadProgress_->setValue(0);
        refreshStartupProgress();
        startupProgressTimer_.start();
        sceneLoadLabel_->show();
        sceneLoadProgress_->show();
        lastImage_=QImage{};
        hasRenderedPose_=false;
        for(auto* view:backendWindows_){
            if(!view)continue;
            // A native-present worker cannot be interrupted mid-Present. Keep
            // Qt from painting over its HWND until that frame leaves the GPU.
            const bool preserveInFlightPresent=watcher_.isRunning()&&
                activeRenderDirect_&&activeRenderBackend_>=0&&
                activeRenderBackend_<int(backendWindows_.size())&&
                view==backendWindows_[size_t(activeRenderBackend_)];
            view->setNativePresentation(preserveInFlightPresent);
            view->setImage(QImage{});
            view->setCameraHud({},false);
            view->enableSkyCompositing(false);
            view->setPlaceholder(QStringLiteral("CSE WARP V17\nChargement de la scène…"));
        }
        backendLastRenderer_.fill(QString{});
        backendLastRequest_.fill(QString{});
        hasRenderedPose_=false;
        freeCameraActive_=false;
        cameraBox_->setEnabled(false);
        if(explorationButton_)explorationButton_->setEnabled(false);
        if(bakeGiButton_)bakeGiButton_->setEnabled(false);
        if(bakeGiProcess_&&bakeGiProcess_->state()!=QProcess::NotRunning)
            bakeGiProcess_->kill();
        if(!loadWatcher_.isRunning())beginSceneLoad();
    }
    void beginSceneLoad(){
        if(queuedScenePath_.isEmpty())return;
        const QString path=std::exchange(queuedScenePath_,QString{});
        const uint64_t token=sceneLoadGeneration_;
        const int resolution=textureResolution_;
        sceneLoadProgress_->setValue(5);
        startupStage_=QStringLiteral("Lecture JSON");
        refreshStartupProgress();
        loadWatcher_.setFuture(QtConcurrent::run([this,path,token,resolution]{
            SceneLoadOutcome outcome;
            outcome.path=path;
            outcome.generation=token;
            QElapsedTimer phaseClock;phaseClock.start();
            auto loaded=v16::loadScene(path);
            if(!loaded){outcome.parseMs=phaseClock.elapsed();outcome.error=loaded.error;return outcome;}
            const QString objectScenePath=QDir(QFileInfo(path).absolutePath())
                .filePath(QStringLiteral("object-scene-v1.json"));
            outcome.objectSceneDescriptorPresent=QFileInfo::exists(objectScenePath);
            if(outcome.objectSceneDescriptorPresent){
                const auto objectScene=cse::v17::scene_object::loadJsonScene(objectScenePath);
                if(!objectScene)outcome.objectSceneError=objectScene.error;
                else if(QString::fromStdString(objectScene.scene.revision).trimmed()!=
                        loaded.scene.revision.trimmed())
                    outcome.objectSceneError=QStringLiteral("révision du descripteur (%1) différente de la scène native (%2)")
                        .arg(QString::fromStdString(objectScene.scene.revision),loaded.scene.revision);
                else{
                    outcome.objectScene=std::make_shared<const cse::v17::scene_object::Scene>(
                        std::move(objectScene.scene));
                    outcome.cupolaTravelValid=readCupolaArticulation(
                        *outcome.objectScene,outcome.cupolaTravel,outcome.cupolaSourceIds,
                        outcome.objectSceneError);
                }
            }
            outcome.parseMs=phaseClock.restart();
            auto build=v16::buildRuntime(loaded.scene,resolution,
                [this,token](int percent,const QString& description){
                    QMetaObject::invokeMethod(this,[this,token,percent,description]{
                        if(!sceneLoading_||token!=sceneLoadGeneration_)return;
                        sceneLoadProgress_->setValue(percent);
                        startupStage_=description;
                        refreshStartupProgress();
                        canvas_->setPlaceholder(
                            QStringLiteral("CSE WARP V17\nChargement de la scène…\n%1")
                                .arg(description));
                    },Qt::QueuedConnection);
                });
            outcome.runtimeMs=phaseClock.restart();
            if(!build){outcome.error=build.error;return outcome;}
            outcome.runtime=std::make_shared<v16::Runtime>(std::move(build.runtime));
            if(outcome.objectScene&&outcome.cupolaTravelValid){
                for(const QString& sourceId:outcome.cupolaSourceIds){
                    const v16::ObjectInfo* match=nullptr;
                    for(const auto& candidate:outcome.runtime->objects){
                        if(candidate.id.compare(sourceId,Qt::CaseInsensitive)!=0)continue;
                        if(match){
                            outcome.objectSceneError=QStringLiteral(
                                "plusieurs objets runtime correspondent à %1").arg(sourceId);
                            match=nullptr;
                            break;
                        }
                        match=&candidate;
                    }
                    if(!match||match->firstTriangle<0||match->triangleCount<=0||
                       int64_t(match->firstTriangle)+int64_t(match->triangleCount)>
                           int64_t(outcome.runtime->renderScene.obj.size())){
                        if(outcome.objectSceneError.isEmpty())
                            outcome.objectSceneError=QStringLiteral(
                                "pièce décrite absente ou sans triangles dans le runtime : %1").arg(sourceId);
                        outcome.cupolaTravelValid=false;
                        break;
                    }
                }
            }
            outcome.database=std::make_shared<const v16::SceneDatabase>(std::move(loaded.scene));
            cse::v17render::prepareEscargotScene(*outcome.runtime);
            outcome.opticalMs=phaseClock.elapsed();
            return outcome;
        }));
    }
    void finishSceneLoad(){
        if(loadWatcher_.isRunning())return; // an older completion was queued
        const SceneLoadOutcome outcome=loadWatcher_.result();
        if(outcome.generation!=sceneLoadGeneration_ || !queuedScenePath_.isEmpty()){
            if(!queuedScenePath_.isEmpty())beginSceneLoad();
            return; // obsolete load; never apply its resources to new scene
        }
        qInfo().noquote()<<"[WARP startup] scene="<<outcome.path
            <<"parse_ms="<<outcome.parseMs<<"runtime_ms="<<outcome.runtimeMs
            <<"optical_prepare_ms="<<outcome.opticalMs;
        if(!outcome.error.isEmpty()||!outcome.runtime||!outcome.database){
            const QString details=QStringLiteral("%1\n%2")
                .arg(QDir::toNativeSeparators(outcome.path),outcome.error);
            qWarning().noquote()<<details;
            QString fallback=std::exchange(startupFallbackPath_,QString{});
            // Keep one last packaged-scene fallback after the profile's first
            // candidate fails. A corrupt newer cache must not block startup.
            const auto usableFallback=[&](const QString& candidate){
                return !candidate.isEmpty()&&QFileInfo(candidate).isFile()&&
                    QFileInfo(candidate).absoluteFilePath()!=QFileInfo(outcome.path).absoluteFilePath();
            };
            if(!usableFallback(fallback))fallback.clear();
            if(fallback.isEmpty()&&profileRoot_.isEmpty())
                fallback=std::exchange(commonScenePath_,QString{});
            if(!usableFallback(fallback))
                fallback=std::exchange(emergencyScenePath_,QString{});
            if(usableFallback(fallback)){
                qWarning().noquote()<<"Retrying startup with"<<fallback;
                if(!profileRoot_.isEmpty())profileNotice_=QStringLiteral("Profil invalide — MASTER locale de secours");
                // Do not replace loadWatcher_'s future from inside its own
                // finished callback. Queue the retry after that signal unwinds.
                QTimer::singleShot(0,this,[this,fallback]{
                    if(!closingRequested_)openScene(fallback);
                });
                return;
            }
            const QString pendingScene=property("v17.pendingSceneUpdatePath").toString();
            if(!pendingScene.isEmpty() &&
               QFileInfo(pendingScene).absoluteFilePath()==QFileInfo(outcome.path).absoluteFilePath())
                setProperty("v17.pendingSceneUpdatePath",QString());
            sceneLoading_=false;
            if(!profileRoot_.isEmpty())profileUnavailable_=true;
            finishStartupProgress(QStringLiteral("scene_load_error"));
            cameraBox_->setEnabled(bool(runtime_)&&!profileUnavailable_);
            if(explorationButton_)explorationButton_->setEnabled(bool(runtime_)&&!profileUnavailable_);
            canvas_->setPlaceholder(QStringLiteral("Chargement impossible : %1").arg(outcome.error));
            statusBar()->showMessage(QStringLiteral("Erreur de chargement : %1").arg(outcome.error));
            QMessageBox::warning(this,QStringLiteral("Chargement de la scène"),details);
            return;
        }
        startupFallbackPath_.clear();
        const auto replacement=outcome.runtime;
        // Apply a complete, validated runtime in one GUI-thread transaction.
        renderSerial_->fetch_add(1);
        pending_=false;
        runtime_=replacement;
        sceneCupolaTravel_=outcome.cupolaTravel;
        sceneCupolaLeafSourceIds_=outcome.cupolaSourceIds;
        sceneCupolaTravelValid_=outcome.cupolaTravelValid;
        sceneObjectScene_=outcome.objectScene;
        sceneObjectDescriptorPresent_=outcome.objectSceneDescriptorPresent;
        sceneObjectDescriptorError_=outcome.objectSceneError;
        bindVerrierePhysics();
        sceneDatabase_=outcome.database;
        lastImage_=QImage{};
        canvas_->setImage(QImage{});  // Do not keep displaying an old scene.
        canvas_->enableSkyCompositing(false);
        renderTimeLabel_->setText(QStringLiteral("Dernier rendu : —"));
        materialLabel_->setText(QStringLiteral("Sélectionner un matériau dans le catalogue"));
        const QString sceneRevision=outcome.database->revision.trimmed();
        sceneRevision_=sceneRevision;
        if(sceneRevisionLabel_){
            const QString geometry=cse::scene_profiles::read(QFileInfo(outcome.path).absolutePath()+QStringLiteral("/Z_SCENE_PROFILE.json")).value("geometryRevision").toString();
            QString label=QStringLiteral("Scène %1").arg(geometry.isEmpty()?sceneRevision:geometry);
            if(!profileRoot_.isEmpty())label+=QStringLiteral(" / ")+(profileNotice_.contains(QStringLiteral("MASTER"))?QStringLiteral("MASTER secours"):requestedProfile_.toUpper());
            sceneRevisionLabel_->setText(label);sceneRevisionLabel_->setToolTip(profileNotice_.isEmpty()?outcome.path:profileNotice_+QStringLiteral("\n")+outcome.path);
        }
        updateBackendWindowTitle();
        const QString revisionSuffix=sceneRevision.isEmpty()?QStringLiteral("Scène sans révision"):QStringLiteral("Scène %1").arg(sceneRevision);
        setWindowTitle(QStringLiteral("CSE WARP Beta X V%1 — %2 — %3")
            .arg(CSE_WARP_PRODUCT_VERSION).arg(runtime_->title,revisionSuffix));
        sunHour_->blockSignals(true);
        sunHour_->setValue(double(runtime_->daylightHour));
        dayNightCycleBox_->setText(QStringLiteral("Simulation jour/nuit (24 h en %1 min)").arg(runtime_->solarPolicy.cycleSeconds/60.0,0,'g',4));
        sunHour_->blockSignals(false);
        scenePath_=outcome.path;
        loadSceneScripts(scenePath_,sceneRevision);
        const QString pendingScene=property("v17.pendingSceneUpdatePath").toString();
        if(!pendingScene.isEmpty() &&
           QFileInfo(pendingScene).absoluteFilePath()==QFileInfo(scenePath_).absoluteFilePath()){
            QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
            settings.setValue(QStringLiteral("SceneReflect/InstalledLatestPath"),scenePath_);
            settings.remove(QStringLiteral("Scene/DeferredRevision"));
            setProperty("v17.pendingSceneUpdatePath",QString());
        }
        refreshRadioForScene(scenePath_);
        setRasterGiCachePath(std::filesystem::path(
            (scenePath_+QStringLiteral(".m3dgi")).toStdWString()));
        if(bakeGiButton_)bakeGiButton_->setEnabled(true);
        materialsPath_.clear();
        for(const auto& sector:outcome.database->sectors){
            const auto entries=sector.resources.value(QStringLiteral("materials"));
            if(!entries.isEmpty()){
                materialsPath_=QDir(QFileInfo(outcome.path).absolutePath()).absoluteFilePath(entries.front().path);
                break;
            }
        }
        selectedMaterial_=-1;
        cameraBox_->blockSignals(true);
        cameraBox_->clear();
        const QVector<QString> preferredCameraIds{
            QStringLiteral("v4_place"),QStringLiteral("v4_aerienne"),
            QStringLiteral("v6_monument_contrechamp"),QStringLiteral("v7_pool_fresco"),
            QStringLiteral("v4_hall"),QStringLiteral("v523_cupola_exterieure"),
            QStringLiteral("v523_cupola_interieure"),QStringLiteral("v523_cupola_arriere"),
            QStringLiteral("v600_garden_view")};
        QVector<int> visibleCameras;
        for(const QString& id:preferredCameraIds){
            for(int i=0;i<runtime_->cameras.size();++i){
                if(runtime_->cameras[i].id==id){visibleCameras.append(i);break;}
            }
        }
        if(visibleCameras.isEmpty()){
            for(int i=0;i<std::min(9,int(runtime_->cameras.size()));++i)visibleCameras.append(i);
        }
        for(int i:visibleCameras){
            QString name=runtime_->cameras[i].name;
            name.remove(QRegularExpression(QStringLiteral("^V\\d+(?:\\.\\d+)?\\s*[·—-]\\s*"),
                                           QRegularExpression::CaseInsensitiveOption));
            cameraBox_->addItem(name,i);
        }
        // Preserve original quick-camera numbering. This engine-side pose is
        // scoped to the civic scene revision; no scene resources are rewritten.
        if(useDefaultShowcaseProfile() && sceneRevision==QStringLiteral("V17.634") &&
           QFileInfo(outcome.path).fileName()==QStringLiteral("scene.json") &&
           QFileInfo(outcome.path).absolutePath().endsWith(QStringLiteral("/benchmark-civic"),Qt::CaseInsensitive)){
            v16::CameraPreset pool;
            pool.id=QStringLiteral("v17_showcase_pool_634");
            pool.name=QStringLiteral("Piscine — référence V17.031");
            pool.eye={29.90612030029297f,2.245000123977661f,-18.339569091796875f};
            pool.target={29.043092727661133f,2.286057472229004f,-18.843053817749023f};
            pool.fov=61.f;
            const int sourceIndex=int(runtime_->cameras.size());
            runtime_->cameras.append(pool);
            cameraBox_->addItem(pool.name,sourceIndex);
            cameraBox_->setCurrentIndex(cameraBox_->count()-1);
            const QSignalBlocker azimuthBlocker(azimuth_);
            azimuth_->setValue(0);
        }
        for(int i=0;i<quickCameraActions_.size();++i){
            const bool valid=i<visibleCameras.size();
            quickCameraActions_[i]->setEnabled(valid);
            // Full camera names remain in the side selector and tooltip;
            // the toolbar uses compact numbers so DX11 / Vulkan stay visible.
            quickCameraActions_[i]->setText(QString::number(i+1));
            quickCameraActions_[i]->setToolTip(valid ? QStringLiteral("Vue %1 — touche %2")
                .arg(cameraBox_->itemText(i)).arg(i+1) : QString());
        }
        cameraBox_->blockSignals(false);
        if(profileViewRestorePending_){
            profileCameraPose_.id=QStringLiteral("warp_backend_comparison_view");
            profileCameraPose_.name=QStringLiteral("Vue conservée — comparaison backend");
            const int preservedCameraIndex=int(runtime_->cameras.size());
            runtime_->cameras.append(profileCameraPose_);
            {
                const QSignalBlocker cameraBlocker(cameraBox_);
                const QSignalBlocker azimuthBlocker(azimuth_);
                cameraBox_->addItem(profileCameraPose_.name,preservedCameraIndex);
                cameraBox_->setCurrentIndex(cameraBox_->count()-1);
                azimuth_->setValue(0);
            }
            runtime_->daylightHour=profileSolarHour_;
            sunHour_->blockSignals(true);
            sunHour_->setValue(double(profileSolarHour_));
            sunHour_->blockSignals(false);
            if(dayNightCycleBox_&&dayNightCycleBox_->isChecked()){
                dayNightOriginHour_=profileSolarHour_;
                dayNightClock_.restart();
                dayNightTimer_.start();
            }
            profileViewRestorePending_=false;
        }
        updateCameraHud();
        populateTrees(*outcome.database);
        statusBar()->showMessage(QStringLiteral("%1 — %2 objets, %3 triangles, %4 matériaux, PBR %5 px")
            .arg(runtime_->title)
            .arg(runtime_->objects.size())
            .arg(runtime_->renderScene.obj.size())
            .arg(runtime_->renderScene.mat.size())
            .arg(runtime_->textureResolution));
        // Explicit stress/benchmark profiles retain their legacy GPU backend.
        const bool isStressScene=QFileInfo(outcome.path).absolutePath().endsWith(
            QStringLiteral("/benchmark-civic"),Qt::CaseInsensitive);
        const bool extremeStress=QFileInfo(outcome.path).fileName()
            ==QStringLiteral("scene-extreme.json");
        // Explicit Vulkan benchmark override; ordinary launches keep the selected backend.
        const bool vulkanProfile=isStressScene &&
            qEnvironmentVariable("CSE_WARP_VK_PROFILE_MODE")==QStringLiteral("1");
#if defined(_WIN32) && M3D_V17_VULKAN_ENABLED
        if(vulkanProfile){
            directDisplayBox_->setChecked(true);
            backendBox_->setCurrentIndex(int(cse::v17render::Backend::Vulkan)); // Vulkan Raster, native WSI
            dayNightCycleBox_->setChecked(true); // exercise solar/shadow updates
        }else
#endif
        if(isStressScene&&!useDefaultShowcaseProfile()){
#ifdef _WIN32
            backendBox_->setCurrentIndex(int(cse::v17render::Backend::D3D11Raster));
#elif M3D_V17_VULKAN_ENABLED
            backendBox_->setCurrentIndex(int(cse::v17render::Backend::Vulkan));
#else
            backendBox_->setCurrentIndex(int(cse::v17render::Backend::Cpu));
#endif
        }
        if(qEnvironmentVariable("CSE_WARP_NRU_DX11")==QStringLiteral("1"))backendBox_->setCurrentIndex(int(cse::v17render::Backend::D3D11Raster));
        sceneLoading_=false;
        cse::runtime_log::write(QStringLiteral("Scène"),cse::runtime_log::Level::Essential,
            QStringLiteral("Scène %1 chargée : %2 objets, %3 triangles, descripteur objet %4.")
                .arg(sceneRevision)
                .arg(static_cast<qulonglong>(runtime_->objects.size()))
                .arg(static_cast<qulonglong>(runtime_->renderScene.obj.size()))
                .arg(sceneObjectDescriptorPresent_?QStringLiteral("présent"):QStringLiteral("absent")));
        selectBackendOutputWindow();
        canvas_->setPlaceholder(extremeStress
            ?QStringLiteral("Scène extrême chargée. Cliquez sur Calculer l'image pour lancer le rendu.")
            :QStringLiteral("Scène chargée. Calcul de la première image…"));
        if(extremeStress)finishStartupProgress(QStringLiteral("manual_render_required"));
        else {
            startupStage_=QStringLiteral("Première image / GPU");
            sceneLoadProgress_->setRange(0,0); // unknown duration: never fake a percentage
            refreshStartupProgress();
        }
        cameraBox_->setEnabled(true);
        if(explorationButton_)explorationButton_->setEnabled(true);
        if(!profileNotice_.isEmpty()){qWarning().noquote()<<profileNotice_;statusBar()->showMessage(profileNotice_,15000);}
        if(!extremeStress)requestRender();
        else statusBar()->showMessage(QStringLiteral(
            "Profil extrême : rendu manuel conseillé pour limiter la consommation mémoire."));
        const auto arguments=QCoreApplication::arguments();
        const bool smokeRun=std::any_of(arguments.cbegin(),arguments.cend(),
            [](const QString& arg){return arg.startsWith(QStringLiteral("--smoke-"));});
        // Queue the asynchronous release check immediately after the first scene
        // render is requested. Network work does not block the first image; an
        // installed update is selected automatically on the next launch.
        if(!smokeRun&&!qEnvironmentVariableIsSet("CSE_WARP_LT2_BENCH_OUTPUT"))
            QTimer::singleShot(1000,this,[this]{checkForLatestScene();});
    }
    void populateTrees(const v16::SceneDatabase& database){
        sceneTree_->clear();resourceTree_->clear();
        QHash<QString,QTreeWidgetItem*> nodes;
        auto* root=new QTreeWidgetItem(sceneTree_,{database.name,QStringLiteral("V16")});
        nodes.insert(QString(),root);
        for(const auto& object:runtime_->objects){
            QString walk;
            QTreeWidgetItem* parent=root;
            for(const auto& part:object.parent.split('/',Qt::SkipEmptyParts)){
                walk+=QStringLiteral("/")+part;
                if(!nodes.contains(walk))nodes.insert(walk,new QTreeWidgetItem(parent,{part,QStringLiteral("Groupe")}));
                parent=nodes.value(walk);
            }
            auto* leaf=new QTreeWidgetItem(parent,{object.id,object.material});
            leaf->setData(0,Qt::UserRole,object.material);
        }
        for(const auto& sector:database.sectors){
            for(auto it=sector.resources.constBegin();it!=sector.resources.constEnd();++it){
                auto* category=new QTreeWidgetItem(resourceTree_,{it.key(),sector.id});
                for(const auto& resource:it.value())
                    new QTreeWidgetItem(category,{QFileInfo(resource.path).fileName(),resource.path});
            }
        }
        auto* catalog=new QTreeWidgetItem(resourceTree_,{QStringLiteral("Catalogue des matériaux"),QStringLiteral("partagés")});
        for(auto it=runtime_->materialIndex.cbegin();it!=runtime_->materialIndex.cend();++it){
            const auto& m=runtime_->renderScene.mat[size_t(it.value())];
            auto* leaf=new QTreeWidgetItem(catalog,{it.key(),QStringLiteral("PBR partagé")});
            leaf->setData(0,Qt::UserRole,it.key());
            auto addChannel=[&](const QString& label,size_t count,int size){
                auto* channel=new QTreeWidgetItem(leaf,{label,
                    QStringLiteral("%1² → 1² / %2 mipmaps").arg(size).arg(count)});
                channel->setData(0,Qt::UserRole,it.key());
            };
            if(!m.colorMip.empty())addChannel(QStringLiteral("Albedo — sRGB"),m.colorMip.size(),int(m.colorMip.front().size));
            if(!m.normalMip.empty())addChannel(QStringLiteral("Normal — linéaire"),m.normalMip.size(),int(m.normalMip.front().size));
            if(!m.roughnessMip.empty())addChannel(QStringLiteral("Rugosité — linéaire"),m.roughnessMip.size(),int(m.roughnessMip.front().size));
            new QTreeWidgetItem(leaf,{QStringLiteral("Métallicité"),QString::number(m.metallic,'f',2)});
            new QTreeWidgetItem(leaf,{QStringLiteral("Transmission"),QString::number(m.transmissionPercent)});
        }
        sceneTree_->expandToDepth(2);
        resourceTree_->expandToDepth(0);
        catalog->setExpanded(true);
    }

    bool vulkanDirectAvailable() const{
#if defined(_WIN32) && M3D_V17_VULKAN_ENABLED
        return true;
#else
        return false;
#endif
    }
    int selectedLtProfile() const{
        return ltProfileBox_?ltProfileBox_->currentData().toInt():25;
    }
    static int defaultLtProfile(){
        const int chosen=qEnvironmentVariableIntValue("CSE_WARP_LT_PROFILE");
        if(chosen==1||chosen==2||chosen==25)return chosen;
        if(qEnvironmentVariableIsSet("M3D_V17_LUMATRACE2")&&qEnvironmentVariableIntValue("M3D_V17_LUMATRACE2")==0)return 1;
        if(qEnvironmentVariableIntValue("CSE_WARP_LT25_GLOBAL")==1||qEnvironmentVariableIntValue("CSE_WARP_LT25_BENCH")==1)return 25;
        if(qEnvironmentVariableIsSet("M3D_V17_LUMATRACE2_V15")&&qEnvironmentVariableIntValue("M3D_V17_LUMATRACE2_V15")==0)return 2;
        return 25;
    }
    int renderLtProfile() const{
        // Legacy async campaigns retain their explicit environment-controlled A/B switches.
        return qEnvironmentVariableIsSet("CSE_WARP_LT2_BENCH_OUTPUT")?0:selectedLtProfile();
    }
    bool escargotPreference() const{
        if(!backendBox_)return false;
        const int backend=backendBox_->currentIndex();
        if(backend==int(cse::v17render::Backend::LumaTrace)){
            if(selectedLtProfile()==1)return false;
            return selectedLtProfile()==2?lt2EscargotPreference_:lt25EscargotPreference_;
        }
        if(backend==int(cse::v17render::Backend::Vulkan))return vulkan008cEscargotPreference_;
        return dx11EscargotPreference_;
    }
    bool supportsEscargotBackend(int index) const{
        if(index==int(cse::v17render::Backend::Vulkan))return true;
#ifdef _WIN32
        return index==int(cse::v17render::Backend::D3D11Raster)||
               (index==int(cse::v17render::Backend::LumaTrace)&&selectedLtProfile()!=1);
#else
        Q_UNUSED(index);
        return false;
#endif
    }
    QString escargotModeName(int index) const{
        const auto config=cse::v17render::EscargotConfig::read();
        if(index==int(cse::v17render::Backend::Vulkan))
            return config.label()+QStringLiteral(" — SPIR-V Vulkan");
        return config.label();
    }
    void updateEscargotModeLabel(int index){
        if(!escargotBox_)return;
        if(!supportsEscargotBackend(index)){
            escargotBox_->setText(index==int(cse::v17render::Backend::LumaTrace)
                ?QStringLiteral("Z Escargot — indisponible en LT1")
                :QStringLiteral("Z Escargot (F8)"));
            escargotBox_->setToolTip(index==int(cse::v17render::Backend::LumaTrace)
                ?QStringLiteral("Z Escargot est disponible avec LT2 et LT2.5.")
                :QStringLiteral("Indisponible avec ce moteur de rendu."));
            return;
        }
        const QString label=escargotModeName(index);
        escargotBox_->setText(label+QStringLiteral(" (F8)"));
        if(index==int(cse::v17render::Backend::Vulkan)){
            escargotBox_->setToolTip(label+QStringLiteral(" — Module Vulkan expérimental. En cas d’échec, le statut indique le rendu Vulkan standard."));
            return;
        }
        const auto config=cse::v17render::EscargotConfig::read();
        QString description=label+QStringLiteral(" — HLSL pour DX11 et LumaTrace.");
        if(config.sharedLight)
            description+=QStringLiteral(" Le GPU partage l’éclairage entre les miroirs lorsque la scène le permet. Le statut indique le traitement de l’image.");
        else if(config.ze2)
            description+=QStringLiteral(" Les miroirs partagent la recherche des sources. Chaque reflet calcule son éclairage.");
        escargotBox_->setToolTip(description);
    }
    bool escargotSelected() const{
        return backendBox_&&supportsEscargotBackend(backendBox_->currentIndex())&&
               escargotBox_&&escargotBox_->isChecked();
    }
    bool nativeDirectSelected() const{
#ifdef _WIN32
        // Each native backend presents into its own backend-specific top-level
        // ImageView HWND; DXGI and Vulkan never share a target window.
        if(!backendBox_||!directDisplayBox_||!directDisplayBox_->isChecked())return false;
        const int index=backendBox_->currentIndex();
        return (index==4||index==6||(index==5&&vulkanDirectAvailable()))&&
               !nativeDirectFailed_[size_t(index)];
#else
        return false;
#endif
    }
    void focusRenderViewport(){
        if(canvas_){
            canvas_->setFocus(Qt::OtherFocusReason);
            canvas_->raise();
            canvas_->activateWindow();
        }
    }
    void restoreExplorationViewportFocus(){
        if(!exploring_)return;
        // Changing the backend or direct-display mode moves focus between
        // independent top-level views. Rebind mouse-look after Qt activates
        // the newly selected output window.
        releaseMouseLook();
        QTimer::singleShot(0,this,[this]{
            if(!exploring_||closingRequested_)return;
            focusRenderViewport();
            captureMouseLook();
        });
    }
    void arrangeDefaultWindows(){
        if(!canvas_||exploring_||closingRequested_)return;
        QScreen* screen=QGuiApplication::screenAt(frameGeometry().center());
        if(!screen)screen=QGuiApplication::primaryScreen();
        if(!screen)return;
        const QRect area=screen->availableGeometry();
        if(area.width()<850||area.height()<480)return;
        const int band=std::clamp(area.width()/3,410,500);
        // Account for title bars and frame borders; do not overlap the two HWNDs.
        auto place=[](QWidget* widget,const QRect& bounds){
            const QMargins margins=widget->windowHandle()?widget->windowHandle()->frameMargins():QMargins{};
            widget->setGeometry(bounds.marginsRemoved(margins));
        };
        if(renderControlsDock_){renderControlsDock_->show();renderControlsDock_->raise();}
        place(this,QRect(area.right()-band+1,area.top(),band,area.height()));
        canvas_->show();
        place(canvas_,QRect(area.left(),area.top(),area.width()-band,area.height()));
        canvas_->raise();
        raise();
    }
    void arrangeExplorationWindows(){
        if(explorationWindowLayoutActive_||!canvas_)return;
        QScreen* screen=QGuiApplication::screenAt(frameGeometry().center());
        if(!screen)screen=QGuiApplication::primaryScreen();
        if(!screen)return;
        const QRect area=screen->availableGeometry();
        if(area.width()<900||area.height()<500)return;

        explorationSavedMainGeometry_=geometry();
        explorationSavedRenderGeometry_=canvas_->geometry();
        explorationSavedMinimumSize_=minimumSize();
        explorationSavedMainMaximized_=isMaximized();
        explorationSavedMainFullScreen_=isFullScreen();
        explorationSavedRenderMaximized_=canvas_->isMaximized();
        explorationSavedRenderFullScreen_=canvas_->isFullScreen();
        explorationSavedSceneDockVisible_=sceneExplorerDock_&&sceneExplorerDock_->isVisible();
        explorationSavedControlsDockVisible_=renderControlsDock_&&renderControlsDock_->isVisible();
        explorationSavedReviewDockVisible_=anomalyReviewDock_&&anomalyReviewDock_->isVisible();
        explorationSavedMenuVisible_=menuBar()&&menuBar()->isVisible();
        explorationWindowLayoutActive_=true;

        // Compact the controls into the right-hand band; hide secondary panels
        // and keep the renderer in the larger left window.
        if(sceneExplorerDock_)sceneExplorerDock_->hide();
        if(anomalyReviewDock_)anomalyReviewDock_->hide();
        if(renderControlsDock_){
            renderControlsDock_->show();
            renderControlsDock_->raise();
        }
        if(centralWidget())centralWidget()->hide();
        if(menuBar())menuBar()->hide();
        setMinimumSize(360,500);
        const int bandWidth=std::clamp(area.width()/4,380,480);
        const int renderWidth=area.width()-bandWidth;
        const QRect renderRect(area.left(),area.top(),renderWidth,area.height());
        const QRect bandRect(area.left()+renderWidth,area.top(),bandWidth,area.height());
        // setGeometry() does not leave Qt's maximized state. Normalize both
        // top-level windows first so the requested left/right layout takes effect.
        if(canvas_->isMinimized()||canvas_->isMaximized()||canvas_->isFullScreen())
            canvas_->showNormal();
        canvas_->setGeometry(renderRect);
        if(isMinimized()||isMaximized()||isFullScreen())showNormal();
        setGeometry(bandRect);
        show();
        raise();
        canvas_->show();
        focusRenderViewport();
        updateRendererStamp();
        QTimer::singleShot(0,this,[this]{
            if(exploring_&&!closingRequested_){
                focusRenderViewport();
                captureMouseLook();
            }
        });
    }
    void restoreExplorationWindows(){
        if(!explorationWindowLayoutActive_)return;
        explorationWindowLayoutActive_=false;
        setMinimumSize(explorationSavedMinimumSize_);
        if(centralWidget())centralWidget()->show(); // zero-width controls placeholder
        if(menuBar())menuBar()->setVisible(explorationSavedMenuVisible_);
        if(sceneExplorerDock_)sceneExplorerDock_->setVisible(explorationSavedSceneDockVisible_);
        if(renderControlsDock_)renderControlsDock_->setVisible(explorationSavedControlsDockVisible_);
        if(anomalyReviewDock_)anomalyReviewDock_->setVisible(explorationSavedReviewDockVisible_);
        if(!explorationSavedMainGeometry_.isEmpty())setGeometry(explorationSavedMainGeometry_);
        if(canvas_&&!explorationSavedRenderGeometry_.isEmpty())
            canvas_->setGeometry(explorationSavedRenderGeometry_);
        if(explorationSavedMainFullScreen_)showFullScreen();
        else if(explorationSavedMainMaximized_)showMaximized();
        if(canvas_){
            if(explorationSavedRenderFullScreen_)canvas_->showFullScreen();
            else if(explorationSavedRenderMaximized_)canvas_->showMaximized();
        }
        raise();
        activateWindow();
        updateRendererStamp();
    }
    QString describeNativeWindow(quintptr nativeHandle,QSize requested,qreal dpr) const{
#if defined(_WIN32)
        const HWND hwnd=reinterpret_cast<HWND>(nativeHandle);
        DWORD ownerProcess=0;
        const DWORD ownerThread=hwnd?GetWindowThreadProcessId(hwnd,&ownerProcess):0;
        RECT client{};
        const bool hasClient=hwnd&&GetClientRect(hwnd,&client);
        wchar_t className[128]{};
        const int classLength=hwnd?GetClassNameW(hwnd,className,128):0;
        const QString classText=classLength>0
            ?QString::fromWCharArray(className,classLength):QStringLiteral("<indisponible>");
        const auto hinstance=hwnd?GetWindowLongPtrW(hwnd,GWLP_HINSTANCE):0;
        const auto style=hwnd?GetWindowLongPtrW(hwnd,GWL_STYLE):0;
        const auto exStyle=hwnd?GetWindowLongPtrW(hwnd,GWL_EXSTYLE):0;
        return QStringLiteral(
            "HWND=0x%1 IsWindow=%2 ownerThread=%3 process=%4 HINSTANCE=0x%5 "
            "style=0x%6 exStyle=0x%7 class=%8 client=%9x%10 target=%11x%12 DPR=%13")
            .arg(QString::number(qulonglong(nativeHandle),16))
            .arg(hwnd&&IsWindow(hwnd)?1:0)
            .arg(ownerThread).arg(ownerProcess)
            .arg(QString::number(qulonglong(hinstance),16))
            .arg(QString::number(qulonglong(style),16))
            .arg(QString::number(qulonglong(exStyle),16))
            .arg(classText)
            .arg(hasClient?client.right-client.left:0)
            .arg(hasClient?client.bottom-client.top:0)
            .arg(requested.width()).arg(requested.height())
            .arg(dpr,0,'f',3);
#else
        Q_UNUSED(nativeHandle);
        return QStringLiteral("Win32 window diagnostics unavailable; target=%1x%2 DPR=%3")
            .arg(requested.width()).arg(requested.height()).arg(dpr,0,'f',3);
#endif
    }
    QString nativeDiagnosticLogPath() const{
        return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
            +QStringLiteral("/CSE WARP/Diagnostics/V17.523-native-presentation.jsonl");
    }
    void saveNativePresentationDiagnostic(const QString& backend,
                                          const QString& reason,
                                          const QString& windowDetails){
        const QString path=nativeDiagnosticLogPath();
        const QString directory=QFileInfo(path).absolutePath();
        QDir().mkpath(directory);
        QFile file(path);
        if(file.open(QIODevice::WriteOnly|QIODevice::Append|QIODevice::Text)){
            const QJsonObject record{
                {QStringLiteral("time"),QDateTime::currentDateTime().toString(Qt::ISODateWithMs)},
                {QStringLiteral("version"),QStringLiteral("17.523")},
                {QStringLiteral("backend"),backend},
                {QStringLiteral("reason"),reason},
                {QStringLiteral("window"),windowDetails}
            };
            file.write(QJsonDocument(record).toJson(QJsonDocument::Compact));
            file.write("\n");
        }
        const QString summary=reason.isEmpty()
            ?QStringLiteral("cause native non fournie par le backend")
            :reason;
        statusBar()->showMessage(QStringLiteral(
            "%1 direct indisponible ; QImage actif. %2 — diagnostic détaillé : %3. "
            "Décochez puis recochez l’option pour retenter.")
            .arg(backend,summary,path),30000);
    }
    QString requestedRendererStamp() const {
        if(!backendBox_)return QStringLiteral("Rendu en attente");
        const int index=backendBox_->currentIndex();
        QString name=backendBox_->currentText();
        if(index==4)name=QStringLiteral("DirectX 11 Raster");
        else if(index==5)name=QStringLiteral("Vulkan Raster");
        else if(index==6)name=QStringLiteral("LumaTrace");
        if(index==int(cse::v17render::Backend::LumaTrace))
            name+=selectedLtProfile()==1?QStringLiteral(" — LT1"):
                  (selectedLtProfile()==2?QStringLiteral(" — LT2"):QStringLiteral(" — LT2.5"));
        if(escargotSelected())name+=QStringLiteral(" — ")+escargotModeName(index);
        if(index==int(cse::v17render::Backend::LumaTrace)||index==int(cse::v17render::Backend::D3D11Raster)){
            name+=QStringLiteral(" [DX11 %1 / PS %2]").arg(QStringLiteral(CSE_WARP_COMPONENT_DIRECTX11),QStringLiteral(CSE_WARP_COMPONENT_DX11_SHADER));
            if(qEnvironmentVariable("CSE_WARP_ZFLOW_SPECIALIZE_027")==QStringLiteral("1"))name+=QStringLiteral(" [R027 demandé]");
        }
        QSize requestedSize=qualityBox_?qualityBox_->currentData().toSize():QSize{};
        if(!requestedSize.isValid()||requestedSize.isEmpty()){
            requestedSize=canvas_?canvas_->size().boundedTo(QSize(1600,900)):QSize(1000,680);
            requestedSize.setWidth(std::max(64,requestedSize.width()));
            requestedSize.setHeight(std::max(64,requestedSize.height()));
        }
        const bool direct=(index==4||index==5||index==6)&&directDisplayBox_&&directDisplayBox_->isChecked();
        if(direct&&canvas_){
            const qreal dpr=canvas_->devicePixelRatioF();
            requestedSize=QSize(std::max(320,int(canvas_->width()*dpr)),
                                std::max(200,int(canvas_->height()*dpr)));
        }
        if(direct&&index>=0&&index<int(nativeDirectFailed_.size())&&
           nativeDirectFailed_[size_t(index)])
            name+=QStringLiteral(" — direct demandé, QImage actif après échec");
        else name+=direct?QStringLiteral(" — Direct GPU (swapchain)")
                         :QStringLiteral(" — affichage Qt (QImage)");
        name+=QStringLiteral(" — %1×%2 demandé").arg(requestedSize.width()).arg(requestedSize.height());
        return name;
    }
    void positionSnailOverlay(){
        if(!nativeSnailOverlay_||!canvas_)return;
        if(!snailVision_||!escargotSelected()||!nativeDirectSelected()||!canvas_->isVisible()||
           canvas_->isMinimized()||nativeSnailOverlay_->parentWidget()!=canvas_){
            nativeSnailOverlay_->hide();return;
        }
        const QRect target(canvas_->mapToGlobal(QPoint(0,0)),canvas_->size());
        if(nativeSnailOverlay_->geometry()!=target)nativeSnailOverlay_->setGeometry(target);
    }
    void updateRendererStamp(){
        positionSnailOverlay();
        const QString requested=requestedRendererStamp();
        const int index=backendBox_?std::clamp(backendBox_->currentIndex(),0,
            int(backendWindows_.size())-1):0;
        const QString displayed=backendLastRenderer_[size_t(index)];
        const bool pending=requested!=backendLastRequest_[size_t(index)];
        if(canvas_){canvas_->setRendererStamp(displayed,pending?requested:QString{});canvas_->setHudVisible(rendererHudVisible_);}
        if(nativeRendererOverlay_){
            const QString shown=displayed.isEmpty()
                ?QStringLiteral("Affiché : aucun rendu pour l’instant")
                :QStringLiteral("Affiché : %1").arg(displayed);
            const QString waiting=pending
                ?QStringLiteral("Demandé : %1").arg(requested):QString{};
            // Direct swapchain presentation bypasses ImageView::paintEvent,
            // including its camera HUD. Keep the live camera readout on the
            // native output window as well as in the controls status bar.
            const QString camera=rendererHudVisible_&&cameraHudEnabled_&&nativeHudLabel_&&
                    !nativeHudLabel_->text().isEmpty()
                ?nativeHudLabel_->text():QString{};
            QStringList overlayLines;
            overlayLines<<shown;
            if(!waiting.isEmpty())overlayLines<<waiting;
            if(!camera.isEmpty())overlayLines<<camera;
            const QString overlay=overlayLines.join(QStringLiteral("   |   "));
            if(canvas_){
                nativeRendererOverlay_->move(canvas_->mapToGlobal(QPoint(12,12)));
                const int width=std::max(220,canvas_->width()-24);
                nativeRendererOverlay_->setFixedSize(width,26);
                const QFontMetrics metrics(nativeRendererOverlay_->font());
                nativeRendererOverlay_->setText(
                    metrics.elidedText(overlay,Qt::ElideRight,width-20));
            }
            nativeRendererOverlay_->setVisible(rendererHudVisible_&&nativeDirectSelected()&&canvas_&&canvas_->isVisible());
            if(nativeDirectSelected()&&canvas_&&canvas_->isVisible())
                nativeRendererOverlay_->raise();
        }
    }
    void updateBackendWindowTitle(){
        if(!canvas_||!backendBox_)return;
        const QString sceneSuffix=sceneRevision_.isEmpty()?QStringLiteral("Scène —")
            :QStringLiteral("Scène %1").arg(sceneRevision_);
        canvas_->setWindowTitle(QStringLiteral("CSE WARP V%1 — %2 — %3 — fenêtre dédiée")
            .arg(CSE_WARP_PRODUCT_VERSION).arg(sceneSuffix)
            .arg(backendBox_->itemText(outputBackendIndex_)));
    }
    void selectBackendOutputWindow(){
        if(!backendBox_)return;
        const int index=std::clamp(backendBox_->currentIndex(),0,
                                   int(backendWindows_.size())-1);
        const bool backendChanged=outputBackendIndex_!=index;
        if(nativeSnailOverlay_)nativeSnailOverlay_->hide();
        const QRect explorationRenderGeometry=canvas_?canvas_->geometry():QRect{};
        outputBackendIndex_=index;
        canvas_=backendWindows_[size_t(index)];
        if(backendChanged&&exploring_){
            resetPacing();
            canvas_->setFpsOverlay(0.0,true);
            updateExplorationRenderTime();
        }
        // Keep the native status overlay owned and stacked with the renderer
        // HWND, not with the controls window on the other side of the screen.
        if(nativeRendererOverlay_&&nativeRendererOverlay_->parentWidget()!=canvas_)
            nativeRendererOverlay_->setParent(canvas_,
                Qt::Tool|Qt::FramelessWindowHint|Qt::WindowDoesNotAcceptFocus);
        updateBackendWindowTitle();
        const bool direct=nativeDirectSelected();
        if(backendChanged||direct){
            // The global export/sky state belongs to the selected output.
            // Never carry another backend's QImage into this window.
            lastImage_=QImage{};
            hasRenderedPose_=false;
            canvas_->setImage(QImage{});
            canvas_->enableSkyCompositing(false);
            backendLastRenderer_[size_t(index)].clear();
            backendLastRequest_[size_t(index)].clear();
        }
        for(int i=0;i<int(backendWindows_.size());++i){
            auto* view=backendWindows_[size_t(i)];
            if(!view)continue;
            const bool preserveInFlightPresent=watcher_.isRunning()&&
                activeRenderDirect_&&i==activeRenderBackend_;
            view->setNativePresentation((i==index&&direct)||preserveInFlightPresent);
            if(i==index){
                if(isVisible()){
                    // Preserve the established left render pane when the
                    // user changes backend during an active exploration.
                    if(backendChanged&&!explorationRenderGeometry.isEmpty())
                        view->setGeometry(explorationRenderGeometry);
                    if(view->isMinimized())view->showNormal();
                    else view->show();
                    view->raise();
                }
            }else view->hide();
        }
        updateRendererStamp();
        if(direct){
            statusBar()->showMessage(QStringLiteral(
                "Fenêtre backend dédiée — affichage GPU direct (swapchain), sans QImage ; "
                "décocher pour les captures PNG"),7000);
        }
    }
    void resetPacing(){
        pacingSamples_.clear();
        pacingRejected_=0;
        pacingQueued_=0;
        lastPresentMs_=-1;
        lastCompletedRenderMs_=0.0;
        fpsFiltered_=0.0;
        presentIntervalFilteredMs_=0.0;
        pacingClock_.restart();
    }
    void updateExplorationRenderTime(){
        if(!exploring_||!renderTimeLabel_)return;
        const QString cadence=fpsFiltered_>0.0
            ?QStringLiteral("%1 FPS").arg(fpsFiltered_,0,'f',1)
            :QStringLiteral("FPS —");
        renderTimeLabel_->setText(QStringLiteral("%1 · rendu %2 ms")
            .arg(cadence).arg(lastCompletedRenderMs_,0,'f',1));
        renderTimeLabel_->setToolTip(QStringLiteral(
            "Cadence lissée des notifications de présentation (Qt ou swapchain). "
            "Ne mesure pas directement le balayage de l'écran ni le temps GPU. "
            "Rendu : durée rapportée par le moteur, distincte de la cadence."));
    }
    void collectTelemetry(const Result& outcome){
        auto& telemetry=cse::telemetry::session();
        if(!telemetry.enabled())return;
        if(!outcome.error.isEmpty()){
            telemetry.event("render_error",QJsonObject{{"backend",outcome.backendIndex},
                {"native_failure",!outcome.nativeFailure.isEmpty()}});
            return;
        }
        if(outcome.generation!=renderSerial_->load()||sceneLoading_||outcome.backendIndex!=backendBox_->currentIndex())return;
        if(!outcome.nativeFailure.isEmpty())
            telemetry.event("render_native_fallback",QJsonObject{{"backend",outcome.backendIndex},
                {"reason",outcome.nativeFailure}});
        if(outcome.featureFallback)
            telemetry.event("render_feature_fallback",QJsonObject{{"backend",outcome.backendIndex},
                {"reason",outcome.featureFailure}});
        if(!outcome.directPresented&&outcome.image.isNull())return;
        const auto& t=outcome.telemetryStats;
        const QString scene=sceneRevisionLabel_?sceneRevisionLabel_->text():QString();
        telemetry.record(outcome.milliseconds,outcome.telemetryWallMs,t.gpuTimingValid,t.gpuTotalMs,outcome.backendIndex,scene,[&]{
            cse::telemetry::SnapshotContext context;
            const auto quality=rasterQualitySettings();
            context.msaa=int(quality.msaaSamples);context.anisotropy=int(quality.anisotropy);
            context.textureResolution=textureResolution_;context.ramPercent=systemMemoryLoadPercent();
            context.queued=pacingQueued_;context.rejected=pacingRejected_;
            if(runtime_){context.sceneValid=true;context.triangles=runtime_->renderScene.obj.size();context.materials=runtime_->renderScene.mat.size();context.lights=runtime_->renderScene.lights.size();}
            return cse::telemetry::frameSnapshot(outcome,scene,context);
        });
    }
    void recordImagePresented(){
        if(firstImagePending_&&!sceneLoading_&&!profileResolving_&&!profileUnavailable_){
            if(firstApplicationFrame_){qInfo().noquote()<<"[WARP startup] application_to_first_present_ms="<<applicationStartupClock_.elapsed();firstApplicationFrame_=false;}
            finishStartupProgress(QStringLiteral("first_frame_presented"));
        }
        cse::telemetry::session().presented();
        if(!pacingClock_.isValid())pacingClock_.start();
        const qint64 ms=pacingClock_.elapsed();
        if(exploring_){
            cse::pacing::Sample sample{};
            sample.timestampMs=ms;
            sample.intervalMs=lastPresentMs_>=0?double(ms-lastPresentMs_):0.0;
            sample.renderMs=lastCompletedRenderMs_;
            sample.pendingRequests=unsigned(pacingQueued_);
            pacingSamples_.push(sample);
            const double interval=lastPresentMs_>=0?double(ms-lastPresentMs_):0.0;
            if(interval>=1.0){
                presentIntervalFilteredMs_=presentIntervalFilteredMs_==0.0
                    ?interval:(presentIntervalFilteredMs_*.72+interval*.28);
                fpsFiltered_=1000.0/presentIntervalFilteredMs_;
                canvas_->setFpsOverlay(fpsFiltered_,true);
                if(nativeFpsLabel_)nativeFpsLabel_->setText(
                    QStringLiteral("%1 FPS").arg(fpsFiltered_,0,'f',1));
            }
            updateExplorationRenderTime();
        }
        lastPresentMs_=ms;
    }
    void exportPacing(){
        if(pacingSamples_.empty()){
            QMessageBox::information(this,QStringLiteral("Benchmark fluidité"),
                QStringLiteral("Démarrer l'exploration et se déplacer avant d'exporter."));
            return;
        }
        const QString root=QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
            +QStringLiteral("/CSE WARP/Benchmarks");
        QDir().mkpath(root);
        const QString name=QStringLiteral("V%1-PACING-").arg(CSE_WARP_PRODUCT_VERSION)
            +QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-hhmmss"));
        const auto samples=pacingSamples_.snapshot();
        const auto stats=cse::pacing::summarize(samples,pacingRejected_,pacingQueued_);
        QJsonArray records;
        QString csv=QStringLiteral("timestamp_ms,present_interval_ms,render_ms,requests_queued\n");
        for(const auto& sample:samples){
            records.push_back(QJsonObject{
                {"timestampMs",double(sample.timestampMs)},
                {"presentIntervalMs",sample.intervalMs},
                {"renderMs",sample.renderMs},
                {"queuedRequests",int(sample.pendingRequests)}
            });
            csv+=QStringLiteral("%1,%2,%3,%4\n")
                .arg(sample.timestampMs).arg(sample.intervalMs,0,'f',3)
                .arg(sample.renderMs,0,'f',3).arg(sample.pendingRequests);
        }
        const QJsonObject summary{
            {"version",QStringLiteral(CSE_WARP_PRODUCT_VERSION)},
            {"scene",scenePath_},
            {"backend",backendBox_->currentText()},
            {"frameCount",int(stats.frames)},
            {"medianPresentMs",stats.medianPresentMs},
            {"meanPresentMs",stats.meanPresentMs},
            {"p95PresentMs",stats.p95PresentMs},
            {"p99PresentMs",stats.p99PresentMs},
            {"worstPresentMs",stats.worstPresentMs},
            {"medianRenderMs",stats.medianRenderMs},
            {"stutterPercent",stats.stutterPercent},
            {"queuedRequests",double(stats.queued)},
            {"invalidatedFrames",double(stats.invalidated)},
            {"zPrepass",cse::v17render::isRaster(backendBox_->currentIndex())
                &&qEnvironmentVariable("M3D_V17_DISABLE_Z_PREPASS")!=QStringLiteral("1")
                &&qEnvironmentVariable("M3D_V17_EXPERIMENT_Z_PREPASS")!=QStringLiteral("0")},
            {"lightAabbCull",qEnvironmentVariable("M3D_V17_DISABLE_LIGHT_AABB_CULL")!=QStringLiteral("1")
                &&qEnvironmentVariable("M3D_V17_EXPERIMENT_LIGHT_AABB_CULL")!=QStringLiteral("0")}
        };
        QFile jsonFile(root+QStringLiteral("/")+name+QStringLiteral(".json"));
        QFile csvFile(root+QStringLiteral("/")+name+QStringLiteral(".csv"));
        if(!jsonFile.open(QIODevice::WriteOnly) || !csvFile.open(QIODevice::WriteOnly)){
            QMessageBox::warning(this,QStringLiteral("Benchmark"),QStringLiteral("Impossible d'écrire les résultats."));
            return;
        }
        jsonFile.write(QJsonDocument(QJsonObject{{"summary",summary},{"frames",records}}).toJson());
        csvFile.write(csv.toUtf8());
        statusBar()->showMessage(QStringLiteral("Benchmark fluidité exporté : %1").arg(root),12000);
    }
    QSize renderDimensions(bool directPresent,ImageView* outputView) const {
        if(directPresent&&!lt2BenchOutput_.isEmpty()&&lt2BenchPhase_>=0&&lt2ProfileSize_.isValid())return lt2ProfileSize_;
        QSize renderSize=qualityBox_->currentData().toSize();
        if(!renderSize.isValid()||renderSize.isEmpty()){
            renderSize=outputView->size().boundedTo(QSize(1600,900));
            renderSize.setWidth(std::max(64,renderSize.width()));
            renderSize.setHeight(std::max(64,renderSize.height()));
        }
        if(directPresent&&outputView){
            const qreal dpr=outputView->devicePixelRatioF();
            const QSize logicalSize=outputView->size();
            renderSize=QSize(std::max(320,int(logicalSize.width()*dpr)),
                             std::max(200,int(logicalSize.height()*dpr)));
        }
        return renderSize;
    }
    bool lt2PreparationEnabled(){
#ifdef _WIN32
        // Experimental branch: enabled for native LT2 only. Explicit 0
        // restores the legacy sequential path for an A/B measurement.
        static const bool enabled=!qEnvironmentVariableIsSet("CSE_WARP_LT2_ASYNC_PREPARE")||
            qEnvironmentVariableIntValue("CSE_WARP_LT2_ASYNC_PREPARE")==1;
        return enabled&&selectedLtProfile()>1&&
            backendBox_&&cse::v17render::isLumaTrace(backendBox_->currentIndex())&&nativeDirectSelected();
#else
        return false;
#endif
    }
    void prepareLt2NextPose(){
        if(closingRequested_||sceneLoading_||!runtime_||!canvas_||
           runtime_->cameras.isEmpty()||!watcher_.isRunning()||
           !activeRenderDirect_||!cse::v17render::isLumaTrace(activeRenderBackend_)||
           !lt2PreparationEnabled())return;
        const QSize size=renderDimensions(true,canvas_);
        // The current generation is never advanced by speculation. Capture the
        // latest real input, not a predicted position. A later update replaces it.
        const auto key=cse::lt2::CameraKey::from(activeCameraPose(),size.width(),size.height(),
                                                renderSerial_->load()+1,lt2VisibilityExchange_->snapshot(),
                                                escargotSelected()?lt2VisibilityExchange_->opticalSnapshot():nullptr,renderLtProfile());
        if(key.valid())lt2Preparation_.submit(key);
    }
    void requestRender(){
        if(backendBox_&&backendBox_->currentIndex()==int(cse::v17render::Backend::NoRenderUltimate)){
            statusBar()->showMessage(QStringLiteral("NRU012 indisponible dans cette version de WARP."));return;
        }
        updateRendererStamp();
        if(profileResolving_||profileUnavailable_||sceneLoading_||!runtime_||runtime_->cameras.isEmpty())return;
        if(!profileRoot_.isEmpty()&&backendBox_&&requestedProfile_!=cse::scene_profiles::profileForBackend(backendBox_->currentIndex()))return;
        // Select the persistent top-level output HWND dedicated to this backend
        // before creating its DXGI/Vulkan surface.
        if(backendBox_){
            const int selected=std::clamp(backendBox_->currentIndex(),0,
                                          int(backendWindows_.size())-1);
            if(canvas_!=backendWindows_[size_t(selected)]||!canvas_->isVisible()||
               canvas_->nativePresentation()!=nativeDirectSelected())
                selectBackendOutputWindow();
        }
        if(nativeDirectSelected()){
            if(!canvas_->isVisible())
                selectBackendOutputWindow();
            const QSize target=canvas_->size();
            const bool ready=canvas_->isVisible() &&
                target.width()>=320 && target.height()>=200 &&
                canvas_->testAttribute(Qt::WA_NativeWindow);
            if(!ready){
                if(++nativeReadyAttempts_>40){
                    nativeReadyAttempts_=0;
                    // Keep the requested mode checked, latch this backend to
                    // QImage, and allow the user to retry by toggling it.
                    const int failedBackend=backendBox_->currentIndex();
                    if(failedBackend>=0&&failedBackend<int(nativeDirectFailed_.size())){
                        nativeDirectFailed_[size_t(failedBackend)]=true;
                        nativeDirectFailureReason_[size_t(failedBackend)]=
                            QStringLiteral("La fenêtre n’a pas fourni un HWND visible aux dimensions requises.");
                    }
                    const QString backend=failedBackend==5?QStringLiteral("Vulkan"):
                        (failedBackend==6?QStringLiteral("LumaTrace"):QStringLiteral("DX11"));
                    const QString windowDetails=describeNativeWindow(
                        quintptr(canvas_->winId()),target,canvas_->devicePixelRatioF());
                    if(failedBackend>=0&&failedBackend<int(nativeDirectFailureReason_.size()))
                        saveNativePresentationDiagnostic(
                            backend,nativeDirectFailureReason_[size_t(failedBackend)],windowDetails);
                    selectBackendOutputWindow();
                    QTimer::singleShot(0,this,[this]{
                        if(!closingRequested_&&!sceneLoading_&&runtime_)requestRender();
                    });
                }else if(!nativeReadyRetryQueued_){
                    nativeReadyRetryQueued_=true;
                    QTimer::singleShot(50,this,[this]{
                        nativeReadyRetryQueued_=false;
                        if(!closingRequested_&&!sceneLoading_&&runtime_)
                            requestRender();
                    });
                }
                return;
            }
            nativeReadyAttempts_=0;
        }
        const auto serial=renderSerial_;
        if(physicsGeometryWatcher_.isRunning()){
            pending_=true;
            return;
        }
        if(watcher_.isRunning()){
            pending_=true; // Camera movement must not invalidate a finished image.
            ++pacingQueued_;
            prepareLt2NextPose();
            return;
        }
        const uint64_t token=serial->fetch_add(1)+1;
        auto snapshot=runtime_;
        ImageView* const outputView=canvas_;
        const int requestedBackend=backendBox_->currentIndex();
        const bool directPresent=nativeDirectSelected();
        activeRenderBackend_=requestedBackend;
        activeRenderDirect_=directPresent;
        // V17.493 uses an independent 30 Hz Qt sky compositor. Vulkan WSI
        // bypasses that QWidget, so sample the SAME monotonic solar clock on
        // each native frame rather than the slower 1.5 s UI spinbox timer.
        // Never modify the approved solarMotion() or walking controller.
        const int backend=backendBox_->currentIndex();
        const float renderHour=(directPresent && dayNightCycleBox_ &&
                                dayNightCycleBox_->isChecked() && dayNightClock_.isValid())
            ?float(cse::weather::cycleHour(dayNightOriginHour_,
                              double(dayNightClock_.elapsed())/1000.0,snapshot->solarPolicy.cycleSeconds))
            :snapshot->daylightHour;
        // Z Shadow 001: deliberately lock a daylight projection during the
        // animated cycle. Live sun/sky intensity and material lighting still
        // follow renderHour. Manual time changes use deterministic 15-minute bins.
        const bool animatedDayNight=dayNightCycleBox_&&dayNightCycleBox_->isChecked();
        const float shadowHour=cse::weather::shadowHour(renderHour,animatedDayNight,snapshot->solarPolicy);
        auto preset=activeCameraPose();
        updateCameraHud();
        const QSize renderSize=renderDimensions(directPresent,outputView);
        const int w=renderSize.width(),h=renderSize.height();
        const quintptr nativeHandle=directPresent?quintptr(outputView->winId()):0;
        const qreal nativeDpr=directPresent&&outputView?outputView->devicePixelRatioF():1.0;
        const QString nativeWindowDetails=directPresent
            ?describeNativeWindow(nativeHandle,QSize(w,h),nativeDpr):QString{};
        const bool wantGpu=cse::v17render::isGpu(backend);
        const bool raster=cse::v17render::isRaster(backend);
        const bool vulkan=cse::v17render::isVulkan(backend);
        void* sharedVulkanInstance=nullptr;
        uintptr_t sharedVulkanSurface=0;
#if defined(_WIN32) && M3D_V17_VULKAN_ENABLED
        // Leave shared Vulkan handles null. VulkanRaster creates its own instance
        // and Win32 surface from nativeHandle, as in the passing hardware diagnostic.
#endif
        const bool globalIllumination=cse::v17render::isGi(backend);
        const auto computeGiProfile=static_cast<cse::v17render::ComputeGiProfile>(
            std::clamp(computeGiProfileBox_->currentData().toInt(),0,2));
        const auto computeGiSettings=cse::v17render::computeGiProfileSettings(computeGiProfile);
        const bool edgeAA=edgeAa_->isChecked();
        const unsigned sampleCount=globalIllumination?
            unsigned(giSamples_->currentData().toInt()):1u;
        const unsigned chosenBounces=giBounces_->currentData().toUInt();
        const unsigned maxBounces=chosenBounces?chosenBounces:
            (backend==int(cse::v17render::Backend::CpuGi)?2u:4u);
        const bool progressive=globalIllumination&&progressiveGi_->isChecked();
        const bool denoise=globalIllumination&&denoiseGi_->isChecked();
        const QString requestStamp=requestedRendererStamp();
        if(cse::runtime_log::enabled(cse::runtime_log::Level::Detailed))
            cse::runtime_log::write(QStringLiteral("Rendu"),cse::runtime_log::Level::Detailed,
                QStringLiteral("Requête #%1 : %2, %3 × %4, %5, LT%6, Z Escargot=%7, MSAA=%8×.")
                    .arg(static_cast<qulonglong>(token)).arg(backendBox_->currentText()).arg(w).arg(h)
                    .arg(directPresent?QStringLiteral("GPU direct"):QStringLiteral("QImage"))
                    .arg(selectedLtProfile()).arg(escargotSelected()?QStringLiteral("ON"):QStringLiteral("OFF"))
                    .arg(rasterMsaaBox_?rasterMsaaBox_->currentData().toInt():1));
        if(cse::runtime_log::enabled(cse::runtime_log::Level::Deep))
            cse::runtime_log::write(QStringLiteral("Rendu"),cse::runtime_log::Level::Deep,
                QStringLiteral("Requête #%1 : GI %2 rebonds / %3 échantillons, antialiasing %4.")
                    .arg(static_cast<qulonglong>(token)).arg(maxBounces).arg(sampleCount)
                    .arg(edgeAA?QStringLiteral("ON"):QStringLiteral("OFF")));
        statusBar()->showMessage(QStringLiteral("Calcul de l'image…"));
        // An elapsed-time notice is not evidence of a driver hang.
        // Reuse a single timer: completed frames must not leave 30-second events behind.
        renderWaitBackend_=backendBox_->currentText();
        renderWaitToken_=token;
        renderWaitNotice_.start(30000);
        const auto shadowCache=cpuShadows_;
        cse::v17render::Request renderRequest;
        renderRequest.scene=snapshot;
        renderRequest.sceneDatabase=sceneDatabase_;
        renderRequest.escargot=escargotSelected();
        renderRequest.snailVision=snailVision_&&renderRequest.escargot;
        renderRequest.shadowCache=shadowCache;
        renderRequest.serial=serial;
        renderRequest.generation=token;
        renderRequest.cameraPose=preset;
        renderRequest.width=w;
        renderRequest.height=h;
        renderRequest.backend=requestedBackend;
        renderRequest.lumaProfile=renderLtProfile();
        renderRequest.backendKey=backendBox_->currentData(Qt::UserRole).toString().toStdString();
        renderRequest.computeGiProfile=computeGiProfile;
        renderRequest.directPresent=directPresent;
        renderRequest.nativeHandle=nativeHandle;
        renderRequest.sharedVulkanInstance=sharedVulkanInstance;
        renderRequest.sharedVulkanSurface=sharedVulkanSurface;
        renderRequest.edgeAA=edgeAA;
        renderRequest.progressive=progressive;
        renderRequest.denoise=denoise;
        renderRequest.sampleCount=backend==int(cse::v17render::Backend::D3D11Compute)
            ?computeGiSettings.samples:sampleCount;
        renderRequest.maxBounces=backend==int(cse::v17render::Backend::D3D11Compute)
            ?computeGiSettings.bounces:maxBounces;
        renderRequest.renderHour=renderHour;
        renderRequest.shadowHour=shadowHour;
        renderRequest.nativeWindowDetails=nativeWindowDetails;
        renderRequest.requestStamp=requestStamp;
        renderRequest.lt2PrepEnabled=lt2PreparationEnabled();
        // One exact night/fixed shadow map, prepared at low priority while day renders.
        // Skip under memory pressure; never change the selected hour or shadow quality.
        const int shadowPrefetchRam=renderRequest.lt2PrepEnabled?systemMemoryLoadPercent():0;
        if(shadowPrefetchRam>0&&shadowPrefetchRam<90)
            renderRequest.shadowPrefetchHour=cse::weather::shadowHour(1.f,false,snapshot->solarPolicy);
        if(renderRequest.lt2PrepEnabled){
            renderRequest.lt2VisibilityExchange=lt2VisibilityExchange_;
            const auto key=cse::lt2::CameraKey::from(preset,w,h,token,lt2VisibilityExchange_->snapshot(),
                renderRequest.escargot?lt2VisibilityExchange_->opticalSnapshot():nullptr,renderRequest.lumaProfile);
            renderRequest.lt2Prepared=lt2Preparation_.take(key);
        }else {lt2Preparation_.discard();lt2VisibilityExchange_->publishOptical({});}
        renderRequest.lt2PrepCounters=lt2Preparation_.counters();
        renderRequest.publishProgressiveFrame=
            [this,serial,token,outputView](QImage image,unsigned count,unsigned target,int frameWidth,int frameHeight){
                QMetaObject::invokeMethod(this,
                    [this,serial,token,outputView,count,target,frameWidth,frameHeight,
                     image=std::move(image)]() mutable {
                        if(serial->load()!=token)return;
                        if(outputView==canvas_)lastImage_=image;
                        outputView->setImage(std::move(image));
                        statusBar()->showMessage(
                            QStringLiteral("GI progressive — %1 / %2 échantillons (%3×%4)")
                                .arg(count).arg(target).arg(frameWidth).arg(frameHeight));
                    },Qt::QueuedConnection);
            };
        watcher_.setFuture(QtConcurrent::run(&renderPool_,
            [request=std::move(renderRequest)]() mutable {
                return cse::v17render::execute(request);
            }));
        // Start the next preparation immediately when exploration is continuous.
        // Subsequent real input replaces this pose; no speculative frame is ever
        // submitted to D3D11. The normal completion callback remains authoritative.
        if(exploring_)prepareLt2NextPose();
    }
};
int localSceneRevision(const QString& path){
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly))return -1;
    const QString revision=QJsonDocument::fromJson(file.readAll()).object()
        .value(QStringLiteral("revision")).toString().trimmed();
    return V17SceneUpdateChecker::revisionNumber(revision);
}
QStringList defaultScenePaths(){
    QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
    QString installedScene=settings.value(QStringLiteral("SceneReflect/InstalledLatestPath")).toString();
    if(!QFileInfo(installedScene).isFile())installedScene=settings.value(QStringLiteral("Scene/InstalledLatestPath")).toString();
    const QString app=QCoreApplication::applicationDirPath();
    const QString bundledScene=app+QStringLiteral("/benchmark-civic/scene.json");
    if(!installedScene.isEmpty()&&QFileInfo(installedScene).isFile()){
        if(!QFileInfo(bundledScene).isFile()||QFileInfo(bundledScene)==QFileInfo(installedScene))
            return {installedScene};
        // Read the two small descriptors before building any geometry or textures.
        // The user package wins if it is newer, or if it adds the object sidecar
        // for the same native revision as the bundled scene.
        const int installedRevision=localSceneRevision(installedScene);
        const int bundledRevision=localSceneRevision(bundledScene);
        const auto hasObjectSidecar=[](const QString& scenePath){
            return QFileInfo(QDir(QFileInfo(scenePath).absolutePath()).filePath(
                QStringLiteral("object-scene-v1.json"))).isFile();
        };
        const bool installedHasObjectSidecar=hasObjectSidecar(installedScene);
        const bool bundledHasObjectSidecar=hasObjectSidecar(bundledScene);
        if(installedRevision>bundledRevision||
           (installedRevision==bundledRevision&&installedHasObjectSidecar&&!bundledHasObjectSidecar))
            return {installedScene,bundledScene};
        return {bundledScene,installedScene};
    }
    if(!installedScene.isEmpty())settings.remove(QStringLiteral("SceneReflect/InstalledLatestPath"));
    const QStringList candidates{
        bundledScene,
        app+QStringLiteral("/benchmark-civic/scene-v440-audit.json"),
        app+QStringLiteral("/scenes/v16/benchmark-civic/scene-v4.json"),
        QDir::currentPath()+QStringLiteral("/scenes/v16/benchmark-civic/scene-v4.json"),
        app+QStringLiteral("/pavillon01/scene.json"),
        app+QStringLiteral("/scenes/v16/pavillon01/scene.json"),
        QDir::currentPath()+QStringLiteral("/scenes/v16/pavillon01/scene.json")
    };
    for(const auto& path:candidates)if(QFileInfo(path).isFile())return {path};
    return {};
}
}
namespace {
struct LaunchOptions {
    bool switchSmoke=false;
    bool repeatSmoke=false;
    bool walkingSmoke=false;
    bool scopeSmoke=false;
    bool immersiveSmoke=false;
    bool nativeUiSmoke=false;
    QString scenePath;
    QString fallbackScenePath;
    QString emergencyScenePath;
    QString switchTargetPath;
    QString profileRoot;
    QString launchError;
    int textureResolution=2048;
};

void configureRuntimeEnvironment(){
    const QByteArray installRoot=QCoreApplication::applicationDirPath().toLocal8Bit();
    qputenv("PATH",installRoot+";"+qgetenv("PATH"));
    qputenv("QT_PLUGIN_PATH",installRoot);
    // Keep animated clouds in the interactive renderer, not offline benchmarks.
    qputenv("M3D_V17_ANIMATE_CLOUDS","1");
    qputenv("M3D_V17_SPLIT_SKY","1");
    if(!qEnvironmentVariableIsSet("M3D_V17_STATIC_GEOMETRY_PREP"))
        qputenv("M3D_V17_STATIC_GEOMETRY_PREP","1");
}

void configureApplicationMetadata(){
    QCoreApplication::setApplicationName(QStringLiteral("CSE WARP Beta X V%1")
        .arg(CSE_WARP_PRODUCT_VERSION));
    QCoreApplication::setApplicationVersion(QStringLiteral("%1")
        .arg(CSE_WARP_PRODUCT_VERSION));
}

QIcon loadApplicationIcon(){
    const QString iconPath=QCoreApplication::applicationDirPath()
        +QStringLiteral("/cse_warp_v17.ico");
    return QFileInfo::exists(iconPath)?QIcon(iconPath):QIcon{};
}

LaunchOptions parseLaunchOptions(int argc,char** argv){
    LaunchOptions options;
    const QString firstArgument=argc>1?QString::fromLocal8Bit(argv[1]):QString{};
    // Explicit profiles are separate directories; never replace an editable
    // MASTER with a legacy update or silently select another geometry.
    const QString installedSet=QCoreApplication::applicationDirPath()+QStringLiteral("/scene-profiles");
    if(firstArgument==QStringLiteral("--scene-set") ||
       (argc==1&&!qEnvironmentVariableIsSet("CSE_WARP_LT2_BENCH_OUTPUT")&&
        qEnvironmentVariableIntValue("CSE_WARP_START_NRU")!=1&&qEnvironmentVariableIntValue("CSE_WARP_NRU_DX11")!=1)){
        const bool explicitSet=argc>1;
        if(explicitSet&&argc!=3&&argc!=5){options.launchError=QStringLiteral("Usage: --scene-set <directory> [--profile master|dx11|vulkan|lt|auto]");return options;}
        QString profile=QStringLiteral("auto");
        if(explicitSet&&argc==5){
            if(QString::fromLocal8Bit(argv[3])!=QStringLiteral("--profile")){options.launchError=QStringLiteral("Expected --profile");return options;}
            profile=QString::fromLocal8Bit(argv[4]).toLower();
        }
        if(!QStringList{QStringLiteral("auto"),QStringLiteral("master"),QStringLiteral("lt"),QStringLiteral("dx11"),QStringLiteral("vulkan")}.contains(profile)){
            options.launchError=QStringLiteral("Invalid scene profile");return options;
        }
#ifndef _WIN32
        if(profile==QStringLiteral("dx11")||profile==QStringLiteral("lt")){options.launchError=QStringLiteral("This scene profile needs Windows");return options;}
#endif
#if !M3D_V17_VULKAN_ENABLED
        if(profile==QStringLiteral("vulkan")){options.launchError=QStringLiteral("Vulkan backend not built");return options;}
#endif
        options.profileRoot=QDir(explicitSet?QString::fromLocal8Bit(argv[2]):installedSet).absolutePath();
        if(!explicitSet){
            const QStringList paths=defaultScenePaths();
            options.fallbackScenePath=paths.value(0);
            options.emergencyScenePath=paths.value(1);
        }
        if(profile==QStringLiteral("auto"))qunsetenv("CSE_WARP_SCENE_PROFILE");
        else qputenv("CSE_WARP_SCENE_PROFILE",profile.toUtf8());
        return options;
    }
    qunsetenv("CSE_WARP_SCENE_PROFILE");
    options.switchSmoke=argc>=4&&firstArgument==QStringLiteral("--smoke-scene-switch");
    options.repeatSmoke=argc>=3&&firstArgument==QStringLiteral("--smoke-repeat-raster");
    options.walkingSmoke=argc>=3&&firstArgument==QStringLiteral("--smoke-walking-collisions");
    options.scopeSmoke=argc>=3&&firstArgument==QStringLiteral("--smoke-scope-mouse");
    options.immersiveSmoke=argc>=3&&firstArgument==QStringLiteral("--smoke-immersive-mouse");
    options.nativeUiSmoke=argc>=2&&firstArgument==QStringLiteral("--smoke-native-ui");

    const bool sceneSmoke=options.switchSmoke||options.repeatSmoke||options.walkingSmoke
        ||options.scopeSmoke||options.immersiveSmoke;
    options.textureResolution=sceneSmoke?256:2048;
    if(options.switchSmoke)options.switchTargetPath=QString::fromLocal8Bit(argv[3]);
    if(!options.nativeUiSmoke){
        if(argc>1){
            options.scenePath=QString::fromLocal8Bit(argv[sceneSmoke?2:1]);
        }else{
            const QStringList paths=defaultScenePaths();
            options.scenePath=paths.value(0);
            options.fallbackScenePath=paths.value(1);
        }
    }
    return options;
}

void runSmokeChecks(V17Window& window,const LaunchOptions& options){
    if(options.switchSmoke)window.smokeSceneSwitch(options.switchTargetPath);
    if(options.repeatSmoke)window.smokeRepeatRaster();
    if(options.walkingSmoke)window.smokeWalkingCollisionPreference();
    if(options.scopeSmoke)window.smokeScopedAim();
    if(options.immersiveSmoke)window.smokeImmersiveMouse();
    if(options.nativeUiSmoke)window.smokeNativeUi();
}
}

int main(int argc,char** argv){
    QApplication app(argc,argv);
    configureRuntimeEnvironment();
    configureApplicationMetadata();

    const QIcon icon=loadApplicationIcon();
    if(!icon.isNull())app.setWindowIcon(icon);

    if(qEnvironmentVariableIntValue("CSE_WARP_START_NRU")==1){
        qWarning("NRU012 is disabled in the GENESIS 008 WARP application.");
        qunsetenv("CSE_WARP_START_NRU");
    }
    const LaunchOptions options=parseLaunchOptions(argc,argv);
    if(!options.launchError.isEmpty()){
        QMessageBox::critical(nullptr,QStringLiteral("Z Scene Compiler"),options.launchError);
        return 2;
    }
    int exitCode=0;
    {
    V17Window window(options.scenePath,options.textureResolution,options.fallbackScenePath,options.profileRoot,options.emergencyScenePath);
    runSmokeChecks(window,options);
    const QString lt2BenchOutput=qEnvironmentVariable("CSE_WARP_LT2_BENCH_OUTPUT");
    if(!lt2BenchOutput.isEmpty())window.startLt2AsyncBench(lt2BenchOutput);

    if(!icon.isNull())window.setWindowIcon(icon);
    window.show();
    const bool smokeRun=options.switchSmoke||options.repeatSmoke||options.walkingSmoke||
        options.scopeSmoke||options.immersiveSmoke||options.nativeUiSmoke;
    Q_UNUSED(smokeRun);
    exitCode=app.exec();
    } // all render workers and native windows destroyed before network upload
    const bool send=!qEnvironmentVariableIsSet("CSE_WARP_LT2_BENCH_OUTPUT")&&cse::telemetry::prefs().value(QStringLiteral("enabled"),false).toBool();
    cse::telemetry::session().stop();
    if(send)cse::telemetry::session().uploadPending();
    return exitCode;
}
