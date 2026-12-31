#pragma once
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>
#include <atomic>

namespace cse::warp::profile {
// Scopes are placed at function or pass boundaries, never per pixel/triangle.
enum class Stage : size_t {
    Scene, Camera, Lighting, Shadows, CpuRender, CpuIntegrate, CpuPost,
    DxSubmit, DxDevice, DxScene, DxTargets, DxShadow, DxReadback, DxMap, DxConvert,
    OpticalPlan, OpticalRender, Vulkan, Compute, Output, CpuWorker,
    ShadowCopy, ShadowDepth, ShadowEdges, BackendDispatch, LtSurfacePlan, LtBvhUpload,
    ShadowFit, ShadowTraceFine, ShadowTraceGlobal, ShadowRanks, ShadowThin, ShadowAtlas, ShadowRays,
    DxSceneMotion, DxSceneBuild, DxFrameWait, DxPresent, DxShadowPack, DxShadowUpload,
    VkSceneMotion, VkSceneBuild, VkShadowPack, VkShadowUpload, VkSubmit, VkWait, VkPresent, OpticalCatalogue, OpticalCatalogueRefresh, OpticalCatalogueBuild, Count
};
inline constexpr const char* names[]={
    "Adaptation scène", "Caméra", "Éclairage", "Ombres", "Rendu CPU",
    "Intégration CPU", "Post-traitement CPU", "Soumission DX11",
    "Périphérique DX11", "Géométrie DX11", "Cibles DX11", "Ombres DX11",
    "Lecture GPU → CPU", "Attente Map", "Conversion pixels",
    "Plan optique", "Rendu optique", "Rendu Vulkan", "Compute", "Copie de sortie", "Travail des threads CPU",
    "Copie carte d’ombre", "Profondeur des ombres", "Contours des ombres", "Soumission du backend",
    "Catalogue surfaces LT", "Transfert BVH LT",
    "Ajustement des ombres", "Rayons ombres proches", "Rayons ombres globales",
    "Classement des profondeurs", "Contours des objets fins", "Assemblage atlas ombres", "Rayons des contours",
    "Mise à jour géométrie DX11", "Reconstruction géométrie DX11", "Attente image DXGI",
    "Présentation DXGI", "Préparation textures ombres DX11", "Transfert textures ombres DX11",
    "Mise à jour géométrie Vulkan", "Reconstruction géométrie Vulkan",
    "Préparation textures ombres Vulkan", "Transfert textures ombres Vulkan",
    "Soumission file Vulkan", "Attente GPU Vulkan", "Présentation Vulkan", "Construction catalogue optique",
    "Actualisation catalogue optique", "Reconstruction catalogue optique"
};
static_assert(sizeof(names)/sizeof(*names)==static_cast<size_t>(Stage::Count),
              "Keep profiling labels aligned with stages");
constexpr size_t count=static_cast<size_t>(Stage::Count);
using Clock=std::chrono::steady_clock;
struct Sample { double inclusive=0, exclusive=0, maximum=0; uint64_t calls=0; };
class Frame;
class Scope;
struct Local { Frame* frame=nullptr; Scope* top=nullptr; };
// Defined once in the shared core, including when a backend is a DLL.
Local& local();
class Frame {
public:
    using Progress = void(*)(void*,uint32_t);
    explicit Frame(bool enabled,Progress progress=nullptr,void* user=nullptr)
        :enabled_(enabled),progress_(progress),user_(user),owner_(std::this_thread::get_id()) {
        if(enabled_ || progress_) {
            bound_=true;previous_=local();local()={this,nullptr};
            if(enabled_)start_=Clock::now();
        }
    }
    ~Frame(){ finish(); }
    Frame(const Frame&)=delete;
    Frame& operator=(const Frame&)=delete;
    bool enabled() const noexcept { return enabled_; }
    void finish() {
        if(!bound_)return;
        if(enabled_)elapsed=std::chrono::duration<double,std::milli>(Clock::now()-start_).count();
        local()=previous_;bound_=false;
    }
    double elapsed=0, unscoped=0;
    std::array<Sample,count> main{}, workers{};
private:
    friend class Scope;
    bool enabled_,bound_=false;
    Progress progress_;
    void* user_;
    std::thread::id owner_;
    Local previous_{};
    Clock::time_point start_{};
    std::mutex workerMutex_;
};
class Scope {
public:
    explicit Scope(Stage stage):stage_(stage) {
        auto& l=local(); frame_=l.frame;
        if(!frame_)return;
        parent_=l.top;l.top=this;
        if(frame_->progress_ && std::this_thread::get_id()==frame_->owner_)
            frame_->progress_(frame_->user_,uint32_t(stage_)+1);
        if(frame_->enabled_)start_=Clock::now();
    }
    ~Scope(){
        if(!frame_)return;
        local().top=parent_;
        if(frame_->progress_ && std::this_thread::get_id()==frame_->owner_)
            frame_->progress_(frame_->user_,parent_ ? uint32_t(parent_->stage_)+1 : 0u);
        if(!frame_->enabled_)return;
        const double ms=std::chrono::duration<double,std::milli>(Clock::now()-start_).count();
        if(parent_)parent_->children_+=ms;
        const double exclusive=ms>children_ ? ms-children_ : 0.;
        auto add=[&](Sample& s){s.inclusive+=ms;s.exclusive+=exclusive;
            if(ms>s.maximum)s.maximum=ms;
            ++s.calls;};
        if(std::this_thread::get_id()==frame_->owner_) add(frame_->main[static_cast<size_t>(stage_)]);
        else {std::lock_guard<std::mutex> lock(frame_->workerMutex_);
            add(frame_->workers[static_cast<size_t>(stage_)]);}
    }
    Scope(const Scope&)=delete;
    Scope& operator=(const Scope&)=delete;
private:
    Stage stage_;
    Frame* frame_=nullptr;
    Scope* parent_=nullptr;
    Clock::time_point start_{};
    double children_=0;
};
// Explicitly propagate to workers whose lifetime is joined before Frame ends.
// Worker durations overlap the render thread and are reported separately.
class WorkerBinding {
public:
    explicit WorkerBinding(Frame* frame) {
        if(frame && local().frame!=frame) { previous_=local();local()={frame,nullptr};bound_=true; }
    }
    ~WorkerBinding(){if(bound_)local()=previous_;}
    WorkerBinding(const WorkerBinding&)=delete;
    WorkerBinding& operator=(const WorkerBinding&)=delete;
private:
    Local previous_{};
    bool bound_=false;
};

// Application-wide, inclusive activity totals. Unlike frame stages these
// activities may overlap across threads and must not be added as percentages.
enum class ActivityId : size_t {
    SceneLoad, SceneResources, ScenePublish, FramePrepare, BackendSelect,
    BackendPrepare, BackendRender, WorkerQueue, UiPaint, Navigation,
    Physics, PhysicsScript, AudioControl, AudioNetwork, AudioPlayback,
    Capture, Count
};
inline constexpr const char* activityNames[]={
    "Chargement de scène", "Ressources", "Publication de scène", "Préparation image",
    "Sélection backend", "Préparation backend", "Rendu backend", "Attente du worker",
    "Affichage interface", "Navigation", "Physique", "Scripts physiques",
    "Commandes audio", "Connexion radio", "Lecture audio", "Capture PNG"
};
constexpr size_t activityCount=static_cast<size_t>(ActivityId::Count);
struct ActivitySnapshot { std::array<Sample,activityCount> values{}; };
void setActivitiesEnabled(bool enabled);
bool activitiesEnabled();
void recordActivity(ActivityId id,double milliseconds);
ActivitySnapshot activitySnapshot();
void resetActivities();
class Activity {
public:
    explicit Activity(ActivityId id):id_(id),active_(activitiesEnabled()) {
        if(active_)start_=Clock::now();
    }
    ~Activity(){
        if(active_)recordActivity(id_,std::chrono::duration<double,std::milli>(Clock::now()-start_).count());
    }
    Activity(const Activity&)=delete;
    Activity& operator=(const Activity&)=delete;
private:
    ActivityId id_;
    bool active_;
    Clock::time_point start_{};
};
}
