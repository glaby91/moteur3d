# Z GPU Analyzer 001 — outil autonome Windows x64

Objectif : mesurer les compteurs Intel réellement exposés, notamment HD620 / Kaby Lake GT2 : Slice 0, SubSlices 0–2, samplers, thread dispatchers, EU agrégées, cache, mémoire et raster selon le pilote. Pas de mesure inventée par EU ni de correspondance avec une tuile écran. Les sets OA sont alternés, pas simultanés. Le niveau high/elevated est une valeur observée, pas un verdict de saturation : SamplerInputAvailable élevé = disponibilité élevée. Les compteurs non exposés sont absents, non remplacés par zéro.

## Utilisation

Extraire le package autonome dans `z_gpu_analyzer` à côté du moteur, ou ailleurs pour une utilisation indépendante. Double-cliquer sur `Z_GPU_ANALYZER.bat`. Arrêt : `Z_GPU_ANALYZER.bat stop` depuis une seconde fenêtre ou attendre la durée configurée. Dans le moteur, après compilation du seul raccordement GUI : menu Z GPU Analyzer > Démarrer l'acquisition GPU / Arrêter et exporter. Fermeture du moteur : arrêt via le handle du processus parent. Ne pas fermer brutalement la console : utiliser l'arrêt prévu.

`Z_GPU_ANALYZER.bat list` inventorie les sets. `Z_GPU_ANALYZER.bat retry` réessaie les ZIP non confirmés. Options PowerShell : -Seconds 1800, -PeriodMs 100, -WindowMs 2000, -Sets 12, -MetricSet NOM, -Adapter N, -NoUpload. PID optionnel : -TargetPid. Le démarrage depuis WARP demande un filtre PID; si le flux n'a aucune donnée, le repli GPU entier est explicite et séparé. Le pilote peut ignorer/ne pas garantir l'attribution PID : elle est demandée, pas certifiée.

## Données

LocalAppData/CSE WARP/Z GPU Analyzer/sessions et archives. session.csv, inventory.csv, samples.csv (valeurs numériques du pilote, horodatage monotone hôte à la lecture par lot), windows.csv (moyenne simple des rapports, non pondérée par durée), events.csv (erreurs, changement de set, période négociée, lots pleins). report.html synthèse hors ligne. Console en direct organisée par Slice/SubSlice, uniquement pour le set courant. Aucun réseau pendant collecte. Après fermeture du flux, ZIP et envoi automatique au dépôt privé glaby91/moteur3d-telemetry, archives/zgpu-*.zip, via jeton Z Telemetry protégé DPAPI. Vérification du dépôt privé avant envoi, ZIP local conservé si échec, pas d'envoi vide. Pas de captures d'écran, nom PC, identifiant machine, données applicatives ni contenu de mémoire GPU. PID local de filtrage dans les métadonnées.

## Architecture / limites

Windows x64, API MDAPI v1.1+ via le pilote Intel igdmd64.dll (System32 ou DriverStore), en-tête MIT Intel 1.14.180 épinglé à 065123b50fa20574fa2f663f7b45f6f2bce36cfe; aucun pilote installé/modifié, aucune injection. API adapter 1.6 si disponible, legacy sinon. Les symboles KBL GT2 connus proviennent des définitions Intel (Sampler00InputAvailable, Sampler01OutputReady, PSThread02ReadyForDispatch, ThreadHeader01ReadyPort0) et des libellés Slice/Subslice du pilote. Le modèle valide HW_UNIT_SUBSLICE et ne déduit pas de numéro à partir d'un compteur agrégé.

Mémoire de décodage bornée (128 rapports, 2048 champs, 4096 octets brut/rapport), période négociée et lecture par lots, 12 groupes distincts par défaut, fenêtre 2 s, premier delta rejeté après ouverture, streams exclusifs ouverts/fermés par RAII. Pas de lecture exhaustive de Gen ISA. Temps GPU par tuile/occupation exacte non disponibles; les pertes éventuelles ne sont pas toutes détectables; les rapports sont des indications, pas une preuve causale. Cap échantillons CSV 48 MiB contrôlé par lot, durée max 4 h, ZIP 70 MiB max pour upload. Un pilote bloqué peut empêcher un arrêt rapide; ne pas prétendre avoir testé les compteurs réels avant exécution sur HD620.

## Compilation

CMake indépendant : `cmake -S tools/z_gpu_analyzer -B build-zgpu -A x64`, puis `cmake --build build-zgpu --config Release`, `ctest --test-dir build-zgpu -C Release --output-on-failure`. Le workflow dédié ne compile pas WARP; le menu est un patch séparé, sans dépendance au pipeline graphique. Les tests de modèle n'exigent pas de GPU.

Optimisations : chaînes CSV pré-calculées par fenêtre, numéro de rapport monotone, lecture par lots avec rattrapage borné, inventaire borné à 1024 sets/65536 champs, rapport HTML traité en flux, coût CPU propre et durée enregistrés, mutex commun acquisition/envoi. Le runtime C++ est lié statiquement sous MSVC.

Deux fenêtres vides consécutives désactivent un set. Un rapport sans aucune valeur numérique n'est pas compté comme une capture. Les indications disponibilité/ready/stall/activity sont distinctes; l'inventaire et les valeurs brutes restent la référence.
