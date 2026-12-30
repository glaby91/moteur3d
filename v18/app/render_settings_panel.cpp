#include "render_settings_panel.h"
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QScrollArea>
#include <QSettings>
#include <initializer_list>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
#include <utility>

namespace cse::warp::viewer {
namespace {
QComboBox* choices(QFormLayout* form, const QString& label,
                   const std::initializer_list<std::pair<QString,int>>& values, int initial) {
    auto* box=new QComboBox;
    for (const auto& entry:values) box->addItem(entry.first,entry.second);
    box->setCurrentIndex(std::max(0,box->findData(initial)));
    form->addRow(label,box);
    return box;
}
QCheckBox* toggle(QFormLayout* form, const QString& label, bool checked) {
    auto* box=new QCheckBox(label);
    box->setChecked(checked); form->addRow(box); return box;
}
QFormLayout* section(QVBoxLayout* layout, const QString& title) {
    auto* group=new QGroupBox(title);
    auto* form=new QFormLayout(group);
    layout->addWidget(group); return form;
}
}
struct RenderSettingsPanel::Impl {
    RenderSettingsPanel* owner;
    Apply apply;
    QString backend;
    QComboBox *preset{}, *aniso{}, *lod{}, *lt{}, *gi{};
    QSpinBox *samples{}, *bounces{};
    QDoubleSpinBox *atmosphereGain{}, *fogDensity{}, *fogHeight{}, *fogFalloff{};
    QDoubleSpinBox *gradeSaturation{}, *gradeContrast{}, *gradeVignette{};
    QCheckBox *gradeEnabled{};
    QCheckBox *atmosphere{}, *fogEnabled{};
    QCheckBox *ltPrepare{}, *directDenoise{};
    QCheckBox *memSplit{}, *memTextures{}, *memGrid{}, *memShared{}, *memDepth{}, *memTiming{};
    QPushButton* mixedEffects{};
    QCheckBox *cull{}, *dynamic{}, *hybrid{}, *balance{}, *filmic{}, *clouds{}, *reflections{},
        *esc{}, *snail{}, *zr{}, *ssr{}, *localProbes{}, *hybridOptics{}, *ssao{}, *hdrBloom{}, *ssrTemporal{},
        *reflectionCull{}, *prepass{}, *ze2{}, *temporal{},
        *shared{}, *atomic{}, *width{}, *progressive{}, *denoise{}, *edge{}, *fast{};
    bool updating=false;

