#include "hardware_lab.h"
#include <QCoreApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTabWidget>
#include <QVBoxLayout>

namespace cse::warp::viewer {
HardwareLabWindow::HardwareLabWindow(QWidget* parent) : QWidget(parent,Qt::Window) {
    setWindowTitle("Laboratoire matériel");
    resize(760,480);
    auto* layout=new QVBoxLayout(this);
    auto* tabs=new QTabWidget(this); layout->addWidget(tabs);
    auto* gpu=new QWidget; auto* gpuLayout=new QVBoxLayout(gpu);
    auto* gpuRow=new QHBoxLayout; gpuScript_=new QLineEdit; gpuScript_->setReadOnly(true);
    gpuRow->addWidget(gpuScript_); auto* gpuBrowse=new QPushButton("Choisir le script…"); gpuRow->addWidget(gpuBrowse);
    gpuLayout->addLayout(gpuRow);
    gpuLayout->addWidget(new QLabel("Z-GPU nécessite le package Windows extrait avec ZGpuAnalyzer.exe."));
    seconds_=new QSpinBox; seconds_->setRange(1,14400); seconds_->setValue(60); seconds_->setSuffix(" s");
    gpuLayout->addWidget(seconds_);
    auto* actions=new QHBoxLayout; gpuLayout->addLayout(actions);
    auto* detect=new QPushButton("Détecter"); auto* start=new QPushButton("Mesurer"); auto* stop=new QPushButton("Arrêter");
    actions->addWidget(detect); actions->addWidget(start); actions->addWidget(stop); actions->addStretch();
    tabs->addTab(gpu,"Z-GPU");
    connect(gpuBrowse,&QPushButton::clicked,this,[this]{choose(gpuScript_,"Z_GPU_ANALYZER.ps1");});
    connect(detect,&QPushButton::clicked,this,[this]{launch(gpuScript_->text(),{"-Action","Detect","-NoUpload"});});
    connect(start,&QPushButton::clicked,this,[this]{launch(gpuScript_->text(),{"-Action","Start","-Seconds",QString::number(seconds_->value()),"-TargetPid",QString::number(QCoreApplication::applicationPid()),"-ParentPid",QString::number(QCoreApplication::applicationPid()),"-NoUpload"});});
    connect(stop,&QPushButton::clicked,this,[this]{launch(gpuScript_->text(),{"-Action","Stop","-NoUpload"},true);});
    auto* genesis=new QWidget; auto* gl=new QVBoxLayout(genesis);
    auto* gr=new QHBoxLayout; genesisScript_=new QLineEdit; genesisScript_->setReadOnly(true); gr->addWidget(genesisScript_);
    auto* gb=new QPushButton("Choisir le script…"); gr->addWidget(gb); gl->addLayout(gr);
    gl->addWidget(new QLabel("Genesis utilise son exécutable et sa scène de benchmark existants."));
    auto* run=new QPushButton("Lancer le benchmark Genesis"); gl->addWidget(run); gl->addStretch();
    tabs->addTab(genesis,"Genesis");
    auto* memory=new QWidget;auto* ml=new QVBoxLayout(memory);
    auto* explanation=new QLabel("Mesure CPU et transferts GPU DirectX 11 et Vulkan. Le rendu et la physique sont suspendus pendant le test.");
    explanation->setWordWrap(true);ml->addWidget(explanation);
    auto* memoryRun=new QPushButton("Mesurer la mémoire et enregistrer le rapport…");
    ml->addWidget(memoryRun);ml->addStretch();
    tabs->addTab(memory,"Mémoire CPU / GPU");
    connect(gb,&QPushButton::clicked,this,[this]{choose(genesisScript_,"BENCH_GENESIS017.ps1");});
    connect(run,&QPushButton::clicked,this,[this]{launch(genesisScript_->text(),{"-Height","720","-Frames","3","-Cameras","4","-Rounds","2"});});
    output_=new QPlainTextEdit; output_->setReadOnly(true); output_->setMaximumBlockCount(4000); layout->addWidget(output_,1);
    auto setup=[this](QProcess*& p) {
        p=new QProcess(this); auto* current=p;
        connect(current,&QProcess::readyReadStandardOutput,this,[this,current]{output_->appendPlainText(QString::fromLocal8Bit(current->readAllStandardOutput()));});
        connect(current,&QProcess::readyReadStandardError,this,[this,current]{output_->appendPlainText(QString::fromLocal8Bit(current->readAllStandardError()));});
        connect(current,&QProcess::errorOccurred,this,[this,current](QProcess::ProcessError){output_->appendPlainText(current->errorString());});
        connect(current,&QProcess::finished,this,[this,current](int code,QProcess::ExitStatus){if(current==process_) gpuStarted_=false; output_->appendPlainText(QString("Processus terminé · %1").arg(code));});
    };
    setup(process_); setup(auxiliary_);
    memoryProcess_=new QProcess(this);
    connect(memoryProcess_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e) {
        output_->appendPlainText(memoryProcess_->errorString());
        if(e==QProcess::FailedToStart)finishMemoryRun();
    });
    connect(memoryProcess_,&QProcess::finished,this,[this](int code,QProcess::ExitStatus) {
        output_->appendPlainText(QString("Mesure mémoire terminée · %1").arg(code));
        finishMemoryRun();
    });
    connect(memoryRun,&QPushButton::clicked,this,[this] {
        if(memoryActive_ || memoryProcess_->state()!=QProcess::NotRunning)return;
        if(process_->state()!=QProcess::NotRunning || auxiliary_->state()!=QProcess::NotRunning) {
            output_->appendPlainText("Arrêtez les autres mesures matérielles avant de lancer ce test.");return;
        }
        const auto path=QFileDialog::getSaveFileName(this,"Rapport mémoire",
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)+"/WARP-memoire.json","JSON (*.json)");
        if(path.isEmpty())return;
        if(!prepareMemoryRun || !prepareMemoryRun([this,path] {
            memoryProcess_->start(QCoreApplication::applicationFilePath(),{"--memory-benchmark",path});
        })) {
            output_->appendPlainText("Une mesure est déjà en cours.");return;
        }
        memoryActive_=true;
        setEnabled(false);
        output_->appendPlainText("Mesure mémoire · "+path);
    });
}
void HardwareLabWindow::finishMemoryRun() {
    if(!memoryActive_)return;
    memoryActive_=false;
    setEnabled(true);
    if(resumeViewer)resumeViewer();
}
HardwareLabWindow::~HardwareLabWindow() {
    if(memoryProcess_ && memoryProcess_->state()!=QProcess::NotRunning) {
        memoryProcess_->disconnect(this);memoryProcess_->kill();memoryProcess_->waitForFinished(3000);
    }
    if(gpuStarted_ && process_ && process_->state()!=QProcess::NotRunning && gpuScript_ && !gpuScript_->text().isEmpty()) {
        QProcess::startDetached("powershell.exe",{"-NoProfile","-NonInteractive","-File",gpuScript_->text(),"-Action","Stop","-NoUpload"});
    }
}
void HardwareLabWindow::choose(QLineEdit* field,const QString& expected) {
    const auto path=QFileDialog::getOpenFileName(this,"Choisir le script "+expected,{},"PowerShell (*.ps1)");
    if(path.isEmpty())return;
    if(QFileInfo(path).fileName().compare(expected,Qt::CaseInsensitive)!=0) {
        output_->appendPlainText("Le nom du script doit être "+expected); return;
    }
    field->setText(path);
}
void HardwareLabWindow::launch(const QString& script,const QStringList& args,bool auxiliary) {
    if(script.isEmpty() || !QFileInfo::exists(script)) {output_->appendPlainText("Choisissez le script correspondant.");return;}
    auto* p=auxiliary?auxiliary_:process_;
    if(p->state()!=QProcess::NotRunning) {output_->appendPlainText("Une opération est déjà en cours.");return;}
    QStringList command{"-NoProfile","-NonInteractive","-File",script}; command.append(args);
    p->setWorkingDirectory(QFileInfo(script).absolutePath());
    output_->appendPlainText("Démarrage · "+QFileInfo(script).fileName());
    if(!auxiliary) gpuStarted_=args.contains("Start");
    p->start("powershell.exe",command);
}
}
