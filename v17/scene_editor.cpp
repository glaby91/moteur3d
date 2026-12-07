#include <QAction>
#include <QApplication>
#include <QHash>
#include <QKeySequence>
#include <QLineEdit>
#include <QIcon>
#include <QSet>
#include <QStringList>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLabel>
#include <QMainWindow>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStatusBar>
#include <QTreeWidget>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>
#include <QVector>
#include <algorithm>
#include <array>
#include <utility>
#include <cmath>

namespace {
struct ResourceDocument {
    QString sector;
    QString kind;
    QString relativePath;
    QJsonObject data;
    bool modified = false;
};

struct InstanceLocation {
    int resource = -1;
    int index = -1;
};

bool readObjectFile(const QString& path, QJsonObject& object, QString& error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Impossible de lire %1 : %2").arg(path, file.errorString());
        return false;
    }
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        error = QStringLiteral("JSON invalide dans %1 : %2")
                    .arg(path, parseError.errorString());
        return false;
    }
    object = document.object();
    return true;
}

bool writeObjectFile(const QString& path, const QJsonObject& object, QString& error) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = QStringLiteral("Impossible d'écrire %1 : %2").arg(path, file.errorString());
        return false;
    }
    const QByteArray bytes = QJsonDocument(object).toJson(QJsonDocument::Indented);
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        error = QStringLiteral("Échec de l'enregistrement de %1 : %2")
                    .arg(path, file.errorString());
        return false;
    }
    return true;
}

QJsonArray setVectorComponent(QJsonArray values, int component, double value) {
    while (values.size() < 3) values.append(0.0);
    values[component] = value;
    return values;
}

QWidget* makeVectorEditor(QWidget* parent, std::array<QDoubleSpinBox*, 3>& fields,
                          double minimum, double maximum, double step) {
    auto* row = new QWidget(parent);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    const char* axes[] = {"X", "Y", "Z"};
    for (int axis = 0; axis < 3; ++axis) {
        auto* label = new QLabel(QString::fromLatin1(axes[axis]), row);
        fields[size_t(axis)] = new QDoubleSpinBox(row);
        fields[size_t(axis)]->setRange(minimum, maximum);
        fields[size_t(axis)]->setDecimals(3);
        fields[size_t(axis)]->setSingleStep(step);
        fields[size_t(axis)]->setKeyboardTracking(false);
        fields[size_t(axis)]->setMinimumWidth(96);
        layout->addWidget(label);
        layout->addWidget(fields[size_t(axis)], 1);
    }
    return row;
}

bool copyDirectoryTree(const QString& sourcePath, const QString& destinationPath,
                       QString& error) {
    const QDir source(sourcePath);
    if (!source.exists()) {
        error = QStringLiteral("Le dossier source n'existe plus.");
        return false;
    }
    if (QFileInfo::exists(destinationPath)) {
        error = QStringLiteral("Le dossier de destination existe déjà.");
        return false;
    }
    const QString sourceCanonical = source.canonicalPath();
    const QString destinationAbsolute = QDir::cleanPath(QFileInfo(destinationPath).absoluteFilePath());
    const QString sourcePrefix = sourceCanonical + QDir::separator();
    if (destinationAbsolute == sourceCanonical ||
        destinationAbsolute.startsWith(sourcePrefix, Qt::CaseInsensitive)) {
        error = QStringLiteral("La copie doit être créée en dehors du dossier source.");
        return false;
    }
    if (!QDir().mkpath(destinationPath)) {
        error = QStringLiteral("Impossible de créer le dossier de destination.");
        return false;
    }
    QDirIterator iterator(source.absolutePath(),
                          QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot,
                          QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        const QString sourceEntry = iterator.next();
        const QFileInfo info(sourceEntry);
        if (info.isSymLink()) {
            error = QStringLiteral("La copie de scène refuse un lien symbolique : %1")
                        .arg(source.relativeFilePath(sourceEntry));
            QDir(destinationPath).removeRecursively();
            return false;
        }
        const QString relative = source.relativeFilePath(sourceEntry);
        const QString destinationEntry = QDir(destinationPath).filePath(relative);
        if (info.isDir()) {
            if (!QDir().mkpath(destinationEntry)) {
                error = QStringLiteral("Impossible de créer %1").arg(destinationEntry);
                QDir(destinationPath).removeRecursively();
                return false;
            }
        } else {
            const QString parent = QFileInfo(destinationEntry).absolutePath();
            if (!QDir().mkpath(parent) || !QFile::copy(sourceEntry, destinationEntry)) {
                error = QStringLiteral("Impossible de copier %1").arg(relative);
                QDir(destinationPath).removeRecursively();
                return false;
            }
        }
    }
    return true;
}