    void build() {
        auto* outer=new QVBoxLayout(owner);
        auto* scroll=new QScrollArea(owner); scroll->setWidgetResizable(true); outer->addWidget(scroll);
        auto* content=new QWidget; auto* layout=new QVBoxLayout(content);
        scroll->setWidget(content);
        auto* quality=section(layout,"Qualité raster");
        preset=choices(quality,"Préréglage",{{"Performance",0},{"Équilibrée",1},{"Élevée",2},
            {"Ultra",3},{"Personnalisée",4}},2);
        aniso=choices(quality,"Anisotropie",{{"1×",1},{"2×",2},{"4×",4},{"8×",8},{"16×",16}},16);
        lod=choices(quality,"Distance des détails",{{"50 %",50},{"60 %",60},{"75 %",75},{"85 %",85},
            {"100 %",100},{"125 %",125},{"150 %",150},{"180 %",180},{"200 %",200}},100);
        cull=toggle(quality,"Écarter les objets hors caméra",true);
        dynamic=toggle(quality,"LOD adaptatif",true);
        fast=toggle(quality,"Réduire la résolution en déplacement",false);
        fast->setToolTip("Option de performance. La résolution et l’anticrénelage restent inchangés par défaut.");
        auto* light=section(layout,"Éclairage et matériaux");
        reflections=toggle(light,"Réflexions",true);
        hybrid=toggle(light,"Éclairage indirect 3D",true);
        balance=toggle(light,"Équilibre lumineux et couleurs",true);
        filmic=toggle(light,"Compression tonale filmique",false);
        clouds=toggle(light,"Nuages animés",false);
        auto* grade=section(layout,"Étalonnage de l’image");
        gradeEnabled=toggle(grade,"Activer après rendu · lecture CPU",false);
        gradeEnabled->setToolTip("Force la lecture de l’image et peut ralentir la présentation native.");
        auto gradeValue=[grade](const QString& label,double lo,double hi,double initial){
            auto* value=new QDoubleSpinBox;value->setRange(lo,hi);value->setDecimals(2);
            value->setSingleStep(.05);value->setValue(initial);grade->addRow(label,value);return value;
        };
        gradeSaturation=gradeValue("Saturation",0,2,1);
        gradeContrast=gradeValue("Contraste",.5,2,1);
        gradeVignette=gradeValue("Vignettage",0,1,.12);
        auto* optical=section(layout,"Optique et LumaTrace");
        lt=choices(optical,"LumaTrace",{{"LT1",1},{"LT2",2},{"LT2.5",25}},25);
        ltPrepare=toggle(optical,"Préparation LT2 en arrière-plan",true);
        directDenoise=toggle(optical,"Débruitage direct · réservé",false);
        directDenoise->setToolTip("Option transmise au contrat, filtre GPU encore à raccorder.");
        mixedEffects=new QPushButton("Appliquer le rendu mixte");
        mixedEffects->setToolTip("Z-Escargot pour les surfaces prioritaires, SSR et sondes en complément, SSAO et bloom.");
        optical->addRow(mixedEffects);
        esc=toggle(optical,"Z-Escargot",true);
        snail=toggle(optical,"Snail Vision",false);
        zr=toggle(optical,"Z-Reflect",false);
        ssr=toggle(optical,"SSR · reflets dans l’image",false);
        ssr->setToolTip("Expérimental sur DX11 et LumaTrace. Les sondes locales peuvent compléter les zones hors écran.");
        localProbes=toggle(optical,"Sondes locales · hors écran",false);
        hybridOptics=toggle(optical,"Coordination des reflets",false);
        ssrTemporal=toggle(optical,"SSR · stabilité temporelle",false);
        ssao=toggle(optical,"SSAO · occlusion de contact",false);
        hdrBloom=toggle(optical,"Bloom HDR",false);
        localProbes->setToolTip("Captures locales approximatives, actualisées après modification de la scène.");
        ssrTemporal->setToolTip("Reprojection avec contrôle de profondeur et de normale. Les changements importants réinitialisent l’historique.");
        hdrBloom->setToolTip("Halo issu des radiances de la scène opaque sur DX11 et LumaTrace.");
        reflectionCull=toggle(optical,"Z-Reflect · filtrage CPU",true);
        prepass=toggle(optical,"Z-Reflect · pré-passe profondeur",false);
        ze2=toggle(optical,"ZE2",true);
        temporal=toggle(optical,"ZE2 · stabilité temporelle",true);
        shared=toggle(optical,"ZE2 · éclairage GPU partagé",true);
        atomic=toggle(optical,"ZE2 · sources atomiques expérimentales",false);
        width=toggle(optical,"Tri par largeur R015",true);
        auto* memory=section(layout,"Z-Memory · DirectX 11");
        memSplit=toggle(memory,"Séparer les sommets de position",true);
        memTextures=toggle(memory,"Textures compactes",true);
        memGrid=toggle(memory,"Grille de lumières",true);
        memShared=toggle(memory,"Géométrie de rayons partagée",true);
        memDepth=toggle(memory,"Pré-passe profondeur",true);
        memTiming=toggle(memory,"Mesures GPU natives",true);
        auto* atmosphereForm=section(layout,"Z-Atmosphere");
        atmosphere=toggle(atmosphereForm,"Activer le module expérimental",false);
        atmosphere->setToolTip("Grain additif discret sur les backends GPU compatibles.");
        atmosphereGain=new QDoubleSpinBox; atmosphereGain->setDecimals(5);
        atmosphereGain->setRange(0,.0066); atmosphereGain->setSingleStep(.0001); atmosphereGain->setValue(.002);
        atmosphereForm->addRow("Gain du grain",atmosphereGain);
        fogEnabled=toggle(atmosphereForm,"Brume volumétrique",false);
        fogEnabled->setToolTip("Diffusion et extinction selon la profondeur sur DX11, Vulkan et LumaTrace.");
        fogDensity=new QDoubleSpinBox; fogDensity->setDecimals(4); fogDensity->setRange(0,.08);
        fogDensity->setSingleStep(.001); fogDensity->setValue(.003);
        fogHeight=new QDoubleSpinBox; fogHeight->setDecimals(1); fogHeight->setRange(-1000,1000); fogHeight->setSuffix(" m");
        fogFalloff=new QDoubleSpinBox; fogFalloff->setDecimals(3); fogFalloff->setRange(0,.2);
        fogFalloff->setSingleStep(.005); fogFalloff->setValue(.04);
        atmosphereForm->addRow("Extinction (m⁻¹)",fogDensity);
        atmosphereForm->addRow("Hauteur de référence",fogHeight);
        atmosphereForm->addRow("Décroissance (m⁻¹)",fogFalloff);
        atmosphereForm->addRow("Passe GPU",new QLabel("DX11 / Vulkan / LumaTrace selon le chemin de rendu"));
        auto* global=section(layout,"Éclairage global");
        gi=choices(global,"GI Compute",{{"Low · 1 rebond / 1 échantillon",0},
            {"Premium · 2 rebonds / 2 échantillons",1},{"HighEnd · 3 rebonds / 4 échantillons",2}},1);
        samples=new QSpinBox; samples->setRange(1,256); samples->setValue(16); global->addRow("Échantillons CPU",samples);
        bounces=new QSpinBox; bounces->setRange(0,8); bounces->setValue(0);
        bounces->setSpecialValueText("Automatique"); global->addRow("Rebonds CPU",bounces);
        progressive=toggle(global,"GI progressive",true);
        denoise=toggle(global,"Débruitage bilatéral",true);
        edge=toggle(global,"Antialiasing des contours CPU",true);
        layout->addStretch();
        QObject::connect(preset,&QComboBox::currentIndexChanged,owner,[this](int) {
            if (updating) return;
            const int p=preset->currentData().toInt();
            if (p<4) {
                updating=true;
                const int a[]={2,8,16,16}, l[]={60,85,100,200};
                aniso->setCurrentIndex(aniso->findData(a[p])); lod->setCurrentIndex(lod->findData(l[p]));
                cull->setChecked(true); dynamic->setChecked(p!=3);
                updating=false;
            }
            publish();
        });
        auto custom=[this] {
            if (updating) return;
            { QSignalBlocker block(preset); preset->setCurrentIndex(preset->findData(4)); }
            publish();
        };
        QObject::connect(aniso,&QComboBox::currentIndexChanged,owner,[custom](int){custom();});
        QObject::connect(lod,&QComboBox::currentIndexChanged,owner,[custom](int){custom();});
        QObject::connect(cull,&QCheckBox::toggled,owner,[custom](bool){custom();});
        QObject::connect(dynamic,&QCheckBox::toggled,owner,[custom](bool){custom();});
        QObject::connect(mixedEffects,&QPushButton::clicked,owner,[this] {
            updating=true;
            hybridOptics->setChecked(true);zr->setChecked(false);reflections->setChecked(true);
            esc->setChecked(true);ze2->setChecked(true);temporal->setChecked(true);
            ssr->setChecked(true);localProbes->setChecked(true);ssrTemporal->setChecked(true);
            ssao->setChecked(true);hdrBloom->setChecked(true);
            updating=false;publish();
        });
        QObject::connect(esc,&QCheckBox::toggled,owner,[this](bool on) {
            if(on){
                QSignalBlocker a(zr),b(ssr),c(localProbes);zr->setChecked(false);
                if(!hybridOptics->isChecked()){ssr->setChecked(false);localProbes->setChecked(false);}
            } publish();
        });
        QObject::connect(zr,&QCheckBox::toggled,owner,[this](bool on) {
            if(on){QSignalBlocker a(esc),b(ssr),c(localProbes);esc->setChecked(false);
                ssr->setChecked(false);localProbes->setChecked(false);} publish();
        });
        for(auto* box:{ssr,localProbes})QObject::connect(box,&QCheckBox::toggled,owner,[this](bool on){
            if(on){QSignalBlocker a(esc),b(zr);zr->setChecked(false);
                if(!hybridOptics->isChecked())esc->setChecked(false);} publish();
        });
        QObject::connect(hybridOptics,&QCheckBox::toggled,owner,[this](bool on){
            if(!on&&(ssr->isChecked()||localProbes->isChecked())){
                QSignalBlocker a(esc);esc->setChecked(false);
            } publish();
        });
        for (auto* box:{gradeEnabled,memSplit,memTextures,memGrid,memShared,memDepth,memTiming,ltPrepare,directDenoise,atmosphere,fogEnabled,reflections,hybrid,balance,filmic,clouds,snail,reflectionCull,prepass,
                        ssao,hdrBloom,ssrTemporal,ze2,temporal,shared,atomic,width,progressive,denoise,edge,fast})
            QObject::connect(box,&QCheckBox::toggled,owner,[this](bool){publish();});
        for (auto* box:{lt,gi})
            QObject::connect(box,&QComboBox::currentIndexChanged,owner,[this](int){publish();});
        for(auto* value:{atmosphereGain,fogDensity,fogHeight,fogFalloff,gradeSaturation,gradeContrast,gradeVignette})
            QObject::connect(value,&QDoubleSpinBox::valueChanged,owner,[this](double){publish();});
        for (auto* box:{samples,bounces})
            QObject::connect(box,&QSpinBox::valueChanged,owner,[this](int){publish();});
    }
    void restore() {
        QSettings settings("CSE WARP","CSE WARP V18");
        updating=true;
        const std::pair<const char*,QComboBox*> combos[]={{"preset",preset},{"anisotropy",aniso},{"lod",lod},
            {"lumatrace",lt},{"compute",gi}};
        for (const auto& entry:combos) {
            const QString key=QString("Render/")+entry.first;
            if (settings.contains(key)) {
                const int index=entry.second->findData(settings.value(key).toInt());
                if (index>=0) entry.second->setCurrentIndex(index);
            }
        }
        const std::pair<const char*,QCheckBox*> checks[]={{"cull",cull},{"dynamic",dynamic},{"motionResolutionReduction",fast},
            {"reflections",reflections},{"hybrid",hybrid},{"balance",balance},{"filmic",filmic},{"clouds",clouds},
            {"escargot",esc},{"snail",snail},{"zreflect",zr},{"ssr",ssr},{"localProbes",localProbes},
            {"hybridOptics",hybridOptics},{"ssao",ssao},{"hdrBloom",hdrBloom},{"ssrTemporal",ssrTemporal},
            {"reflectionCull",reflectionCull},{"prepass",prepass},
            {"ze2",ze2},{"temporal",temporal},{"shared",shared},{"atomic",atomic},{"width",width},
            {"progressive",progressive},{"denoise",denoise},{"edge",edge}};
        for (const auto& entry:checks) {
            const QString key=QString("Render/")+entry.first;
            if (settings.contains(key)) entry.second->setChecked(settings.value(key).toBool());
        }
        const std::pair<const char*,QCheckBox*> memoryChecks[]={{"memorySplit",memSplit},{"memoryTextures",memTextures},
            {"memoryGrid",memGrid},{"memoryShared",memShared},{"memoryDepth",memDepth},{"memoryTiming",memTiming}};
        for(const auto& entry:memoryChecks) entry.second->setChecked(settings.value(QString("Render/")+entry.first,true).toBool());
        gradeEnabled->setChecked(settings.value("Render/imageGrade",false).toBool());
        gradeSaturation->setValue(settings.value("Render/gradeSaturation",1.).toDouble());
        gradeContrast->setValue(settings.value("Render/gradeContrast",1.).toDouble());
        gradeVignette->setValue(settings.value("Render/gradeVignette",.12).toDouble());
        ltPrepare->setChecked(settings.value("Render/lt2Prepare",true).toBool());
        directDenoise->setChecked(settings.value("Render/denoiseDirect",false).toBool());
        atmosphere->setChecked(settings.value("Render/zAtmosphere",false).toBool());
        atmosphereGain->setValue(settings.value("Render/zAtmosphereGain",.002).toDouble());
        fogEnabled->setChecked(settings.value("Render/volumetricFog",false).toBool());
        fogDensity->setValue(settings.value("Render/fogDensity",.003).toDouble());
        fogHeight->setValue(settings.value("Render/fogBaseHeight",0.).toDouble());
        fogFalloff->setValue(settings.value("Render/fogHeightFalloff",.04).toDouble());
        samples->setValue(settings.value("Render/samples",samples->value()).toInt());
        bounces->setValue(settings.value("Render/bounces",bounces->value()).toInt());
        if (esc->isChecked() && zr->isChecked()) zr->setChecked(false);
        updating=false;
    }
    void save() const {
        QSettings settings("CSE WARP","CSE WARP V18");
        const std::pair<const char*,QComboBox*> combos[]={{"preset",preset},{"anisotropy",aniso},{"lod",lod},
            {"lumatrace",lt},{"compute",gi}};
        for (const auto& entry:combos) settings.setValue(QString("Render/")+entry.first,entry.second->currentData());
        const std::pair<const char*,QCheckBox*> checks[]={{"cull",cull},{"dynamic",dynamic},{"motionResolutionReduction",fast},
            {"reflections",reflections},{"hybrid",hybrid},{"balance",balance},{"filmic",filmic},{"clouds",clouds},
            {"escargot",esc},{"snail",snail},{"zreflect",zr},{"ssr",ssr},{"localProbes",localProbes},
            {"hybridOptics",hybridOptics},{"ssao",ssao},{"hdrBloom",hdrBloom},{"ssrTemporal",ssrTemporal},
            {"reflectionCull",reflectionCull},{"prepass",prepass},
            {"ze2",ze2},{"temporal",temporal},{"shared",shared},{"atomic",atomic},{"width",width},
            {"progressive",progressive},{"denoise",denoise},{"edge",edge}};
        for (const auto& entry:checks) settings.setValue(QString("Render/")+entry.first,entry.second->isChecked());
        settings.setValue("Render/memorySplit",memSplit->isChecked());
        settings.setValue("Render/memoryTextures",memTextures->isChecked());
        settings.setValue("Render/memoryGrid",memGrid->isChecked());
        settings.setValue("Render/memoryShared",memShared->isChecked());
        settings.setValue("Render/memoryDepth",memDepth->isChecked());
        settings.setValue("Render/memoryTiming",memTiming->isChecked());
        settings.setValue("Render/imageGrade",gradeEnabled->isChecked());
        settings.setValue("Render/gradeSaturation",gradeSaturation->value());
        settings.setValue("Render/gradeContrast",gradeContrast->value());
        settings.setValue("Render/gradeVignette",gradeVignette->value());
        settings.setValue("Render/lt2Prepare",ltPrepare->isChecked());
        settings.setValue("Render/denoiseDirect",directDenoise->isChecked());
        settings.setValue("Render/zAtmosphere",atmosphere->isChecked());
        settings.setValue("Render/zAtmosphereGain",atmosphereGain->value());
        settings.setValue("Render/volumetricFog",fogEnabled->isChecked());
        settings.setValue("Render/fogDensity",fogDensity->value());
        settings.setValue("Render/fogBaseHeight",fogHeight->value());
        settings.setValue("Render/fogHeightFalloff",fogFalloff->value());
        settings.setValue("Render/samples",samples->value());
        settings.setValue("Render/bounces",bounces->value());
    }
    void publish() {
        if (updating) return;
        const bool luma=backend=="lumatrace", cpu=backend=="cpu_gi", compute=backend=="dx11_compute";
        const bool raster=backend=="dx11_raster" || backend=="vulkan" || luma;
        const bool optical=raster && reflections->isChecked() && (!luma || lt->currentData().toInt()!=1);
        preset->setEnabled(raster); aniso->setEnabled(raster); dynamic->setEnabled(raster);
        lod->setEnabled(raster && dynamic->isChecked()); cull->setEnabled(raster);
        hybrid->setEnabled(raster); balance->setEnabled(raster); filmic->setEnabled(raster); clouds->setEnabled(raster);
        lt->setEnabled(luma); ltPrepare->setEnabled(luma && lt->currentData().toInt()>1);
        directDenoise->setEnabled(false); gi->setEnabled(compute);
        for (auto* w:{static_cast<QWidget*>(samples),static_cast<QWidget*>(bounces),static_cast<QWidget*>(progressive),
                      static_cast<QWidget*>(denoise),static_cast<QWidget*>(edge)}) w->setEnabled(cpu);
        const bool ssrSupported=backend=="dx11_raster" || luma;
        ssr->setEnabled(optical && ssrSupported);
        const bool effects=ssrSupported && (!luma || lt->currentData().toInt()!=1);
        mixedEffects->setEnabled(effects);
        const bool useSsr=optical && effects && ssr->isChecked();
        const bool useProbes=optical && effects && localProbes->isChecked();
        localProbes->setEnabled(optical && effects);
        hybridOptics->setEnabled(optical && effects);
        ssrTemporal->setEnabled(useSsr);ssao->setEnabled(effects);hdrBloom->setEnabled(effects);
        const bool combined=hybridOptics->isChecked() && effects;
        esc->setEnabled(optical && (!(useSsr||useProbes)||combined));
        snail->setEnabled(optical && esc->isChecked() && esc->isEnabled());
        zr->setEnabled(luma && !esc->isChecked() && !useSsr && !useProbes);
        reflectionCull->setEnabled(zr->isEnabled() && zr->isChecked()); prepass->setEnabled(reflectionCull->isEnabled());
        const bool ze=optical && esc->isChecked();
        ze2->setEnabled(ze); temporal->setEnabled(ze && ze2->isChecked());
        shared->setEnabled(ze && ze2->isChecked() && backend!="vulkan"); atomic->setEnabled(shared->isEnabled());
        width->setEnabled(ze);
        for(auto* value:{gradeSaturation,gradeContrast,gradeVignette})value->setEnabled(gradeEnabled->isChecked());
        const bool memoryAvailable=luma && lt->currentData().toInt()>1;
        for(auto* box:{memSplit,memTextures,memGrid,memShared,memDepth,memTiming}) box->setEnabled(memoryAvailable);
        render::RenderOptions o;
        o.imageGrade={gradeEnabled->isChecked(),float(gradeSaturation->value()),
            float(gradeContrast->value()),float(gradeVignette->value())};
        o.memorySplit=memSplit->isChecked(); o.memoryTextures=memTextures->isChecked();
        o.memoryGrid=memGrid->isChecked(); o.memoryShared=memShared->isChecked();
        o.memoryDepth=memDepth->isChecked(); o.memoryTiming=memTiming->isChecked();
        o.zAtmosphere=atmosphere->isChecked(); o.zAtmosphereGain=atmosphereGain->value();
        o.volumetricFog=fogEnabled->isChecked(); o.fogDensity=fogDensity->value();
        o.fogBaseHeight=fogHeight->value(); o.fogHeightFalloff=fogFalloff->value();
        o.lt2Prepare=ltPrepare->isChecked(); o.denoiseDirect=directDenoise->isChecked();
        o.rasterAnisotropy=unsigned(aniso->currentData().toInt()); o.rasterLodPercent=unsigned(lod->currentData().toInt());
        o.rasterCull=cull->isChecked(); o.rasterDynamicLod=dynamic->isChecked();
        o.rasterHybridLight=hybrid->isChecked(); o.rasterColorBalance=balance->isChecked();
        o.rasterFilmic=filmic->isChecked(); o.rasterClouds=clouds->isChecked();
        o.reflections=reflections->isChecked(); o.lumaProfile=unsigned(lt->currentData().toInt());
        o.computeGiProfile=unsigned(gi->currentData().toInt()); o.sampleCount=unsigned(samples->value());
        o.maximumRayBounces=unsigned(bounces->value()==0 ? 4 : bounces->value());
        o.progressive=progressive->isChecked(); o.denoising=denoise->isChecked(); o.edgeAntialiasing=edge->isChecked();
        o.ssr=useSsr; o.localProbes=useProbes; o.hybridOptics=combined;
        o.ssao=effects && ssao->isChecked();o.hdrBloom=effects && hdrBloom->isChecked();
        o.ssrTemporal=useSsr && ssrTemporal->isChecked();
        o.escargot=optical && (!(useSsr||useProbes)||combined) && esc->isChecked();
        o.snailVision=o.escargot && snail->isChecked();
        o.zReflect=luma && !o.escargot && !o.ssr && !o.localProbes && zr->isChecked();
        o.reflectionCull=reflectionCull->isChecked(); o.reflectionPrepass=prepass->isChecked();
        o.ze2=ze2->isChecked(); o.ze2Temporal=temporal->isChecked();
        o.ze2SharedLight=shared->isEnabled() && shared->isChecked(); o.ze2AtomicSources=atomic->isEnabled() && atomic->isChecked();
        o.widthBucket=width->isChecked();
        save();
        apply(o,fast->isChecked());
    }
};
RenderSettingsPanel::RenderSettingsPanel(const QString& backend, Apply apply, QWidget* parent)
    : QWidget(parent), impl_(std::make_unique<Impl>()) {
    impl_->owner=this; impl_->apply=std::move(apply); impl_->backend=backend;
    impl_->build(); impl_->restore(); impl_->publish();
}
RenderSettingsPanel::~RenderSettingsPanel()=default;
void RenderSettingsPanel::setClouds(bool enabled) {
    impl_->clouds->setChecked(enabled);
}
void RenderSettingsPanel::setAtmosphere(bool enabled) {
    impl_->atmosphere->setChecked(enabled);
}
void RenderSettingsPanel::setBackend(const QString& backend) {
    impl_->backend=backend; impl_->publish();
}
}
