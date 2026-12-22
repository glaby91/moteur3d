#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QFile>
#include <QFileDialog>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMutex>
#include <QLoggingCategory>
#include <QMutexLocker>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSettings>
#include <QTableWidget>
#include <QStringList>
#include <QAbstractItemView>
#include <QTimer>
#include <QVBoxLayout>
#include <QVector>
#include <QtGlobal>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <utility>

namespace cse::runtime_log {

enum class Level : int { Essential=0, Detailed=1, Deep=2 };

struct Entry {
    quint64 id=0;
    QDateTime time;
    QString category;
    Level level=Level::Detailed;
    QString message;
};

inline QMutex& storeMutex() {
    static QMutex mutex;
    return mutex;
}

inline QVector<Entry>& store() {
    static QVector<Entry> entries;
    return entries;
}

inline quint64& sequence() {
    static quint64 value=0;
    return value;
}

inline const char* levelName(Level level) {
    switch(level) {
    case Level::Essential: return "ESSENTIEL";
    case Level::Detailed: return "DÉTAILLÉ";
    case Level::Deep: return "PROFOND";
    }
    return "DÉTAILLÉ";
}

inline std::atomic<int>& captureLimit() {
    static std::atomic<int> value{int(Level::Essential)};
    return value;
}

inline bool enabled(Level level) {
    return int(level)<=captureLimit().load(std::memory_order_relaxed);
}

inline void setCaptureLimit(Level level) {
    captureLimit().store(int(level),std::memory_order_relaxed);
}

inline void write(QString category, Level level, QString message) {
    if(!enabled(level))return;
    QMutexLocker lock(&storeMutex());
    Entry entry;
    entry.id=++sequence();
    entry.time=QDateTime::currentDateTime();
    entry.category=category.isEmpty()?QStringLiteral("Système"):std::move(category);
    entry.level=level;
    entry.message=std::move(message);
    auto& entries=store();
    entries.push_back(std::move(entry));
    constexpr qsizetype maxEntries=10000;
    if(entries.size()>maxEntries)
        entries.remove(0,entries.size()-maxEntries);
}

inline QVector<Entry> snapshot() {
    QMutexLocker lock(&storeMutex());
    return store();
}

inline QVector<Entry> after(quint64 id) {
    QMutexLocker lock(&storeMutex());
    QVector<Entry> result;
    const auto& entries=store();
    for(const auto& entry:entries)
        if(entry.id>id)result.push_back(entry);
    return result;
}

inline quint64 latestId() {
    QMutexLocker lock(&storeMutex());
    return sequence();
}

inline void clear() {
    QMutexLocker lock(&storeMutex());
    store().clear();
}

inline QtMessageHandler& previousHandler() {
    static QtMessageHandler handler=nullptr;
    return handler;
}

inline QString categoryForQt(const QMessageLogContext& context) {
    const QString category=QString::fromLatin1(context.category?context.category:"");
    if(category.startsWith(QStringLiteral("qt.network"),Qt::CaseInsensitive)||
       category.contains(QStringLiteral("network"),Qt::CaseInsensitive))
        return QStringLiteral("Réseau");
    if(category.contains(QStringLiteral("physics"),Qt::CaseInsensitive)||
       category.contains(QStringLiteral("physique"),Qt::CaseInsensitive))
        return QStringLiteral("Physique");
    if(category.contains(QStringLiteral("scene"),Qt::CaseInsensitive))
        return QStringLiteral("Scène");
    if(category.contains(QStringLiteral("render"),Qt::CaseInsensitive)||
       category.contains(QStringLiteral("backend"),Qt::CaseInsensitive)||
       category.contains(QStringLiteral("gpu"),Qt::CaseInsensitive))
        return QStringLiteral("Rendu");
    if(category.isEmpty()||category==QStringLiteral("default"))
        return QStringLiteral("Système");
    return category;
}

inline void qtMessageHandler(QtMsgType type,const QMessageLogContext& context,
                             const QString& message) {
    Level level=Level::Deep;
    if(type==QtInfoMsg)level=Level::Detailed;
    if(type==QtWarningMsg||type==QtCriticalMsg||type==QtFatalMsg)
        level=Level::Essential;
    QString text=message;
    if(level==Level::Deep&&context.file) {
        text+=QStringLiteral(" — %1:%2")
            .arg(QString::fromLatin1(context.file)).arg(context.line);
    }
    write(categoryForQt(context),level,text);
    if(auto handler=previousHandler();handler&&handler!=qtMessageHandler) {
        handler(type,context,message);
    } else if(type==QtCriticalMsg||type==QtFatalMsg) {
        const auto bytes=message.toLocal8Bit();
        std::fprintf(stderr,"%s\n",bytes.constData());
    }
}

inline void installQtMessageCapture() {
    static bool installed=false;
    if(installed)return;
    QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
    setCaptureLimit(Level(qBound(0,settings.value(QStringLiteral("Logs/Verbosity"),0).toInt(),2)));
    previousHandler()=qInstallMessageHandler(qtMessageHandler);
    installed=true;
}

class Window final : public QDialog {
public:
    explicit Window(QWidget* parent=nullptr)
        :QDialog(parent,Qt::Window) {
        setWindowTitle(QStringLiteral("Journal d’exécution WARP"));
        resize(1080,560);
        setAttribute(Qt::WA_DeleteOnClose,false);

        auto* root=new QVBoxLayout(this);
        auto* filters=new QHBoxLayout;
        filters->addWidget(new QLabel(QStringLiteral("Détail"),this));
        levelBox_=new QComboBox(this);
        levelBox_->addItems({QStringLiteral("Essentiel"),
                             QStringLiteral("Détaillé"),
                             QStringLiteral("Profond")});
        levelBox_->setCurrentIndex(0);
        levelBox_->setToolTip(QStringLiteral(
            "Essentiel : erreurs et changements importants. "
            "Détaillé : requêtes et résultats. Profond : diagnostics supplémentaires."));
        filters->addWidget(levelBox_);

        filters->addWidget(new QLabel(QStringLiteral("Catégorie"),this));
        categoryBox_=new QComboBox(this);
        categoryBox_->addItems({QStringLiteral("Toutes"),
            QStringLiteral("Rendu"),QStringLiteral("Backend"),QStringLiteral("Scène"),
            QStringLiteral("Physique"),QStringLiteral("Scripts"),QStringLiteral("Réseau"),
            QStringLiteral("Fonctionnalités"),QStringLiteral("Système")});
        filters->addWidget(categoryBox_);

        filters->addWidget(new QLabel(QStringLiteral("Recherche"),this));
        searchBox_=new QLineEdit(this);
        searchBox_->setPlaceholderText(QStringLiteral("Filtrer le texte…"));
        filters->addWidget(searchBox_,1);
        root->addLayout(filters);

        table_=new QTableWidget(this);
        table_->setColumnCount(4);
        table_->setHorizontalHeaderLabels({QStringLiteral("Heure"),
            QStringLiteral("Détail"),QStringLiteral("Catégorie"),QStringLiteral("Message")});
        table_->setSelectionBehavior(QAbstractItemView::SelectRows);
        table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table_->setAlternatingRowColors(true);
        table_->verticalHeader()->setVisible(false);
        table_->horizontalHeader()->setStretchLastSection(true);
        table_->setColumnWidth(0,155);
        table_->setColumnWidth(1,90);
        table_->setColumnWidth(2,120);
        root->addWidget(table_,1);

        auto* actions=new QHBoxLayout;
        pausedBox_=new QCheckBox(QStringLiteral("Suspendre l’affichage"),this);
        followBox_=new QCheckBox(QStringLiteral("Suivre les nouveaux messages"),this);
        followBox_->setChecked(true);
        recordBox_=new QCheckBox(QStringLiteral("Enregistrement continu"),this);
        visibleOnlyBox_=new QCheckBox(QStringLiteral("Exporter les filtres visibles uniquement"),this);
        auto* saveButton=new QPushButton(QStringLiteral("Enregistrer…"),this);
        auto* clearButton=new QPushButton(QStringLiteral("Effacer"),this);
        actions->addWidget(pausedBox_);
        actions->addWidget(followBox_);
        actions->addWidget(recordBox_);
        actions->addWidget(visibleOnlyBox_);
        actions->addStretch(1);
        actions->addWidget(saveButton);
        actions->addWidget(clearButton);
        root->addLayout(actions);

        connect(levelBox_,qOverload<int>(&QComboBox::currentIndexChanged),
                this,[this](int value){
            QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
            settings.setValue(QStringLiteral("Logs/Verbosity"),value);
            setCaptureLimit(Level(qBound(0,value,2)));
            rebuild();
        });
        connect(categoryBox_,qOverload<int>(&QComboBox::currentIndexChanged),
                this,[this](int value){
            QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
            settings.setValue(QStringLiteral("Logs/Category"),value);
            rebuild();
        });
        connect(searchBox_,&QLineEdit::textChanged,this,[this]{rebuild();});
        connect(pausedBox_,&QCheckBox::toggled,this,[this](bool paused){
            if(!paused)rebuild();
        });
        connect(followBox_,&QCheckBox::toggled,this,[](bool enabled){
            QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
            settings.setValue(QStringLiteral("Logs/Follow"),enabled);
        });
        connect(recordBox_,&QCheckBox::toggled,this,[this](bool enabled){
            setRecording(enabled);
        });
        connect(saveButton,&QPushButton::clicked,this,[this]{saveLogs();});
        connect(clearButton,&QPushButton::clicked,this,[this]{
            clear();
            write(QStringLiteral("Système"),Level::Essential,
                  QStringLiteral("Journal effacé depuis la fenêtre de logs."));
        });

        QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
        levelBox_->setCurrentIndex(qBound(0,settings.value(QStringLiteral("Logs/Verbosity"),0).toInt(),2));
        setCaptureLimit(Level(levelBox_->currentIndex()));
        categoryBox_->setCurrentIndex(qBound(0,settings.value(QStringLiteral("Logs/Category"),0).toInt(),
                                             categoryBox_->count()-1));
        followBox_->setChecked(settings.value(QStringLiteral("Logs/Follow"),true).toBool());
        lastRecordingPath_=settings.value(QStringLiteral("Logs/RecordingPath")).toString();
        timer_.setInterval(200);
        connect(&timer_,&QTimer::timeout,this,[this]{refresh();});
        timer_.start();
        rebuild();
    }

private:
    bool matches(const Entry& entry) const {
        if(int(entry.level)>levelBox_->currentIndex())return false;
        if(categoryBox_->currentIndex()>0&&
           entry.category!=categoryBox_->currentText())return false;
        const QString query=searchBox_->text().trimmed();
        return query.isEmpty()||entry.message.contains(query,Qt::CaseInsensitive)||
               entry.category.contains(query,Qt::CaseInsensitive);
    }