class SceneEditorWindow final : public QMainWindow {
public:
    explicit SceneEditorWindow() {
        setWindowTitle(QStringLiteral("CSE WARP — Éditeur de scène"));
        resize(1280, 820);
        setMinimumSize(980, 650);
        buildInterface();
        connect(engineProcess_, &QProcess::readyReadStandardOutput, this, [this] {
            appendEngineOutput(engineProcess_->readAllStandardOutput());
        });
        connect(engineProcess_, &QProcess::readyReadStandardError, this, [this] {
            appendEngineOutput(engineProcess_->readAllStandardError());
        });
        connect(engineProcess_,
                QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, [this](int code, QProcess::ExitStatus) {
            engineState_->setText(QStringLiteral("Moteur arrêté (code %1)").arg(code));
            previewAction_->setText(QStringLiteral("Afficher dans WARP"));
        });
        connect(engineProcess_, &QProcess::errorOccurred, this,
                [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                engineState_->setText(QStringLiteral("Démarrage du moteur impossible"));
                appendEngineOutput(engineProcess_->errorString().toUtf8());
            }
        });
        updateWindowTitle();
        const QStringList args = QCoreApplication::arguments();
        if (args.size() > 1) {
            loadScene(args[1]);
        } else {
            const QString bundledScene = QDir(QCoreApplication::applicationDirPath())
                .filePath(QStringLiteral("benchmark-civic/scene.json"));
            if (QFileInfo(bundledScene).isFile()) loadScene(bundledScene);
        }
    }

    ~SceneEditorWindow() override {
        stopEngine();
    }

protected:
    void closeEvent(QCloseEvent* event) override {
        if (!confirmDiscardOrSave()) {
            event->ignore();
            return;
        }
        stopEngine();
        event->accept();
    }

