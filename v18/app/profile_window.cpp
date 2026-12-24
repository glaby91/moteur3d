#include "profile_window.h"
#include "../../engine/render/function_profile.h"

#include <QCheckBox>
#include <QColor>
#include <QBrush>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <algorithm>
#include <map>
#include <vector>
#include <utility>

namespace cse::warp::viewer {
namespace {
QColor colorFor(const QString& name) {
    static const char* palette[]={"#55b9bd","#e3a65b","#718fe4","#b285d9","#76b97b",
        "#de7474","#55a4df","#c2ad60","#91a3ae","#cc83ae"};
    unsigned hash=2166136261u;
    for(const auto ch:name) { hash^=ch.unicode(); hash*=16777619u; }
    return QColor(palette[hash%10]);
}
struct Segment { QString name; double ms=0; };
struct Row { QString name; double exclusive=0,inclusive=0,maximum=0,calls=0; };
QString number(double n) { return QString::number(n,'f',2); }
void fillTable(QTableWidget* table,const std::vector<Row>& rows,double denominator,bool global) {
    table->setRowCount(int(rows.size()));
    for(int i=0;i<int(rows.size());++i) {
        const auto& r=rows[size_t(i)];
        const QStringList cells=global
            ? QStringList{r.name,number(r.inclusive),number(r.calls ? r.inclusive/r.calls : 0),number(r.maximum),QString::number(qulonglong(r.calls))}
            : QStringList{r.name,number(denominator ? 100*r.exclusive/denominator : 0)+" %",
                number(r.exclusive),number(r.inclusive),number(r.maximum),QString::number(qulonglong(r.calls))};
        for(int j=0;j<cells.size();++j) {
            auto* item=new QTableWidgetItem(cells[j]);
            if(j==0) item->setForeground(colorFor(r.name).lighter(130));
            table->setItem(i,j,item);
        }
    }
}
QTableWidget* table(QWidget* parent,const QStringList& headers) {
    auto* t=new QTableWidget(0,headers.size(),parent);
    t->setHorizontalHeaderLabels(headers);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->horizontalHeader()->setStretchLastSection(true);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->verticalHeader()->hide();
    return t;
}
}
class ProfileBar final : public QWidget {
public:
    explicit ProfileBar(QWidget* parent):QWidget(parent) { setMinimumHeight(34); }
    void setSegments(std::vector<Segment> values) {
        values_=std::move(values);
        double total=0; for(const auto& v:values_)total+=std::max(0.,v.ms);
        QStringList labels;
        if(total>0)for(const auto& v:values_)if(v.ms>0)
            labels << QString("%1 · %2 ms · %3 %").arg(v.name).arg(v.ms,0,'f',2).arg(100*v.ms/total,0,'f',1);
        setToolTip(labels.join('\n')); update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this); p.fillRect(rect(),QColor("#253443"));
        double total=0; for(const auto& v:values_) total+=std::max(0.,v.ms);
        if(total<=0) return;
        double x=0;
        for(const auto& v:values_) {
            if(v.ms<=0) continue;
            const double w=width()*v.ms/total;
            const QRectF box(x,0,w,height());
            p.fillRect(box,colorFor(v.name));
            if(w>55) {
                p.setPen(QColor("#101923"));
                const auto label=fontMetrics().elidedText(v.name,Qt::ElideRight,int(w)-6);
                p.drawText(box.adjusted(3,0,-3,0),Qt::AlignCenter,label);
            }
            x+=w;
        }
    }
private:
    std::vector<Segment> values_;
};