    QString lineFor(const Entry& entry) const {
        QString message=entry.message;
        message.replace(QLatin1Char('\n'),QStringLiteral(" "));
        message.replace(QLatin1Char('\r'),QStringLiteral(" "));
        return entry.time.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))+
               QStringLiteral("\t")+QString::fromUtf8(levelName(entry.level))+
               QStringLiteral("\t")+entry.category+QStringLiteral("\t")+message+
               QLatin1Char('\n');
    }

    void addRow(const Entry& entry) {
        const int row=table_->rowCount();
        table_->insertRow(row);
        const QStringList values{entry.time.toString(QStringLiteral("HH:mm:ss.zzz")),
            QString::fromUtf8(levelName(entry.level)),entry.category,entry.message};
        for(int column=0;column<values.size();++column) {
            auto* item=new QTableWidgetItem(values[column]);
            item->setToolTip(values[column]);
            table_->setItem(row,column,item);
        }
        constexpr int maxVisibleRows=3000;
        if(table_->rowCount()>maxVisibleRows)table_->removeRow(0);
    }

    void rebuild() {
        table_->setRowCount(0);
        if(pausedBox_&&pausedBox_->isChecked())return;
        const auto entries=snapshot();
        const qsizetype first=entries.size()>3000?entries.size()-3000:0;
        for(qsizetype i=first;i<entries.size();++i)
            if(matches(entries[i]))addRow(entries[i]);
        if(followBox_&&followBox_->isChecked())table_->scrollToBottom();
    }

    void refresh() {
        const auto added=after(lastProcessedId_);
        if(added.isEmpty())return;
        for(const auto& entry:added) {
            lastProcessedId_=std::max(lastProcessedId_,entry.id);
            if(recordingFile_.isOpen()) {
                const auto bytes=lineFor(entry).toUtf8();
                recordingFile_.write(bytes);
            }
            if(!pausedBox_->isChecked()&&matches(entry))addRow(entry);
        }
        if(recordingFile_.isOpen())recordingFile_.flush();
        if(followBox_->isChecked()&&!pausedBox_->isChecked())table_->scrollToBottom();
    }

    void clear() {
        cse::runtime_log::clear();
        lastProcessedId_=latestId();
        table_->setRowCount(0);
    }

    void setRecording(bool enabled) {
        if(!enabled) {
            if(recordingFile_.isOpen())recordingFile_.close();
            write(QStringLiteral("Système"),Level::Detailed,
                  QStringLiteral("Enregistrement continu arrêté."));
            return;
        }
        QString path=lastRecordingPath_;
        if(path.isEmpty()) {
            path=QFileDialog::getSaveFileName(this,QStringLiteral("Enregistrer les logs"),
                QStringLiteral("warp-runtime.log"),
                QStringLiteral("Journal texte (*.log *.txt);;Tous les fichiers (*)"));
        }
        if(path.isEmpty()) {
            const QSignalBlocker blocker(recordBox_);
            recordBox_->setChecked(false);
            return;
        }
        recordingFile_.setFileName(path);
        if(!recordingFile_.open(QIODevice::WriteOnly|QIODevice::Append|QIODevice::Text)) {
            const QString error=recordingFile_.errorString();
            const QSignalBlocker blocker(recordBox_);
            recordBox_->setChecked(false);
            write(QStringLiteral("Système"),Level::Essential,
                  QStringLiteral("Impossible d’ouvrir le fichier de logs : %1").arg(error));
            return;
        }
        lastRecordingPath_=path;
        QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
        settings.setValue(QStringLiteral("Logs/RecordingPath"),path);
        write(QStringLiteral("Système"),Level::Essential,
              QStringLiteral("Enregistrement continu démarré : %1").arg(path));
    }

    void saveLogs() {
        const QString path=QFileDialog::getSaveFileName(this,QStringLiteral("Enregistrer les logs"),
            QStringLiteral("warp-runtime.log"),
            QStringLiteral("Journal texte (*.log *.txt);;Tous les fichiers (*)"));
        if(path.isEmpty())return;
        QSaveFile file(path);
        if(!file.open(QIODevice::WriteOnly|QIODevice::Text)) {
            write(QStringLiteral("Système"),Level::Essential,
                  QStringLiteral("Échec d’enregistrement des logs : %1").arg(file.errorString()));
            return;
        }
        const auto entries=snapshot();
        QByteArray output;
        for(const auto& entry:entries)
            if(!visibleOnlyBox_->isChecked()||matches(entry))
                output+=lineFor(entry).toUtf8();
        if(file.write(output)!=output.size()||!file.commit()) {
            write(QStringLiteral("Système"),Level::Essential,
                  QStringLiteral("Échec d’enregistrement des logs : %1").arg(file.errorString()));
            return;
        }
        write(QStringLiteral("Système"),Level::Essential,
              QStringLiteral("Logs enregistrés : %1 (%2 lignes).").arg(path).arg(entries.size()));
    }

    QComboBox* levelBox_=nullptr;
    QComboBox* categoryBox_=nullptr;
    QLineEdit* searchBox_=nullptr;
    QTableWidget* table_=nullptr;
    QCheckBox* pausedBox_=nullptr;
    QCheckBox* followBox_=nullptr;
    QCheckBox* recordBox_=nullptr;
    QCheckBox* visibleOnlyBox_=nullptr;
    QTimer timer_;
    QFile recordingFile_;
    QString lastRecordingPath_;
    quint64 lastProcessedId_=0;
};

} // namespace cse::runtime_log