private:
    QTreeWidget* tree_ = nullptr;
    QLabel* sceneLabel_ = nullptr;
    QLabel* objectLabel_ = nullptr;
    QLabel* engineState_ = nullptr;
    QPlainTextEdit* engineLog_ = nullptr;
    std::array<QDoubleSpinBox*, 3> positionFields_{};
    std::array<QDoubleSpinBox*, 3> sizeFields_{};
    QDoubleSpinBox* rotationField_ = nullptr;
    QAction* previewAction_ = nullptr;
    QProcess* engineProcess_ = nullptr;

    QString manifestPath_;
    QString sceneRoot_;
    QString rootCanonical_;
    QString enginePath_;
    QJsonObject manifest_;
    QVector<ResourceDocument> resources_;
    QHash<QString, InstanceLocation> locations_;
    bool loadingControls_ = false;

    void buildInterface() {
        auto* openAction = new QAction(QStringLiteral("Ouvrir"), this);
        auto* saveAction = new QAction(QStringLiteral("Enregistrer"), this);
        auto* saveCopyAction = new QAction(QStringLiteral("Enregistrer une copie…"), this);
        auto* duplicateAction = new QAction(QStringLiteral("Dupliquer l'objet"), this);
        auto* removeAction = new QAction(QStringLiteral("Supprimer l'objet"), this);
        previewAction_ = new QAction(QStringLiteral("Afficher dans WARP"), this);
        auto* engineAction = new QAction(QStringLiteral("Choisir moteur…"), this);
        openAction->setShortcut(QKeySequence::Open);
        saveAction->setShortcut(QKeySequence::Save);
        addAction(openAction);
        addAction(saveAction);

        auto* toolbar = addToolBar(QStringLiteral("Scène"));
        toolbar->setMovable(false);
        toolbar->addAction(openAction);
        toolbar->addAction(saveAction);
        toolbar->addAction(saveCopyAction);
        toolbar->addSeparator();
        toolbar->addAction(duplicateAction);
        toolbar->addAction(removeAction);
        toolbar->addSeparator();
        toolbar->addAction(previewAction_);
        toolbar->addAction(engineAction);

        connect(openAction, &QAction::triggered, this, [this] { chooseScene(); });
        connect(saveAction, &QAction::triggered, this, [this] { saveScene(); });
        connect(saveCopyAction, &QAction::triggered, this, [this] { saveSceneCopy(); });
        connect(duplicateAction, &QAction::triggered, this, [this] { duplicateSelected(); });
        connect(removeAction, &QAction::triggered, this, [this] { removeSelected(); });
        connect(previewAction_, &QAction::triggered, this, [this] { launchPreview(); });
        connect(engineAction, &QAction::triggered, this, [this] { chooseEngine(); });

        auto* splitter = new QSplitter(Qt::Horizontal, this);
        tree_ = new QTreeWidget(splitter);
        tree_->setHeaderLabels({QStringLiteral("Secteurs et objets")});
        tree_->setMinimumWidth(290);
        tree_->setUniformRowHeights(true);

        auto* inspector = new QWidget(splitter);
        auto* inspectorLayout = new QVBoxLayout(inspector);
        inspectorLayout->setContentsMargins(14, 14, 14, 14);

        sceneLabel_ = new QLabel(QStringLiteral("Aucune scène ouverte"), inspector);
        sceneLabel_->setObjectName(QStringLiteral("sceneHeading"));
        sceneLabel_->setWordWrap(true);
        inspectorLayout->addWidget(sceneLabel_);

        auto* transformBox = new QGroupBox(QStringLiteral("Objet sélectionné"), inspector);
        auto* form = new QFormLayout(transformBox);
        objectLabel_ = new QLabel(QStringLiteral("—"), transformBox);
        objectLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        form->addRow(QStringLiteral("Objet"), objectLabel_);
        form->addRow(QStringLiteral("Position (m)"),
                      makeVectorEditor(transformBox, positionFields_, -1000000.0, 1000000.0, 0.1));
        form->addRow(QStringLiteral("Dimensions (m)"),
                      makeVectorEditor(transformBox, sizeFields_, 0.001, 1000000.0, 0.1));
        rotationField_ = new QDoubleSpinBox(transformBox);
        rotationField_->setRange(-360000.0, 360000.0);
        rotationField_->setDecimals(2);
        rotationField_->setSingleStep(5.0);
        rotationField_->setSuffix(QStringLiteral("°"));
        rotationField_->setKeyboardTracking(false);
        form->addRow(QStringLiteral("Rotation Y"), rotationField_);
        inspectorLayout->addWidget(transformBox);

        auto* help = new QLabel(
            QStringLiteral("Modifiez les transformations ici. Le rendu s'affiche dans la fenêtre "
                           "du moteur V17 ; après une modification, relancez l'aperçu pour "
                           "recharger la scène."),
            inspector);
        help->setWordWrap(true);
        help->setObjectName(QStringLiteral("hint"));
        inspectorLayout->addWidget(help);
        inspectorLayout->addStretch(1);

        engineState_ = new QLabel(QStringLiteral("Moteur non lancé"), inspector);
        inspectorLayout->addWidget(engineState_);
        engineLog_ = new QPlainTextEdit(inspector);
        engineLog_->setReadOnly(true);
        engineLog_->setMaximumBlockCount(400);
        engineLog_->setPlaceholderText(QStringLiteral("Sortie du moteur V17"));
        engineLog_->setMinimumHeight(110);
        inspectorLayout->addWidget(engineLog_);

        splitter->addWidget(tree_);
        splitter->addWidget(inspector);
        splitter->setStretchFactor(0, 1);
        splitter->setStretchFactor(1, 2);
        setCentralWidget(splitter);

        connect(tree_, &QTreeWidget::currentItemChanged, this,
                [this](QTreeWidgetItem* current, QTreeWidgetItem*) {
            displaySelection(current);
        });
        for (auto* field : positionFields_)
            connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged),
                    this, [this] { updateSelectedTransform(); });
        for (auto* field : sizeFields_)
            connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged),
                    this, [this] { updateSelectedTransform(); });
        connect(rotationField_, qOverload<double>(&QDoubleSpinBox::valueChanged),
                this, [this] { updateSelectedTransform(); });

        setStyleSheet(QStringLiteral(
            "QMainWindow { background: #111820; color: #e8edf2; }"
            "QToolBar { background: #1b2631; border: 0; spacing: 6px; padding: 5px; }"
            "QToolButton { color: #e8edf2; padding: 7px 10px; border-radius: 4px; }"
            "QToolButton:hover { background: #2e4355; }"
            "QTreeWidget, QPlainTextEdit { background: #0c1218; color: #dce5ed; "
            "border: 1px solid #2c3944; border-radius: 4px; }"
            "QGroupBox { border: 1px solid #394957; border-radius: 5px; margin-top: 10px; "
            "padding: 10px; font-weight: bold; }"
            "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 5px; }"
            "QDoubleSpinBox { background: #0b1117; color: #f0f4f8; padding: 5px; "
            "border: 1px solid #384b5a; border-radius: 3px; }"
            "QLabel#sceneHeading { color: #91ddff; font-size: 15pt; font-weight: bold; }"
            "QLabel#hint { color: #a9bac8; }"
            "QStatusBar { background: #1b2631; color: #cbd6df; }"));
        engineProcess_ = new QProcess(this);
        statusBar()->showMessage(QStringLiteral("Ouvrez un manifeste scene.json V16/V17."));
    }

    void chooseScene() {
        if (!confirmDiscardOrSave()) return;
        const QString path = QFileDialog::getOpenFileName(
            this, QStringLiteral("Ouvrir une scène"), sceneRoot_,
            QStringLiteral("Manifeste de scène (scene.json);;Fichiers JSON (*.json)"));
        if (!path.isEmpty()) loadScene(path);
    }

    bool confirmDiscardOrSave() {
        if (!hasUnsavedChanges()) return true;
        QMessageBox box(QMessageBox::Warning, QStringLiteral("Modifications non enregistrées"),
                        QStringLiteral("La scène contient des modifications non enregistrées."),
                        QMessageBox::NoButton, this);
        auto* saveButton = box.addButton(QStringLiteral("Enregistrer"), QMessageBox::AcceptRole);
        auto* discardButton = box.addButton(QStringLiteral("Ignorer"), QMessageBox::DestructiveRole);
        auto* cancelButton = box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(saveButton);
        box.exec();
        if (box.clickedButton() == saveButton) return saveScene();
        if (box.clickedButton() == discardButton) return true;
        Q_UNUSED(cancelButton);
        return false;
    }

    bool hasUnsavedChanges() const {
        for (const auto& resource : resources_)
            if (resource.modified) return true;
        return false;
    }

    QString checkedResourcePath(const QString& relativePath, QString& error) const {
        const QString clean = QDir::cleanPath(relativePath);
        if (QDir::isAbsolutePath(relativePath) || clean == QStringLiteral("..") ||
            clean.startsWith(QStringLiteral("../")) || clean.startsWith(QStringLiteral("..\\"))) {
            error = QStringLiteral("Référence de ressource invalide : %1").arg(relativePath);
            return {};
        }
        const QString absolute = QDir(sceneRoot_).absoluteFilePath(clean);
        const QString canonical = QFileInfo(absolute).canonicalFilePath();
        if (canonical.isEmpty()) {
            error = QStringLiteral("Ressource introuvable : %1").arg(relativePath);
            return {};
        }
        const QString relative = QDir(rootCanonical_).relativeFilePath(canonical);
        if (relative == QStringLiteral("..") || relative.startsWith(QStringLiteral("../")) ||
            relative.startsWith(QStringLiteral("..\\"))) {
            error = QStringLiteral("La ressource sort du dossier de scène : %1").arg(relativePath);
            return {};
        }
        return canonical;
    }

    void loadScene(const QString& path) {
        QJsonObject nextManifest;
        QString error;
        const QString absoluteManifest = QFileInfo(path).canonicalFilePath();
        if (absoluteManifest.isEmpty()) error = QStringLiteral("Le fichier de scène est introuvable.");
        if (absoluteManifest.isEmpty() || !readObjectFile(absoluteManifest, nextManifest, error)) {
            QMessageBox::critical(this, QStringLiteral("Ouverture de scène"), error);
            return;
        }
        if (nextManifest.value(QStringLiteral("format")).toString() !=
                QStringLiteral("m3d-scene-v16") ||
            !nextManifest.value(QStringLiteral("sectors")).isArray()) {
            QMessageBox::warning(this, QStringLiteral("Format incompatible"),
                QStringLiteral("Ce fichier n'est pas un manifeste de scène V16/V17 "
                               "(m3d-scene-v16 avec sectors)."));
            return;
        }

        const QString nextRoot = QFileInfo(absoluteManifest).absolutePath();
        const QString nextCanonical = QFileInfo(nextRoot).canonicalFilePath();
        QVector<ResourceDocument> nextResources;
        QHash<QString, InstanceLocation> nextLocations;
        const auto resolveResource = [&nextRoot, &nextCanonical](const QString& reference,
                                                                 QString& message) {
            const QString clean = QDir::cleanPath(reference);
            if (QDir::isAbsolutePath(reference) || clean == QStringLiteral("..") ||
                clean.startsWith(QStringLiteral("../")) ||
                clean.startsWith(QStringLiteral("..\\"))) {
                message = QStringLiteral("Référence de ressource invalide : %1").arg(reference);
                return QString{};
            }
            const QString absolute = QDir(nextRoot).absoluteFilePath(clean);
            const QString canonical = QFileInfo(absolute).canonicalFilePath();
            if (canonical.isEmpty()) {
                message = QStringLiteral("Ressource introuvable : %1").arg(reference);
                return QString{};
            }
            const QString relative = QDir(nextCanonical).relativeFilePath(canonical);
            if (relative == QStringLiteral("..") || relative.startsWith(QStringLiteral("../")) ||
                relative.startsWith(QStringLiteral("..\\"))) {
                message = QStringLiteral("La ressource sort du dossier de scène : %1").arg(reference);
                return QString{};
            }
            return canonical;
        };

        const QJsonArray sectors = nextManifest.value(QStringLiteral("sectors")).toArray();
        for (const auto& sectorValue : sectors) {
            const QJsonObject sector = sectorValue.toObject();
            const QString sectorId = sector.value(QStringLiteral("id")).toString();
            if (sectorId.isEmpty()) {
                error = QStringLiteral("Un secteur ne possède pas d'identifiant.");
                break;
            }
            for (const QString& kind : {QStringLiteral("instances"), QStringLiteral("lighting")}) {
                const QJsonValue references = sector.value(kind);
                if (references.isUndefined()) continue;
                if (!references.isArray()) {
                    error = QStringLiteral("%1.%2 doit être une liste de fichiers.")
                                .arg(sectorId, kind);
                    break;
                }
                for (const auto& referenceValue : references.toArray()) {
                    const QString relativePath = referenceValue.toString();
                    if (relativePath.isEmpty()) {
                        error = QStringLiteral("Référence de ressource vide dans %1.").arg(sectorId);
                        break;
                    }
                    const QString resourcePath = resolveResource(relativePath, error);
                    if (resourcePath.isEmpty()) break;
                    ResourceDocument resource;
                    resource.sector = sectorId;
                    resource.kind = kind;
                    resource.relativePath = relativePath;
                    if (!readObjectFile(resourcePath, resource.data, error)) break;
                    const QString arrayName = kind == QStringLiteral("instances")
                        ? QStringLiteral("instances") : QStringLiteral("lights");
                    if (!resource.data.value(arrayName).isArray()) {
                        error = QStringLiteral("%1 doit contenir un tableau « %2 ».")
                                    .arg(relativePath, arrayName);
                        break;
                    }
                    nextResources.append(resource);
                }
                if (!error.isEmpty()) break;
            }
            if (!error.isEmpty()) break;
        }

        if (error.isEmpty()) {
            QSet<QString> ids;
            for (int resourceIndex = 0; resourceIndex < nextResources.size(); ++resourceIndex) {
                const auto& resource = nextResources[resourceIndex];
                if (resource.kind != QStringLiteral("instances")) continue;
                const QJsonArray instances = resource.data.value(QStringLiteral("instances")).toArray();
                for (int itemIndex = 0; itemIndex < instances.size(); ++itemIndex) {
                    const QString id = instances[itemIndex].toObject()
                                           .value(QStringLiteral("id")).toString();
                    if (id.isEmpty() || ids.contains(id)) {
                        error = QStringLiteral("Identifiant d'objet vide ou dupliqué : %1").arg(id);
                        break;
                    }
                    ids.insert(id);
                    nextLocations.insert(id, {resourceIndex, itemIndex});
                }
                if (!error.isEmpty()) break;
            }
        }
        if (!error.isEmpty()) {
            QMessageBox::critical(this, QStringLiteral("Scène illisible"), error);
            return;
        }

        stopEngine();
        sceneRoot_ = nextRoot;
        rootCanonical_ = nextCanonical;
        manifestPath_ = absoluteManifest;
        manifest_ = nextManifest;
        resources_ = std::move(nextResources);
        locations_ = std::move(nextLocations);
        rebuildTree();
        sceneLabel_->setText(QStringLiteral("%1\n%2")
            .arg(manifest_.value(QStringLiteral("name")).toString(QFileInfo(sceneRoot_).fileName()),
                 manifestPath_));
        statusBar()->showMessage(QStringLiteral("Scène chargée — %1 objets")
                                     .arg(locations_.size()), 8000);
        updateWindowTitle();
    }

    void rebuildTree(const QString& selectId = {}) {
        tree_->blockSignals(true);
        tree_->clear();
        QHash<QString, QTreeWidgetItem*> sectors;
        QTreeWidgetItem* wanted = nullptr;
        for (int resourceIndex = 0; resourceIndex < resources_.size(); ++resourceIndex) {
            const auto& resource = resources_[resourceIndex];
            if (resource.kind != QStringLiteral("instances")) continue;
            auto* sectorItem = sectors.value(resource.sector, nullptr);
            if (!sectorItem) {
                sectorItem = new QTreeWidgetItem(tree_, {resource.sector});
                sectorItem->setExpanded(true);
                sectors.insert(resource.sector, sectorItem);
            }
            const QJsonArray instances = resource.data.value(QStringLiteral("instances")).toArray();
            for (int itemIndex = 0; itemIndex < instances.size(); ++itemIndex) {
                const QJsonObject object = instances[itemIndex].toObject();
                const QString id = object.value(QStringLiteral("id")).toString();
                QString label = id;
                const QString geometry = object.value(QStringLiteral("geometry")).toString();
                if (!geometry.isEmpty()) label += QStringLiteral("  ·  ") + geometry;
                if (resource.modified) label.prepend(QStringLiteral("● "));
                auto* item = new QTreeWidgetItem(sectorItem, {label});
                item->setData(0, Qt::UserRole, resourceIndex);
                item->setData(0, Qt::UserRole + 1, itemIndex);
                item->setData(0, Qt::UserRole + 2, id);
                if (id == selectId) wanted = item;
            }
        }
        tree_->blockSignals(false);
        if (wanted) tree_->setCurrentItem(wanted);
        else if (tree_->topLevelItemCount() > 0 &&
                 tree_->topLevelItem(0)->childCount() > 0)
            tree_->setCurrentItem(tree_->topLevelItem(0)->child(0));
        else
            displaySelection(nullptr);
    }

    QJsonObject selectedObject() const {
        auto* item = tree_->currentItem();
        if (!item || !item->parent()) return {};
        const int resource = item->data(0, Qt::UserRole).toInt();
        const int index = item->data(0, Qt::UserRole + 1).toInt();
        if (resource < 0 || resource >= resources_.size()) return {};
        const auto array = resources_[resource].data.value(QStringLiteral("instances")).toArray();
        if (index < 0 || index >= array.size()) return {};
        return array[index].toObject();
    }

    void displaySelection(QTreeWidgetItem* item) {
        loadingControls_ = true;
        const bool valid = item && item->parent();
        for (auto* field : positionFields_) field->setEnabled(valid);
        for (auto* field : sizeFields_) field->setEnabled(valid);
        rotationField_->setEnabled(valid);
        if (!valid) {
            objectLabel_->setText(QStringLiteral("—"));
            loadingControls_ = false;
            return;
        }
        const int resourceIndex = item->data(0, Qt::UserRole).toInt();
        const int itemIndex = item->data(0, Qt::UserRole + 1).toInt();
        const auto object = selectedObject();
        objectLabel_->setText(QStringLiteral("%1\nGéométrie : %2\nMatériau : %3")
            .arg(object.value(QStringLiteral("id")).toString(),
                 object.value(QStringLiteral("geometry")).toString(),
                 object.value(QStringLiteral("material")).toString()));
        const auto vector = [](const QJsonValue& value, int axis, double fallback) {
            const QJsonArray values = value.toArray();
            return axis < values.size() && values[axis].isDouble()
                ? values[axis].toDouble() : fallback;
        };
        for (int axis = 0; axis < 3; ++axis) {
            const double p = vector(object.value(QStringLiteral("position")), axis, 0.0);
            const double s = vector(object.value(QStringLiteral("size")), axis, 1.0);
            const QSignalBlocker blockPosition(positionFields_[size_t(axis)]);
            const QSignalBlocker blockSize(sizeFields_[size_t(axis)]);
            positionFields_[size_t(axis)]->setValue(p);
            sizeFields_[size_t(axis)]->setValue(std::max(0.001, s));
        }
        {
            const QSignalBlocker blocker(rotationField_);
            rotationField_->setValue(object.value(QStringLiteral("rotationY")).toDouble(0.0));
        }
        Q_UNUSED(resourceIndex);
        Q_UNUSED(itemIndex);
        loadingControls_ = false;
    }

    void updateSelectedTransform() {
        if (loadingControls_) return;
        auto* item = tree_->currentItem();
        if (!item || !item->parent()) return;
        const int resourceIndex = item->data(0, Qt::UserRole).toInt();
        const int itemIndex = item->data(0, Qt::UserRole + 1).toInt();
        if (resourceIndex < 0 || resourceIndex >= resources_.size()) return;

        auto& resource = resources_[resourceIndex];
        QJsonArray instances = resource.data.value(QStringLiteral("instances")).toArray();
        if (itemIndex < 0 || itemIndex >= instances.size()) return;
        QJsonObject object = instances[itemIndex].toObject();
        QJsonArray position = object.value(QStringLiteral("position")).toArray();
        QJsonArray size = object.value(QStringLiteral("size")).toArray();
        for (int axis = 0; axis < 3; ++axis) {
            position = setVectorComponent(position, axis, positionFields_[size_t(axis)]->value());
            size = setVectorComponent(size, axis, sizeFields_[size_t(axis)]->value());
        }
        object.insert(QStringLiteral("position"), position);
        object.insert(QStringLiteral("size"), size);
        object.insert(QStringLiteral("rotationY"), rotationField_->value());
        instances[itemIndex] = object;
        resource.data.insert(QStringLiteral("instances"), instances);
        resource.modified = true;
        item->setText(0, QStringLiteral("● %1  ·  %2")
            .arg(object.value(QStringLiteral("id")).toString(),
                 object.value(QStringLiteral("geometry")).toString()));
        updateWindowTitle();
        previewAction_->setText(QStringLiteral("Recharger dans WARP"));
        statusBar()->showMessage(QStringLiteral("Modifications en attente d'enregistrement."), 5000);
    }

    bool saveScene() {
        if (manifestPath_.isEmpty()) {
            statusBar()->showMessage(QStringLiteral("Ouvrez une scène avant de l'enregistrer."), 5000);
            return false;
        }
        const QString selectedId = tree_->currentItem()
            ? tree_->currentItem()->data(0, Qt::UserRole + 2).toString() : QString{};
        for (auto& resource : resources_) {
            if (!resource.modified) continue;
            QString error;
            const QString path = checkedResourcePath(resource.relativePath, error);
            if (path.isEmpty() || !writeObjectFile(path, resource.data, error)) {
                QMessageBox::critical(this, QStringLiteral("Enregistrement impossible"), error);
                rebuildTree(selectedId);
                updateWindowTitle();
                return false;
            }
            resource.modified = false;
        }
        rebuildTree(selectedId);
        updateWindowTitle();
        previewAction_->setText(QStringLiteral("Afficher dans WARP"));
        statusBar()->showMessage(QStringLiteral("Scène enregistrée dans %1").arg(sceneRoot_), 6000);
        return true;
    }

    void saveSceneCopy() {
        if (manifestPath_.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("Copie de scène"),
                                     QStringLiteral("Ouvrez d'abord une scène."));
            return;
        }
        const QString parent = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Choisir le dossier de destination"),
            QFileInfo(sceneRoot_).absolutePath());
        if (parent.isEmpty()) return;
        bool accepted = false;
        const QString defaultName = QFileInfo(sceneRoot_).fileName() + QStringLiteral("-edition");
        const QString folderName = QInputDialog::getText(
            this, QStringLiteral("Nom de la copie"), QStringLiteral("Nouveau dossier de scène"),
            QLineEdit::Normal, defaultName, &accepted).trimmed();
        if (!accepted || folderName.isEmpty()) return;
        if (QFileInfo(folderName).fileName() != folderName ||
            folderName == QStringLiteral(".") || folderName == QStringLiteral("..")) {
            QMessageBox::warning(this, QStringLiteral("Nom invalide"),
                                 QStringLiteral("Choisissez un nom de dossier simple."));
            return;
        }
        const QString destination = QDir(parent).filePath(folderName);
        QString copyError;
        if (!copyDirectoryTree(sceneRoot_, destination, copyError)) {
            QMessageBox::critical(this, QStringLiteral("Copie impossible"), copyError);
            return;
        }
        const QString targetManifest = QDir(destination).filePath(QFileInfo(manifestPath_).fileName());
        sceneRoot_ = destination;
        rootCanonical_ = QFileInfo(destination).canonicalFilePath();
        manifestPath_ = targetManifest;
        if (!saveScene()) return;
        sceneLabel_->setText(QStringLiteral("%1\n%2")
            .arg(manifest_.value(QStringLiteral("name")).toString(folderName), manifestPath_));
        updateWindowTitle();
        statusBar()->showMessage(QStringLiteral("Copie de travail créée : %1").arg(destination), 8000);
    }

    void duplicateSelected() {
        auto* item = tree_->currentItem();
        if (!item || !item->parent()) {
            statusBar()->showMessage(QStringLiteral("Sélectionnez un objet à dupliquer."), 4000);
            return;
        }
        const int resourceIndex = item->data(0, Qt::UserRole).toInt();
        const int itemIndex = item->data(0, Qt::UserRole + 1).toInt();
        if (resourceIndex < 0 || resourceIndex >= resources_.size()) return;
        auto& resource = resources_[resourceIndex];
        QJsonArray instances = resource.data.value(QStringLiteral("instances")).toArray();
        if (itemIndex < 0 || itemIndex >= instances.size()) return;
        QJsonObject copy = instances[itemIndex].toObject();
        const QString originalId = copy.value(QStringLiteral("id")).toString();
        QString newId = originalId + QStringLiteral("_copy");
        int suffix = 2;
        while (locations_.contains(newId)) newId = originalId + QStringLiteral("_copy%1").arg(suffix++);
        copy.insert(QStringLiteral("id"), newId);
        QJsonArray position = copy.value(QStringLiteral("position")).toArray();
        position = setVectorComponent(position, 0,
            (position.size() > 0 ? position[0].toDouble() : 0.0) + 1.0);
        copy.insert(QStringLiteral("position"), position);
        instances.append(copy);
        resource.data.insert(QStringLiteral("instances"), instances);
        resource.modified = true;
        locations_.insert(newId, {resourceIndex, int(instances.size() - 1)});
        rebuildTree(newId);
        updateWindowTitle();
        previewAction_->setText(QStringLiteral("Recharger dans WARP"));
        statusBar()->showMessage(QStringLiteral("Objet dupliqué : %1").arg(newId), 5000);
    }

    void removeSelected() {
        auto* item = tree_->currentItem();
        if (!item || !item->parent()) return;
        const QString id = item->data(0, Qt::UserRole + 2).toString();
        if (locations_.size() <= 1) {
            QMessageBox::information(this, QStringLiteral("Dernier objet"),
                QStringLiteral("La scène doit conserver au moins une instance."));
            return;
        }
        if (QMessageBox::question(this, QStringLiteral("Supprimer l'objet"),
                QStringLiteral("Supprimer « %1 » de la scène ? Les lumières attachées seront "
                               "supprimées et les liens parentaux seront nettoyés.").arg(id),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;

        const auto location = locations_.value(id);
        if (location.resource < 0 || location.resource >= resources_.size()) return;
        auto& resource = resources_[location.resource];
        QJsonArray instances = resource.data.value(QStringLiteral("instances")).toArray();
        if (location.index < 0 || location.index >= instances.size()) return;
        instances.removeAt(location.index);
        resource.data.insert(QStringLiteral("instances"), instances);
        resource.modified = true;

        for (auto& other : resources_) {
            if (other.kind == QStringLiteral("instances")) {
                QJsonArray array = other.data.value(QStringLiteral("instances")).toArray();
                bool changed = false;
                for (int i = 0; i < array.size(); ++i) {
                    QJsonObject object = array[i].toObject();
                    if (object.value(QStringLiteral("parent")).toString() == id) {
                        object.remove(QStringLiteral("parent"));
                        array[i] = object;
                        changed = true;
                    }
                }
                if (changed) {
                    other.data.insert(QStringLiteral("instances"), array);
                    other.modified = true;
                }
            } else if (other.kind == QStringLiteral("lighting")) {
                QJsonArray lights = other.data.value(QStringLiteral("lights")).toArray();
                QJsonArray kept;
                bool changed = false;
                for (const auto& lightValue : lights) {
                    const QJsonObject light = lightValue.toObject();
                    if (light.value(QStringLiteral("owner")).toString() == id) {
                        changed = true;
                        continue;
                    }
                    kept.append(lightValue);
                }
                if (changed) {
                    other.data.insert(QStringLiteral("lights"), kept);
                    other.modified = true;
                }
            }
        }
        locations_.remove(id);
        rebuildLocations();
        rebuildTree();
        updateWindowTitle();
        previewAction_->setText(QStringLiteral("Recharger dans WARP"));
        statusBar()->showMessage(QStringLiteral("Objet supprimé : %1").arg(id), 5000);
    }

    void rebuildLocations() {
        locations_.clear();
        for (int resourceIndex = 0; resourceIndex < resources_.size(); ++resourceIndex) {
            const auto& resource = resources_[resourceIndex];
            if (resource.kind != QStringLiteral("instances")) continue;
            const auto instances = resource.data.value(QStringLiteral("instances")).toArray();
            for (int itemIndex = 0; itemIndex < instances.size(); ++itemIndex)
                locations_.insert(instances[itemIndex].toObject()
                                      .value(QStringLiteral("id")).toString(),
                                  {resourceIndex, itemIndex});
        }
    }

    void chooseEngine() {
#ifdef Q_OS_WIN
        const QString filter = QStringLiteral("Exécutable WARP (moteur3d_v17.exe);;Tous les fichiers (*)");
#else
        const QString filter = QStringLiteral("Exécutable WARP (moteur3d_v17);;Tous les fichiers (*)");
#endif
        const QString chosen = QFileDialog::getOpenFileName(
            this, QStringLiteral("Choisir le moteur V17"),
            enginePath_.isEmpty() ? QCoreApplication::applicationDirPath() : enginePath_, filter);
        if (chosen.isEmpty()) return;
        enginePath_ = chosen;
        QSettings settings;
        settings.setValue(QStringLiteral("engineExecutable"), enginePath_);
        statusBar()->showMessage(QStringLiteral("Moteur défini : %1").arg(enginePath_), 6000);
    }

    QString resolveEnginePath() {
        if (!enginePath_.isEmpty() && QFileInfo(enginePath_).isExecutable()) return enginePath_;
        QSettings settings;
        const QString configured = settings.value(QStringLiteral("engineExecutable")).toString();
        if (!configured.isEmpty() && QFileInfo(configured).isExecutable()) {
            enginePath_ = configured;
            return enginePath_;
        }
        const QString directory = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
        const QStringList candidates{
            QDir(directory).filePath(QStringLiteral("moteur3d_v17.exe")),
            QDir(directory).filePath(QStringLiteral("CSE_WARP_V17.exe"))
        };
#else
        const QStringList candidates{
            QDir(directory).filePath(QStringLiteral("moteur3d_v17")),
            QDir(directory).filePath(QStringLiteral("CSE_WARP_V17"))
        };
#endif
        for (const auto& candidate : candidates) {
            if (QFileInfo(candidate).isExecutable()) {
                enginePath_ = candidate;
                return candidate;
            }
        }
        return {};
    }

    void launchPreview() {
        if (manifestPath_.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("Aucune scène"),
                                     QStringLiteral("Ouvrez une scène avant de lancer l'aperçu."));
            return;
        }
        if (hasUnsavedChanges() && !saveScene()) return;
        QString program = resolveEnginePath();
        if (program.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("Moteur V17 introuvable"),
                QStringLiteral("Choisissez le programme moteur V17 à côté de l'éditeur "
                               "ou dans le dossier du package."));
            chooseEngine();
            program = resolveEnginePath();
            if (program.isEmpty()) return;
        }
        stopEngine();
        engineLog_->clear();
        engineProcess_->setProgram(program);
        engineProcess_->setArguments({manifestPath_});
        engineProcess_->setWorkingDirectory(QFileInfo(program).absolutePath());
        engineState_->setText(QStringLiteral("Démarrage du moteur V17…"));
        previewAction_->setText(QStringLiteral("Redémarrer l'aperçu"));
        engineProcess_->start();
        if (!engineProcess_->waitForStarted(5000)) {
            engineState_->setText(QStringLiteral("Démarrage impossible"));
            appendEngineOutput(engineProcess_->errorString().toUtf8());
            previewAction_->setText(QStringLiteral("Afficher dans WARP"));
        }
    }

    void stopEngine() {
        if (!engineProcess_ || engineProcess_->state() == QProcess::NotRunning) return;
        engineProcess_->terminate();
        if (!engineProcess_->waitForFinished(1800)) {
            engineProcess_->kill();
            engineProcess_->waitForFinished(1800);
        }
        engineState_->setText(QStringLiteral("Moteur arrêté"));
        if (previewAction_) previewAction_->setText(QStringLiteral("Afficher dans WARP"));
    }

    void appendEngineOutput(const QByteArray& bytes) {
        const QString text = QString::fromLocal8Bit(bytes).trimmed();
        if (!text.isEmpty()) engineLog_->appendPlainText(text);
    }

    void updateWindowTitle() {
        const QString sceneName = manifest_.value(QStringLiteral("name")).toString();
        QString title = QStringLiteral("CSE WARP — Éditeur de scène");
        if (!sceneName.isEmpty()) title += QStringLiteral(" — ") + sceneName;
        if (hasUnsavedChanges()) title.prepend(QStringLiteral("● "));
        setWindowTitle(title);
    }
};
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("CSE WARP Scene Editor"));
    const QString iconPath = QDir(QCoreApplication::applicationDirPath())
                                 .filePath(QStringLiteral("cse_warp_v17.ico"));
    if (QFileInfo::exists(iconPath)) app.setWindowIcon(QIcon(iconPath));
    QCoreApplication::setOrganizationName(QStringLiteral("CSE WARP"));
    SceneEditorWindow window;
    window.show();
    return app.exec();
}