ProfileWindow::ProfileWindow(QWidget* parent):QDialog(parent) {
    setWindowTitle("CSE WARP — Profilage global");
    setWindowFlag(Qt::Window,true);
    resize(920,620);
    auto* layout=new QVBoxLayout(this);
    auto* actions=new QHBoxLayout;
    enabled_=new QCheckBox("Mesures actives",this);
    auto* reset=new QPushButton("Réinitialiser",this);
    auto* save=new QPushButton("Exporter JSON…",this);
    actions->addWidget(enabled_); actions->addStretch(); actions->addWidget(reset); actions->addWidget(save);
    layout->addLayout(actions);
    auto* tabs=new QTabWidget(this); layout->addWidget(tabs,1);
    auto* render=new QWidget(tabs); auto* rl=new QVBoxLayout(render);
    summary_=new QLabel("En attente d’une image mesurée…",render); rl->addWidget(summary_);
    rl->addWidget(new QLabel("Temps écoulé · segments exclusifs du thread de rendu",render));
    cpuBar_=new ProfileBar(render); rl->addWidget(cpuBar_);
    cpu_=table(render,{"Fonction","Part","Exclusif ms","Inclusif ms","Max ms","Appels"}); rl->addWidget(cpu_,1);
    gpuSummary_=new QLabel("GPU · aucun horodatage disponible",render); rl->addWidget(gpuSummary_);
    gpuBar_=new ProfileBar(render); rl->addWidget(gpuBar_);
    tabs->addTab(render,"Image CPU / GPU");
    auto* threads=new QWidget(tabs); auto* tl=new QVBoxLayout(threads);
    auto* threadNote=new QLabel("Temps cumulés des threads CPU auxiliaires. Ils peuvent dépasser le temps de l’image.",threads);
    threadNote->setWordWrap(true); tl->addWidget(threadNote);
    workers_=table(threads,{"Fonction","Part","Exclusif ms","Inclusif ms","Max ms","Appels"});
    tl->addWidget(workers_); tabs->addTab(threads,"Threads CPU");
    auto* global=new QWidget(tabs); auto* gl=new QVBoxLayout(global);
    auto* note=new QLabel("Activités de l’application depuis la dernière remise à zéro. Les durées peuvent se chevaucher.",global);
    note->setWordWrap(true); gl->addWidget(note);
    activities_=table(global,{"Activité","Total ms","Moyenne ms","Max ms","Appels"}); gl->addWidget(activities_);
    tabs->addTab(global,"Fonctionnalités");
    connect(enabled_,&QCheckBox::toggled,this,[this](bool on){setCollecting(on);});
    connect(reset,&QPushButton::clicked,this,[this]{
        frames_.clear(); backend_.clear(); cse::warp::profile::resetActivities(); refresh();
    });
    connect(save,&QPushButton::clicked,this,[this]{exportReport();});
    connect(this,&QDialog::finished,this,[this](int){enabled_->setChecked(false);});
    timer_=new QTimer(this); timer_->setInterval(500);
    connect(timer_,&QTimer::timeout,this,[this]{if(enabled_->isChecked())refresh();});
    timer_->start();
}
void ProfileWindow::openCollection() {
    show(); raise(); activateWindow(); enabled_->setChecked(true);
}
void ProfileWindow::setCollecting(bool enabled) {
    cse::warp::profile::setActivitiesEnabled(enabled);
    if(collectionChanged)collectionChanged(enabled);
    if(enabled)refresh();
}
void ProfileWindow::acceptFrame(const QJsonObject& metrics) {
    if(!enabled_->isChecked())return;
    const auto frame=metrics.value("function_profile").toObject();
    if(frame.isEmpty())return;
    const auto backend=metrics.value("backend").toString();
    if(backend_!=backend) {frames_.clear();backend_=backend;}
    frames_.push_back(frame);
    if(frames_.size()>120)frames_.pop_front();
}
void ProfileWindow::refresh() {
    if(frames_.empty()) {
        summary_->setText("En attente d’une image mesurée…");
        cpu_->setRowCount(0); workers_->setRowCount(0); cpuBar_->setSegments({}); gpuBar_->setSegments({});
        gpuSummary_->setText("GPU · aucun horodatage disponible");
    } else {
        const size_t n=std::min<size_t>(30,frames_.size());
        std::map<QString,Row> byName,workerRows; double wall=0,unscoped=0;
        for(size_t i=frames_.size()-n;i<frames_.size();++i) {
            const auto& f=frames_[i]; wall+=f.value("wall_ms").toDouble();
            unscoped+=f.value("unscoped_ms").toDouble();
            for(const auto& value:f.value("main").toArray()) {
                const auto o=value.toObject(); const auto name=o.value("name").toString();
                auto& r=byName[name]; r.name=name;
                r.exclusive+=o.value("exclusive_ms").toDouble(); r.inclusive+=o.value("inclusive_ms").toDouble();
                r.maximum=std::max(r.maximum,o.value("max_ms").toDouble()); r.calls+=o.value("calls").toDouble();
            }
            for(const auto& value:f.value("workers").toArray()) {
                const auto o=value.toObject(); const auto name=o.value("name").toString();
                auto& r=workerRows[name]; r.name=name;
                r.exclusive+=o.value("exclusive_ms").toDouble(); r.inclusive+=o.value("inclusive_ms").toDouble();
                r.maximum=std::max(r.maximum,o.value("max_ms").toDouble()); r.calls+=o.value("calls").toDouble();
            }
        }
        auto& other=byName["Autres / non instrumenté"]; other.name="Autres / non instrumenté";
        other.exclusive=unscoped; other.inclusive=unscoped;
        std::vector<Row> rows;
        for(auto& entry:byName) { auto r=entry.second; r.exclusive/=n; r.inclusive/=n; rows.push_back(r); }
        std::sort(rows.begin(),rows.end(),[](const Row& a,const Row& b){return a.exclusive>b.exclusive;});
        wall/=n; std::vector<Segment> segments;
        for(const auto& r:rows)segments.push_back({r.name,r.exclusive});
        cpuBar_->setSegments(std::move(segments)); fillTable(cpu_,rows,wall,false);
        std::vector<Row> wr; double workerTotal=0;
        for(auto& entry:workerRows) {
            auto r=entry.second; r.exclusive/=n; r.inclusive/=n; workerTotal+=r.exclusive; wr.push_back(r);
        }
        std::sort(wr.begin(),wr.end(),[](const Row& a,const Row& b){return a.exclusive>b.exclusive;});
        fillTable(workers_,wr,workerTotal,false);
        summary_->setText(QString("%1 · %2 ms/image · moyenne %3 images · appels cumulés")
            .arg(backend_,number(wall)).arg(qulonglong(n)));
        std::vector<Segment> gpu; double total=0;
        for(const auto& value:frames_.back().value("gpu").toArray()) {
            const auto o=value.toObject(); const double ms=o.value("ms").toDouble();
            gpu.push_back({o.value("name").toString(),ms}); total+=ms;
        }
        gpuSummary_->setText(gpu.empty() ? "GPU · horodatage indisponible pour ce backend"
            : "GPU · "+number(total)+" ms · dernière mesure disponible, potentiellement différée");
        gpuBar_->setSegments(std::move(gpu));
    }
    const auto snapshot=cse::warp::profile::activitySnapshot();
    std::vector<Row> rows;
    for(size_t i=0;i<cse::warp::profile::activityCount;++i) {
        const auto& s=snapshot.values[i];
        if(s.calls)rows.push_back({QString::fromUtf8(cse::warp::profile::activityNames[i]),0,s.inclusive,s.maximum,double(s.calls)});
    }
    std::sort(rows.begin(),rows.end(),[](const Row& a,const Row& b){return a.inclusive>b.inclusive;});
    fillTable(activities_,rows,0,true);
}
void ProfileWindow::exportReport() {
    const auto path=QFileDialog::getSaveFileName(this,"Exporter le profil","warp-profile.json","JSON (*.json)");
    if(path.isEmpty())return;
    QJsonArray frames,activities;
    for(const auto& f:frames_)frames.append(f);
    const auto snapshot=cse::warp::profile::activitySnapshot();
    for(size_t i=0;i<cse::warp::profile::activityCount;++i) {
        const auto& s=snapshot.values[i];
        if(s.calls)activities.append(QJsonObject{{"name",QString::fromUtf8(cse::warp::profile::activityNames[i])},
            {"total_ms",s.inclusive},{"max_ms",s.maximum},{"calls",double(s.calls)}});
    }
    QSaveFile file(path);
    if(file.open(QIODevice::WriteOnly)) {
        const auto data=QJsonDocument(QJsonObject{{"backend",backend_},{"frames",frames},{"activities",activities}})
            .toJson(QJsonDocument::Indented);
        if(file.write(data)==data.size())file.commit();
    }
}
}
