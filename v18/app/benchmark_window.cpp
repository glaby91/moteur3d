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
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QSpinBox>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

namespace cse::warp::viewer {
BenchmarkWindow::BenchmarkWindow(QString scene,QWidget* parent):QDialog(parent),scene_(std::move(scene)) {
    setWindowTitle("CSE WARP — Laboratoire de performance"); setWindowFlag(Qt::Window,true); resize(720,640);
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
    form->addRow("Images de référence",pathRow(imageReference_,{},true));
    frameTimeout_=new QSpinBox(this);frameTimeout_->setRange(0,86400);
    frameTimeout_->setValue(300);frameTimeout_->setSuffix(" s");
    frameTimeout_->setToolTip("Délai maximal par image. Zéro désactive le délai.");
    form->addRow("Délai par image",frameTimeout_);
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
    layout->addWidget(remote_);
    manual_=new QCheckBox("Saisir une URL manuellement",this);
    manual_->setVisible(false);layout->addWidget(manual_);
    catalogWidget_=new QWidget(this);
    auto* catalogForm=new QFormLayout(catalogWidget_);
    catalogForm->setContentsMargins(0,0,0,0);
    auto* branchRow=new QWidget(catalogWidget_);
    auto* branchLayout=new QHBoxLayout(branchRow);
    branchLayout->setContentsMargins(0,0,0,0);
    QString initialBranch=QStringLiteral(WARP_GIT_BRANCH);
    if(initialBranch=="local")initialBranch="codex/v18-backend-adaptation";
    branch_=new QLineEdit(initialBranch,branchRow);
    auto* refresh=new QPushButton("Actualiser",branchRow);
    branchLayout->addWidget(branch_,1);branchLayout->addWidget(refresh);
    catalogForm->addRow("Branche de benchmark",branchRow);
    scenarios_=new QComboBox(catalogWidget_);
    catalogForm->addRow("Scénario GitHub",scenarios_);
    description_=new QLabel(catalogWidget_);description_->setWordWrap(true);description_->setTextFormat(Qt::PlainText);
    catalogStatus_=new QLabel(catalogWidget_);catalogStatus_->setWordWrap(true);catalogStatus_->setTextFormat(Qt::PlainText);
    catalogForm->addRow(description_);catalogForm->addRow(catalogStatus_);
    catalogWidget_->setVisible(false);layout->addWidget(catalogWidget_);
    catalog_=new BenchmarkCatalogClient(this);
    catalogTimer_=new QTimer(this);catalogTimer_->setSingleShot(true);catalogTimer_->setInterval(700);
    connect(catalogTimer_,&QTimer::timeout,this,[this]{reloadCatalog();});
    connect(refresh,&QPushButton::clicked,this,[this]{reloadCatalog();});
    connect(branch_,&QLineEdit::textChanged,this,[this]{
        invalidateCatalog();
        if(remote_->isChecked() && !manual_->isChecked())catalogTimer_->start();
    });
    connect(scenarios_,&QComboBox::currentIndexChanged,this,[this]{selectCatalogScenario();});
    connect(remote_,&QCheckBox::toggled,this,[this](bool on){
        manual_->setVisible(on);catalogWidget_->setVisible(on && !manual_->isChecked());
        if(on && !manual_->isChecked())reloadCatalog();
        else {catalogTimer_->stop();invalidateCatalog();}
        updateStartAvailability();
    });
    connect(manual_,&QCheckBox::toggled,this,[this](bool manual){
        catalogWidget_->setVisible(remote_->isChecked() && !manual);
        catalogTimer_->stop();invalidateCatalog();
        scriptUrl_->setReadOnly(!manual);scriptHash_->setReadOnly(!manual);
        if(remote_->isChecked() && !manual)reloadCatalog();
        updateStartAvailability();
    });
    scriptUrl_=new QLineEdit(this);scriptUrl_->setPlaceholderText("https://…/scenario.ps1");
    scriptHash_=new QLineEdit(this);scriptHash_->setPlaceholderText("SHA-256 attendu (64 caractères)");
    scriptUrl_->setReadOnly(true);scriptHash_->setReadOnly(true);
    auto* remoteForm=new QFormLayout;
    remoteForm->addRow("URL du script",scriptUrl_);remoteForm->addRow("Empreinte",scriptHash_);
    layout->addLayout(remoteForm);
    auto* remoteNote=new QLabel("En mode script, les paramètres de campagne ci-dessus sont définis par le script.",this);
    remoteNote->setWordWrap(true); remoteNote->setVisible(false); layout->addWidget(remoteNote);
    connect(remote_,&QCheckBox::toggled,remoteNote,&QWidget::setVisible);
    scriptUrl_->setEnabled(false);scriptHash_->setEnabled(false);
    connect(remote_,&QCheckBox::toggled,scriptUrl_,&QWidget::setEnabled);
    connect(remote_,&QCheckBox::toggled,scriptHash_,&QWidget::setEnabled);
    saveImages_=new QCheckBox("Enregistrer une image par test (PNG local)",this);
    layout->addWidget(saveImages_);
    layout->addWidget(upload_); auto* repoForm=new QFormLayout;repoForm->addRow("Dépôt",repository_);layout->addLayout(repoForm);
    connect(upload_,&QCheckBox::toggled,repository_,&QWidget::setEnabled);
    progress_=new QProgressBar(this);
    progress_->setRange(0,1000); progress_->setValue(0);
    progress_->setFormat("%p %"); layout->addWidget(progress_);
    status_=new QLabel("Prêt. Les campagnes utilisent un processus séparé.",this);
    status_->setWordWrap(true);layout->addWidget(status_);layout->addStretch();
    auto* actions=new QHBoxLayout;start_=new QPushButton("Lancer",this);cancel_=new QPushButton("Annuler",this);
    auto* open=new QPushButton("Ouvrir les résultats",this);
    actions->addWidget(start_);actions->addWidget(cancel_);actions->addWidget(open);layout->addLayout(actions);
    cancel_->setEnabled(false);
    process_=new QProcess(this);process_->setProcessChannelMode(QProcess::SeparateChannels);
    connect(process_,&QProcess::readyReadStandardOutput,this,[this]{drain();});
    connect(process_,&QProcess::readyReadStandardError,this,[this]{drain();});
    timer_=new QTimer(this);timer_->setInterval(500);
    connect(timer_,&QTimer::timeout,this,[this]{poll();});
    connect(start_,&QPushButton::clicked,this,[this]{start();});
    connect(cancel_,&QPushButton::clicked,this,[this]{cancel();});
    connect(open,&QPushButton::clicked,this,[this]{QDesktopServices::openUrl(QUrl::fromLocalFile(runDir_.isEmpty()?output_->text():runDir_));});
    connect(process_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
        if(e==QProcess::FailedToStart) {restoreViewer();timer_->stop();start_->setEnabled(true);cancel_->setEnabled(false);
            progress_->setRange(0,1000); progress_->setValue(0);
            record("Démarrage impossible · "+process_->errorString());
            status_->setText("Démarrage impossible · "+process_->errorString());updateStartAvailability();}
    });
    connect(process_,&QProcess::finished,this,[this](int code,QProcess::ExitStatus exit){
        restoreViewer();timer_->stop();drain(true);poll();start_->setEnabled(true);cancel_->setEnabled(false);
        updateStartAvailability();
        if (progress_->maximum()==0) progress_->setRange(0,1000);
        QFile campaignFile(QDir(runDir_).filePath("campaign-summary.json"));
        QJsonObject campaign;
        if(campaignFile.open(QIODevice::ReadOnly)) campaign=QJsonDocument::fromJson(campaignFile.readAll()).object();
        const bool budgeted=code==0 && exit==QProcess::NormalExit &&
            campaign.value("stop_reason").toString()=="optional_budget";
        if (code==0 && exit==QProcess::NormalExit && !budgeted) progress_->setValue(1000);
        const bool timeLimit=exit==QProcess::NormalExit && (code==4 || code==6) &&
            campaign.value("stop_reason").toString()=="time_limit";
        record(QString("Processus terminé · code %1 · %2").arg(code).arg(exit==QProcess::NormalExit?"normal":"interrompu"));
        status_->setText(budgeted ? "Comparaisons principales terminées · essais complémentaires limités par le temps · "+runDir_
            : timeLimit ? "Limite de temps atteinte · résultats partiels conservés · "+runDir_
            : code==0 && exit==QProcess::NormalExit ? "Campagne terminée · "+runDir_
            : code==2 ? "Campagne annulée · résultats partiels conservés"
            : code==3 ? "Résultats locaux conservés, envoi GitHub en échec · "+runDir_
            : code==4 ? "Certains essais ont échoué · "+runDir_
            : code==5 ? "Délai de rendu dépassé · "+runDir_
            : "Campagne interrompue · "+runDir_);
        if(timeLimit) record("Limite de temps atteinte · résultats partiels conservés");
        if ((code!=0 || exit!=QProcess::NormalExit) && !timeLimit) {
            QString detail;
            QFile timeoutFile(QDir(runDir_).filePath("benchmark.timeout.json"));
            if(timeoutFile.open(QIODevice::ReadOnly)) {
                const auto t=QJsonDocument::fromJson(timeoutFile.readAll()).object();
                detail="Délai dépassé · "+t.value("backend").toString()+" · "+t.value("camera").toString()+
                    " · "+t.value("stage").toString();
            }
            QFile errorFile(QDir(runDir_).filePath("script-error.txt"));
            if (detail.isEmpty() && errorFile.open(QIODevice::ReadOnly)) detail=QString::fromUtf8(errorFile.readAll()).trimmed();
            QFile reportFile(QDir(runDir_).filePath("scenario.report.json"));
            if (detail.isEmpty() && reportFile.open(QIODevice::ReadOnly)) {
                const auto report=QJsonDocument::fromJson(reportFile.readAll()).object();
                detail=report.value("error").toString();
                if(detail.isEmpty() && report.value("status")=="scene_error")detail="Chargement de scène impossible";
                const auto active=report.value("active_step").toObject();
                if(detail.isEmpty() && !active.isEmpty() && report.value("status")=="running")
                    detail=QString("Processus arrêté pendant l’étape %1 · %2 · %3")
                        .arg(active.value("index").toInt()+1)
                        .arg(active.value("op").toString(),active.value("name").toString());
                const auto rows=report.value("results").toArray();
                for (const auto& value:rows) {
                    const auto row=value.toObject();
                    if (row.value("status").toString()=="failed") {
                        detail=row.value("op").toString()+" · "+row.value("error").toString(); break;
                    }
                }
            }
            if (!detail.isEmpty()) {
                record(detail);
                status_->setText("Erreur · "+detail.left(350)+" · voir Débogage et "+runDir_);
            } else if (code==4 && exit==QProcess::NormalExit) {
                status_->setText("Certains essais ont échoué · consulter runs.csv et les journaux · "+runDir_);
            } else if (code!=2) {
                status_->setText("Campagne interrompue · code "+QString::number(code)+" · voir Débogage et laboratory.log · "+runDir_);
            }
        }
        if(closeAfter_) {closeAfter_=false; close();}
    });
}
void BenchmarkWindow::updateStartAvailability() {
    if(!start_ || !process_)return;
    start_->setEnabled(!preparing_ && process_->state()==QProcess::NotRunning &&
        (!remote_->isChecked() || manual_->isChecked() || catalogVerified_));
}
void BenchmarkWindow::invalidateCatalog() {
    ++catalogGeneration_;++selectionGeneration_;
    catalogVerified_=false;catalogCommit_.clear();entries_.clear();
    { QSignalBlocker block(scenarios_);scenarios_->clear(); }
    description_->clear();catalogStatus_->clear();
    if(!manual_->isChecked()) {scriptUrl_->clear();scriptHash_->clear();}
    updateStartAvailability();
}
void BenchmarkWindow::reloadCatalog() {
    catalogTimer_->stop();invalidateCatalog();
    if(!remote_->isChecked() || manual_->isChecked())return;
    const auto branch=branch_->text().trimmed();
    if(!validBenchmarkBranch(branch)) {catalogStatus_->setText("Nom de branche invalide.");return;}
    catalogStatus_->setText("Chargement du catalogue GitHub…");
    const auto generation=catalogGeneration_;
    catalog_->load(branch,[this,generation](QString commit,QVector<BenchmarkCatalogEntry> entries,QString error) {
        if(generation!=catalogGeneration_)return;
        if(!error.isEmpty()) {
            catalogStatus_->setText("Catalogue indisponible pour cette branche. "+error);return;
        }
        catalogCommit_=std::move(commit);entries_=std::move(entries);
        int first=-1;
        {
            QSignalBlocker block(scenarios_);
            auto* model=qobject_cast<QStandardItemModel*>(scenarios_->model());
            for(int i=0;i<entries_.size();++i) {
                const auto& entry=entries_[i];
                scenarios_->addItem(entry.name);
                const bool available=entry.enabled && entry.minimumBuild<=CSE_WARP_ENGINE_BUILD;
                if(!available && model && model->item(i)) {
                    model->item(i)->setEnabled(false);
                    model->item(i)->setToolTip(entry.unavailableReason.isEmpty()
                        ? "Scénario indisponible pour cette version." : entry.unavailableReason);
                }
                if(available && first<0)first=i;
            }
            scenarios_->setCurrentIndex(first);
        }
        if(first<0) {catalogStatus_->setText("Aucun scénario disponible pour cette version.");return;}
        selectCatalogScenario();
    });
}
void BenchmarkWindow::selectCatalogScenario() {
    ++selectionGeneration_;catalogVerified_=false;
    scriptUrl_->clear();scriptHash_->clear();description_->clear();updateStartAvailability();
    const int index=scenarios_->currentIndex();
    if(index<0 || index>=entries_.size() || catalogCommit_.isEmpty())return;
    const auto entry=entries_[index];
    description_->setText(entry.description);
    if(!entry.enabled || entry.minimumBuild>CSE_WARP_ENGINE_BUILD) {
        catalogStatus_->setText(entry.unavailableReason.isEmpty() ? "Scénario indisponible." : entry.unavailableReason);return;
    }
    catalogStatus_->setText("Vérification du script et de son empreinte…");
    const auto generation=catalogGeneration_,selection=selectionGeneration_;
    catalog_->verify(catalogCommit_,entry,[this,generation,selection,entry](QString error) {
        if(generation!=catalogGeneration_ || selection!=selectionGeneration_)return;
        if(!error.isEmpty()) {
            catalogStatus_->setText("Scénario inaccessible ou invalide. "+error);
            auto* model=qobject_cast<QStandardItemModel*>(scenarios_->model());
            if(model && model->item(scenarios_->currentIndex()))model->item(scenarios_->currentIndex())->setEnabled(false);
            return;
        }
        const auto url=benchmarkScriptUrl(catalogCommit_,entry.file);
        scriptUrl_->setText(url.toString());scriptHash_->setText(entry.sha256);
        catalogVerified_=true;
        catalogStatus_->setText("Script vérifié · commit "+catalogCommit_.left(12));
        updateStartAvailability();
    });
}
BenchmarkWindow::~BenchmarkWindow() {
    disconnect(process_,nullptr,this,nullptr);
    stopProcessTree();
}
void BenchmarkWindow::stopProcessTree() {
    if(process_->state()==QProcess::NotRunning)return;
#ifdef Q_OS_WIN
    // A PowerShell scenario can own a separate WARP process. Stop the
    // complete tree before the interactive renderer is allowed to resume.
    const auto pid=process_->processId();
    const auto taskkill=QDir(qEnvironmentVariable("SystemRoot")).filePath("System32/taskkill.exe");
    if(pid>0 && QFile::exists(taskkill))
        QProcess::execute(taskkill,{"/T","/F","/PID",QString::number(pid)});
#endif
    if(process_->state()!=QProcess::NotRunning) {
        process_->kill();process_->waitForFinished(2000);
    }
}
void BenchmarkWindow::restoreViewer() {
    if(!viewerSuspended_)return;
    viewerSuspended_=false;
    if(resumeViewer)resumeViewer();
}
void BenchmarkWindow::launch(const QString& program,const QStringList& args) {
    const QPointer<BenchmarkWindow> guard(this);
    auto begin=[guard,program,args] {
        if(!guard)return;
        auto* window=guard.data();
        window->preparing_=false;
        if(window->abortPreparation_) {
            window->abortPreparation_=false; window->restoreViewer();
            window->start_->setEnabled(true); window->cancel_->setEnabled(false);
            window->progress_->setRange(0,1000); window->progress_->setValue(0);
            window->status_->setText("Campagne annulée avant le démarrage.");
            window->updateStartAvailability();
            if(window->closeAfter_) {window->closeAfter_=false;window->close();}
            return;
        }
        window->process_->start(program,args); window->timer_->start();
    };
    if(prepareRun) {
        preparing_=true; abortPreparation_=false; viewerSuspended_=true;
        status_->setText("Suspension du rendu principal et libération du GPU…");
        prepareRun(std::move(begin));
    } else begin();
}
void BenchmarkWindow::start() {
    if(preparing_ || process_->state()!=QProcess::NotRunning)return;
    if (remote_->isChecked()) {
        if(!manual_->isChecked() && !catalogVerified_) {
            status_->setText("Choisir un scénario GitHub vérifié ou saisir une URL manuellement.");return;
        }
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
        // Scope the policy to this PowerShell process. Group Policy still takes precedence.
        QStringList args{"-NoProfile","-NonInteractive","-ExecutionPolicy","RemoteSigned","-File",wrapper,"-Url",url.toString(),
            "-Sha256",hash,"-Executable",QCoreApplication::applicationFilePath(),
            "-Scene",scene_,"-Output",runDir_,"-CancelFile",cancelFile_};
        resetLog();
        record("Scénario distant · "+url.host()+" · dossier "+runDir_);
        start_->setEnabled(false);cancel_->setEnabled(true);status_->setText("Téléchargement et vérification du script…");
        progress_->setRange(0,0);
        launch(ps,args);return;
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
    args<<"--benchmark-frame-timeout-seconds"<<QString::number(frameTimeout_->value());
    if(saveImages_->isChecked())args<<"--benchmark-save-images";
    if(!imageReference_->text().trimmed().isEmpty())args<<"--benchmark-image-reference"<<imageReference_->text().trimmed();
    if(!baseline_->text().isEmpty())args<<"--benchmark-baseline"<<baseline_->text();
    if(upload_->isChecked())args<<"--benchmark-upload-repo"<<repository_->text().trimmed();
    resetLog();
    record("Campagne locale · "+runDir_);
    start_->setEnabled(false);cancel_->setEnabled(true);status_->setText("Démarrage…");
    progress_->setRange(0,0);
    launch(QCoreApplication::applicationFilePath(),args);
}
void BenchmarkWindow::cancel() {
    if(preparing_) {
        abortPreparation_=true;cancel_->setEnabled(false);
        status_->setText("Annulation en attente de la libération du rendu principal…");return;
    }
    if(process_->state()==QProcess::NotRunning)return;
    QFile file(cancelFile_);if(file.open(QIODevice::WriteOnly))file.write("cancel");
    cancel_->setEnabled(false);status_->setText("Annulation demandée après l’image courante…");
    const auto pid=process_->processId(); const auto cancelPath=cancelFile_;
    QTimer::singleShot(30000,this,[this,pid,cancelPath]{
        if(process_->state()!=QProcess::NotRunning && process_->processId()==pid && QFile::exists(cancelPath))
            stopProcessTree();
    });
}
void BenchmarkWindow::resetLog() {
    stdoutBuffer_.clear(); stderrBuffer_.clear(); reportedSteps_=0; eventOffset_=0;
}
void BenchmarkWindow::record(const QString& line) {
    if (line.trimmed().isEmpty()) return;
    if (log) log(line);
    if (runDir_.isEmpty()) return;
    QFile file(QDir(runDir_).filePath("laboratory.log"));
    if (file.open(QIODevice::WriteOnly|QIODevice::Append)) {
        const auto bytes=(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)+" "+line+"\n").toUtf8();
        file.write(bytes);
    }
}
void BenchmarkWindow::drain(bool flush) {
    stdoutBuffer_+=process_->readAllStandardOutput();
    stderrBuffer_+=process_->readAllStandardError();
    auto consume=[this,flush](QByteArray& buffer,const QString& channel) {
        while (true) {
            const auto end=buffer.indexOf('\n');
            if (end<0 && !flush && buffer.size()<65536) break;
            if (buffer.isEmpty()) break;
            const auto size=end<0 ? buffer.size() : end;
            const auto bytes=buffer.left(size);
            buffer.remove(0,size+(end>=0?1:0));
            const auto line=QString::fromUtf8(bytes).trimmed();
            if (!line.isEmpty()) record(channel+" · "+line);
        }
    };
    consume(stdoutBuffer_,"stdout"); consume(stderrBuffer_,"stderr");
}
void BenchmarkWindow::poll() {
    // Read only complete new lines. A writer may still be appending the last
    // line when the timer fires.
    QFile events(QDir(runDir_).filePath("benchmark.events.jsonl"));
    if(events.open(QIODevice::ReadOnly)) {
        if(events.size()<eventOffset_)eventOffset_=0;
        if(events.seek(eventOffset_))while(!events.atEnd()) {
            const auto line=events.readLine();
            if(!line.endsWith('\n'))break;
            eventOffset_=events.pos();
            const auto e=QJsonDocument::fromJson(line).object();
            if(e.isEmpty())continue;
            const auto kind=e.value("event").toString();
            if(e.contains("index")) {
                QString detail=e.value("reason").toString();
                if(e.contains("phase"))detail=e.value("phase").toString()+" · image "+
                    QString::number(e.value("frame").toInt())+" · "+detail;
                record(QString("Test %1 · %2 · %3 · %4 · %5 %6")
                    .arg(e.value("index").toInt()+1)
                    .arg(e.value("backend").toString(),e.value("camera").toString(),
                         e.value("variant").toString(),kind,detail));
            } else record("Laboratoire · "+kind+" "+e.value("reason").toString());
        }
    }
    QFile report(QDir(runDir_).filePath("scenario.report.json"));
    if (report.open(QIODevice::ReadOnly)) {
        const auto rows=QJsonDocument::fromJson(report.readAll()).object().value("results").toArray();
        if (rows.size()<reportedSteps_) reportedSteps_=0;
        for (;reportedSteps_<rows.size();++reportedSteps_) {
            const auto row=rows.at(reportedSteps_).toObject();
            record(QString("%1 · %2 · %3 ms · %4 %5")
                .arg(row.value("op").toString(),row.value("name").toString())
                .arg(row.value("elapsed_ms").toDouble(),0,'f',2)
                .arg(row.value("status").toString(),row.value("error").toString()));
        }
    }
    QFile f(QDir(runDir_).filePath("benchmark.progress.txt"));
    const bool hasProgress=f.open(QIODevice::ReadOnly);
    const auto progressText=hasProgress ? QString::fromUtf8(f.readAll()) : QString();
    if (progressText.startsWith("ERROR") || progressText.startsWith("CANCELLED")) {
        status_->setText(progressText); return;
    }
    QFile state(QDir(runDir_).filePath("benchmark.state.json"));
    if (state.open(QIODevice::ReadOnly)) {
        const auto obj=QJsonDocument::fromJson(state.readAll()).object();
        if (!obj.isEmpty()) {
            const int total=obj.value("total").toInt();
            const int done=obj.value("completed").toInt();
            const double fraction=obj.value("fraction").toDouble();
            if (total>0) {
                progress_->setRange(0,1000);
                progress_->setValue(qBound(0,int(1000*(done+qBound(0.,fraction,1.))/total),1000));
                progress_->setFormat(QString("%p % · %1 / %2").arg(done).arg(total));
            } else {
                progress_->setRange(0,0);
            }
            status_->setText(obj.value("message").toString());
            return;
        }
    }
    if (hasProgress) status_->setText(progressText);
}
void BenchmarkWindow::closeEvent(QCloseEvent* e) {
    if(preparing_) {closeAfter_=true;cancel();e->ignore();return;}
    if(process_->state()!=QProcess::NotRunning) {closeAfter_=true;cancel();e->ignore();return;}
    QDialog::closeEvent(e);
}
}

