#include "benchmark_window.h"
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QRegularExpression>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

namespace cse::warp::viewer {
BenchmarkWindow::BenchmarkWindow(QString scene,QWidget* parent):QDialog(parent),scene_(std::move(scene)) {
    setWindowTitle("CSE WARP — Laboratoire de performance"); setWindowFlag(Qt::Window,true); resize(720,580);
    auto* layout=new QVBoxLayout(this); auto* form=new QFormLayout;
    mode_=new QComboBox(this); mode_->addItem("Rapide"); mode_->addItem("Complet");
    form->addRow("Campagne",mode_);
    auto pathRow=[this](QLineEdit*& edit,const QString& initial,bool directory) {
        auto* row=new QWidget(this); auto* box=new QHBoxLayout(row); box->setContentsMargins(0,0,0,0);
        edit=new QLineEdit(initial,row); auto* browse=new QPushButton("Parcourir…",row);
        box->addWidget(edit,1);box->addWidget(browse);
        auto* field=edit;
        connect(browse,&QPushButton::clicked,this,[this,field,directory]{
            const auto path=directory ? QFileDialog::getExistingDirectory(this,"Dossier de sortie",field->text())
                : QFileDialog::getOpenFileName(this,"Rapport de référence",field->text(),"JSON (*.json)");
            if(!path.isEmpty())field->setText(path);
        });return row;
    };
    form->addRow("Dossier",pathRow(output_,QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath("CSE-WARP-Benchmarks"),true));
    form->addRow("Référence JSON",pathRow(baseline_,{},false));
    layout->addLayout(form);
    auto* choices=new QHBoxLayout;
    dx_=new QCheckBox("DX11",this);vk_=new QCheckBox("Vulkan",this);lt_=new QCheckBox("LumaTrace",this);
    compute_=new QCheckBox("Compute",this);cpu_=new QCheckBox("CPU/GI",this);
    for(auto* c:{dx_,vk_,lt_,compute_,cpu_})choices->addWidget(c);
    dx_->setChecked(true);vk_->setChecked(true);lt_->setChecked(true);layout->addLayout(choices);
    auto* note=new QLabel("DX11, Vulkan et LumaTrace sont mesurés avec Z-Escargot coupé puis activé. "
        "Le CPU/GI utilise 320 × 180. Les durées incluent la lecture des pixels.",this);
    note->setWordWrap(true);layout->addWidget(note);
    upload_=new QCheckBox("Envoyer JSON et CSV sur GitHub",this);
    upload_->setEnabled(!qgetenv("CSE_WARP_BENCH_GITHUB_TOKEN").isEmpty());
    upload_->setToolTip("Nécessite CSE_WARP_BENCH_GITHUB_TOKEN avec accès Contents en écriture.");
    repository_=new QLineEdit("glaby91/moteur3d",this); repository_->setEnabled(false);
    remote_=new QCheckBox("Exécuter un scénario PowerShell en ligne",this);
    scriptUrl_=new QLineEdit(this);scriptUrl_->setPlaceholderText("https://…/scenario.ps1");
    scriptHash_=new QLineEdit(this);scriptHash_->setPlaceholderText("SHA-256 attendu (64 caractères)");
    auto* remoteForm=new QFormLayout;
    remoteForm->addRow("URL du script",scriptUrl_);remoteForm->addRow("Empreinte",scriptHash_);
    layout->addWidget(remote_);layout->addLayout(remoteForm);
    auto* remoteNote=new QLabel("En mode script, les paramètres de campagne ci-dessus sont définis par le script.",this);
    remoteNote->setWordWrap(true); remoteNote->setVisible(false); layout->addWidget(remoteNote);
    connect(remote_,&QCheckBox::toggled,remoteNote,&QWidget::setVisible);
    scriptUrl_->setEnabled(false);scriptHash_->setEnabled(false);
    connect(remote_,&QCheckBox::toggled,scriptUrl_,&QWidget::setEnabled);
    connect(remote_,&QCheckBox::toggled,scriptHash_,&QWidget::setEnabled);
    layout->addWidget(upload_); auto* repoForm=new QFormLayout;repoForm->addRow("Dépôt",repository_);layout->addLayout(repoForm);
    connect(upload_,&QCheckBox::toggled,repository_,&QWidget::setEnabled);
    status_=new QLabel("Prêt. Les campagnes utilisent un processus séparé.",this);
    status_->setWordWrap(true);layout->addWidget(status_);layout->addStretch();
    auto* actions=new QHBoxLayout;start_=new QPushButton("Lancer",this);cancel_=new QPushButton("Annuler",this);
    auto* open=new QPushButton("Ouvrir les résultats",this);
    actions->addWidget(start_);actions->addWidget(cancel_);actions->addWidget(open);layout->addLayout(actions);
    cancel_->setEnabled(false);
    process_=new QProcess(this);process_->setProcessChannelMode(QProcess::SeparateChannels);
    timer_=new QTimer(this);timer_->setInterval(500);
    connect(timer_,&QTimer::timeout,this,[this]{poll();});
    connect(start_,&QPushButton::clicked,this,[this]{start();});
    connect(cancel_,&QPushButton::clicked,this,[this]{cancel();});
    connect(open,&QPushButton::clicked,this,[this]{QDesktopServices::openUrl(QUrl::fromLocalFile(runDir_.isEmpty()?output_->text():runDir_));});
    connect(process_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
        if(e==QProcess::FailedToStart) {timer_->stop();start_->setEnabled(true);cancel_->setEnabled(false);
            status_->setText("Impossible de démarrer la campagne.");}
    });
    connect(process_,&QProcess::finished,this,[this](int code,QProcess::ExitStatus exit){
        timer_->stop();poll();start_->setEnabled(true);cancel_->setEnabled(false);
        status_->setText(code==0 && exit==QProcess::NormalExit ? "Campagne terminée · "+runDir_
            : code==2 ? "Campagne annulée · résultats partiels conservés"
            : code==3 ? "Résultats locaux conservés, envoi GitHub en échec · "+runDir_
            : code==4 ? "Campagne terminée avec des backends en erreur · "+runDir_
            : "Campagne interrompue · "+runDir_);
        if(closeAfter_) {closeAfter_=false; close();}
    });
}
BenchmarkWindow::~BenchmarkWindow() {
    if(process_->state()!=QProcess::NotRunning) {process_->kill();process_->waitForFinished(2000);}
}
void BenchmarkWindow::start() {
    if(process_->state()!=QProcess::NotRunning)return;
    if (remote_->isChecked()) {
        const QUrl url(scriptUrl_->text().trimmed());
        const QString hash=scriptHash_->text().trimmed();
        if (!url.isValid() || url.scheme()!="https" || url.host().isEmpty() || !url.userInfo().isEmpty() ||
            !QRegularExpression("^[a-fA-F0-9]{64}$").match(hash).hasMatch()) {
            status_->setText("Une URL HTTPS et une empreinte SHA-256 valide sont nécessaires.");return;
        }
        if (output_->text().trimmed().isEmpty()) {status_->setText("Choisir un dossier de sortie.");return;}
        if (QMessageBox::question(this,"Exécuter le scénario",
            "Le script vérifié sera exécuté avec vos droits et pourra accéder à vos fichiers. "
            "Confirmez uniquement si sa source et son empreinte sont fiables.",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
        runDir_=QDir(output_->text()).filePath(QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss")+"-"+
            QUuid::createUuid().toString(QUuid::WithoutBraces).left(8));
        if (!QDir().mkpath(runDir_)) {status_->setText("Création du dossier impossible.");return;}
        cancelFile_=QDir(runDir_).filePath("cancel.request");
        const QString wrapper=QDir(runDir_).filePath("Invoke-WarpRemoteBenchmark.ps1");
        if (!QFile::copy(":/benchmark/Invoke-WarpRemoteBenchmark.ps1",wrapper)) {
            status_->setText("Extraction du lanceur impossible.");return;
        }
        const QString ps=QDir(qEnvironmentVariable("SystemRoot")).filePath("System32/WindowsPowerShell/v1.0/powershell.exe");
        if (!QFile::exists(ps)) {status_->setText("Windows PowerShell introuvable.");return;}
        QStringList args{"-NoProfile","-NonInteractive","-File",wrapper,"-Url",url.toString(),
            "-Sha256",hash,"-Executable",QCoreApplication::applicationFilePath(),
            "-Scene",scene_,"-Output",runDir_,"-CancelFile",cancelFile_};
        start_->setEnabled(false);cancel_->setEnabled(true);status_->setText("Téléchargement et vérification du script…");
        process_->start(ps,args);timer_->start();return;
    }
    QStringList backends;
    if(dx_->isChecked())backends<<"dx11_raster";if(vk_->isChecked())backends<<"vulkan";
    if(lt_->isChecked())backends<<"lumatrace";if(compute_->isChecked())backends<<"dx11_compute";
    if(cpu_->isChecked())backends<<"cpu_gi";
    if(backends.isEmpty() || output_->text().trimmed().isEmpty()) {status_->setText("Choisir un backend et un dossier.");return;}
    if(upload_->isChecked() && repository_->text().trimmed().isEmpty()) {status_->setText("Indiquer un dépôt GitHub.");return;}
    if(!baseline_->text().isEmpty() && !QFile::exists(baseline_->text())) {status_->setText("Référence introuvable.");return;}
    runDir_=QDir(output_->text()).filePath(QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss")+"-"+
        QUuid::createUuid().toString(QUuid::WithoutBraces).left(8));
    if(!QDir().mkpath(runDir_)) {status_->setText("Création du dossier impossible.");return;}
    cancelFile_=QDir(runDir_).filePath("cancel.request");
    QStringList args{"--benchmark-run","--scene",scene_,"--benchmark-dir",runDir_,
        "--benchmark-mode",mode_->currentIndex()?"full":"quick","--benchmark-backends",backends.join(','),
        "--benchmark-cancel-file",cancelFile_};
    if(upload_->isChecked() && repository_->text().trimmed().isEmpty()) {status_->setText("Indiquer un dépôt GitHub.");return;}
    if(!baseline_->text().isEmpty())args<<"--benchmark-baseline"<<baseline_->text();
    if(upload_->isChecked())args<<"--benchmark-upload-repo"<<repository_->text().trimmed();
    start_->setEnabled(false);cancel_->setEnabled(true);status_->setText("Démarrage…");
    process_->start(QCoreApplication::applicationFilePath(),args);timer_->start();
}
void BenchmarkWindow::cancel() {
    if(process_->state()==QProcess::NotRunning)return;
    QFile file(cancelFile_);if(file.open(QIODevice::WriteOnly))file.write("cancel");
    cancel_->setEnabled(false);status_->setText("Annulation demandée après l’image courante…");
    QTimer::singleShot(10000,this,[this]{
        if(process_->state()!=QProcess::NotRunning && QFile::exists(cancelFile_))process_->kill();
    });
}
void BenchmarkWindow::poll() {
    QFile f(QDir(runDir_).filePath("benchmark.progress.txt"));
    if(f.open(QIODevice::ReadOnly))status_->setText(QString::fromUtf8(f.readAll()));
}
void BenchmarkWindow::closeEvent(QCloseEvent* e) {
    if(process_->state()!=QProcess::NotRunning) {closeAfter_=true;cancel();e->ignore();return;}
    QDialog::closeEvent(e);
}
}

