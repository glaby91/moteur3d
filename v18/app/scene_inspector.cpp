#include "scene_inspector.h"
#include "../../engine/scene/object_scene_runtime.h"
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QSaveFile>
#include <QTabWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <map>
#include <set>

namespace cse::warp::viewer {
struct SceneInspector::Impl {
    std::shared_ptr<scene::Runtime> runtime;
    std::function<void()> changed;
    std::map<std::string,scene::Transform> transforms;
    QComboBox *objects=nullptr,*materials=nullptr,*receiverPolicy=nullptr;
    QDoubleSpinBox *xyz[3]{},*rough=nullptr,*metal=nullptr,*trans=nullptr;
    QLabel* status=nullptr;
    static QDoubleSpinBox* number(double min,double max,int decimals) {
        auto* n=new QDoubleSpinBox; n->setRange(min,max); n->setDecimals(decimals); return n;
    }
    void selectObject() {
        auto it=transforms.find(objects->currentData().toString().toStdString());
        if(it==transforms.end())return;
        const auto& t=it->second.translation;
        xyz[0]->setValue(t.x); xyz[1]->setValue(t.y); xyz[2]->setValue(t.z);
        const auto instance=runtime->scene().instances.find(it->first);
        if(instance!=runtime->scene().instances.end())
            receiverPolicy->setCurrentIndex(int(instance->second.zEscargotPolicy));
    }
    void selectMaterial() {
        const auto catalog=runtime->resourceCatalog();
        const auto* m=catalog?catalog->material(materials->currentData().toString().toStdString()):nullptr;
        if(!m)return;
        rough->setValue(m->roughness); metal->setValue(m->metallic); trans->setValue(m->transmission);
    }
};
SceneInspector::SceneInspector(std::shared_ptr<scene::Runtime> runtime,std::function<void()> changed,QWidget* parent)
    : QWidget(parent,Qt::Window),impl_(std::make_shared<Impl>()) {
    auto p=impl_; p->runtime=std::move(runtime); p->changed=std::move(changed);
    setWindowTitle("Éditeur de scène et matériaux"); resize(480,380);
    auto* layout=new QVBoxLayout(this); auto* tabs=new QTabWidget; layout->addWidget(tabs);
    auto* objectPage=new QWidget; auto* ol=new QVBoxLayout(objectPage); auto* form=new QFormLayout;
    ol->addLayout(form); p->objects=new QComboBox; form->addRow("Objet",p->objects);
    for(int i=0;i<3;++i) {p->xyz[i]=Impl::number(-1000000,1000000,3); form->addRow(QString("Position locale %1").arg(QString("XYZ")[i]),p->xyz[i]);}
    std::map<std::string,scene::Transform> sorted;
    for(const auto& item:p->runtime->scene().instances) sorted.emplace(item.first,item.second.transform);
    p->transforms=sorted;
    for(const auto& item:sorted) p->objects->addItem(QString::fromStdString(item.first),QString::fromStdString(item.first));
    p->receiverPolicy=new QComboBox;
    p->receiverPolicy->addItem("Par défaut");
    p->receiverPolicy->addItem("Autorisé");
    p->receiverPolicy->addItem("Interdit");
    p->receiverPolicy->setToolTip("Autorise les reflets projetés si la surface est éligible. Le matériau reste actif dans tous les cas.");
    form->addRow("Z-Escargot sur cet objet",p->receiverPolicy);
    auto* apply=new QPushButton("Appliquer la position"); ol->addWidget(apply);
    auto* applyOptics=new QPushButton("Appliquer le réglage Z-Escargot"); ol->addWidget(applyOptics);
    auto* exportOptics=new QPushButton("Exporter le réglage de l’objet"); ol->addWidget(exportOptics);
    ol->addStretch();
    tabs->addTab(objectPage,"Objets");
    connect(p->objects,&QComboBox::currentIndexChanged,this,[p](int){p->selectObject();});
    connect(apply,&QPushButton::clicked,this,[p]{
        const auto id=p->objects->currentData().toString().toStdString();
        auto it=p->transforms.find(id); if(it==p->transforms.end())return;
        auto t=it->second; t.translation={p->xyz[0]->value(),p->xyz[1]->value(),p->xyz[2]->value()};
        if(!p->runtime->queueTransform(id,t)) {p->status->setText("Modification refusée.");return;}
        it->second=t; p->status->setText("Position envoyée au moteur."); if(p->changed)p->changed();
    });
    connect(applyOptics,&QPushButton::clicked,this,[p]{
        const auto id=p->objects->currentData().toString().toStdString();
        const int selected=p->receiverPolicy->currentIndex();
        if(selected<0 || selected>2 || !p->runtime->setZEscargotPolicy(id,scene::ZEscargotPolicy(selected))){
            p->status->setText("Réglage refusé.");return;
        }
        p->status->setText("Réglage Z-Escargot appliqué à la scène.");
        if(p->changed)p->changed();
    });
    connect(exportOptics,&QPushButton::clicked,this,[this,p]{
        const auto id=p->objects->currentData().toString();
        const auto instance=p->runtime->scene().instances.find(id.toStdString());
        if(instance==p->runtime->scene().instances.end())return;
        const auto path=QFileDialog::getSaveFileName(this,"Exporter le réglage de l’objet",{},"JSON (*.json)");
        if(path.isEmpty())return;
        auto props=QJsonDocument::fromJson(QByteArray::fromStdString(instance->second.propertiesJson)).object();
        const int policy=int(instance->second.zEscargotPolicy);
        if(policy==0)props.remove("zEscargotReceiver");
        else props.insert("zEscargotReceiver",policy==1);
        QJsonObject patch{{"instanceId",id},{"properties",props}};
        QSaveFile file(path);
        if(!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(patch).toJson())<0 || !file.commit())
            p->status->setText("Échec de l’export.");
        else p->status->setText("Réglage exporté.");
    });
    auto* materialPage=new QWidget; auto* ml=new QVBoxLayout(materialPage); auto* mf=new QFormLayout; ml->addLayout(mf);
    p->materials=new QComboBox; mf->addRow("Matériau",p->materials);
    p->rough=Impl::number(0,1,3); p->metal=Impl::number(0,1,3); p->trans=Impl::number(0,1,3);
    mf->addRow("Rugosité",p->rough); mf->addRow("Métal",p->metal); mf->addRow("Transmission",p->trans);
    std::set<std::string> ids;
    for(const auto& a:p->runtime->scene().assets) for(const auto& m:a.second.materials) ids.insert(m.second);
    for(const auto& i:p->runtime->scene().instances) for(const auto& m:i.second.materialOverrides) ids.insert(m.second);
    const auto catalog=p->runtime->resourceCatalog();
    for(const auto& id:ids) if(catalog && catalog->material(id))
        p->materials->addItem(QString::fromStdString(id),QString::fromStdString(id));
    auto* exportPatch=new QPushButton("Exporter les paramètres JSON"); ml->addWidget(exportPatch);
    ml->addWidget(new QLabel("Les paramètres exportés restent séparés des ressources chargées.")); ml->addStretch();
    tabs->addTab(materialPage,"Matériaux");
    connect(p->materials,&QComboBox::currentIndexChanged,this,[p](int){p->selectMaterial();});
    connect(exportPatch,&QPushButton::clicked,this,[this,p]{
        if(p->materials->currentIndex()<0)return;
        const auto path=QFileDialog::getSaveFileName(this,"Exporter le matériau",{},"JSON (*.json)");
        if(path.isEmpty())return;
        QJsonObject data{{"material_id",p->materials->currentData().toString()},
            {"roughness",p->rough->value()},{"metallic",p->metal->value()},{"transmission",p->trans->value()}};
        QSaveFile file(path);
        if(!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(data).toJson())<0 || !file.commit())
            p->status->setText("Échec de l’export.");
        else p->status->setText("Paramètres exportés.");
    });
    p->status=new QLabel; layout->addWidget(p->status); p->selectObject(); p->selectMaterial();
}
}
