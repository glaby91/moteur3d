# Z GPU Analyzer 005 — calibration automatique Windows x64

Double-cliquer **Z_GPU_ANALYZER.bat** : detection DXGI puis calibration automatique des compteurs sur le GPU selectionne. Fermer WARP et les autres applications GPU avant cette calibration. Intel: 13 phases de 2,5 s mesure + 180 ms warmup; NVIDIA: 8 phases de 3 s + 1 s warmup, budget interne de 47 s depuis entree du collecteur. Le temps de fermeture, initialisation du pilote, compression et transmission GitHub n'est pas garanti par ce budget; un pilote bloque peut exceder la cible <60 s. Aucun changement dans le moteur ni dans les shaders de WARP.

`Z_GPU_ANALYZER.bat capture` garde l'acquisition normale pendant une scene; `stop` depuis une seconde fenetre demande l'arret propre. `detect` inventorie les GPU; `list` inventorie les compteurs; `retry` renvoie les archives non confirmees. Le menu WARP existant demarre toujours la capture, pas une charge synthetique concurrente.

## Detection et extensions

DXGI enumere les cartes physiques, constructeur PCI, modele, memoire dediee/partagee et provider. Intel 0x8086 => MDAPI, NVIDIA 0x10de => NVML, AMD 0x1002/0x1022 => provider futur. AMD et les autres cartes sont detectees sans pretendre lire leurs compteurs. Par defaut premier GPU physique DXGI; selection explicite en PowerShell `-Gpu N`. Pour Intel, le collecteur MDAPI et le device DX11 de calibration doivent correspondre au meme adaptateur (LUID + PCI); legacy MDAPI seulement si le PCI est identifie sans ambiguite. Pas d'utilisation silencieuse du mauvais GPU. Pas d'installation de pilote.

## NVIDIA GeForce 930MX / Maxwell et portables hybrides

La calibration DX11 utilise Shader Model 5.0, sans CUDA, ray tracing ni Tensor Cores. Le pilote compatible R470 ou plus recent expose l'API PCI NVML v3; les mesures facultatives peuvent etre indisponibles sur les GeForce mobiles. La 930MX est une cible, non validee sur materiel. Double-cliquer Z_GPU_ANALYZER_NVIDIA.bat pour selectionner l'unique GPU NVIDIA meme si Intel est le GPU DXGI par defaut. `Z_GPU_ANALYZER_NVIDIA.bat capture` : collecte pendant WARP. Pour plusieurs NVIDIA, indiquer `-Gpu N` lors de la calibration; aucune selection ambigue ni bascule silencieuse vers Intel. La collecte de l'activite globale est necessaire pour declarer le benchmark complet. Les mesures de puissance ou ventilateur indisponibles restent absentes. Le pilote NVIDIA doit etre installe et la carte active.

## NVIDIA NVML

Collecteur autonome en lecture seule, nvml.dll du pilote (System32 ou Program Files/NVIDIA Corporation/NVSMI). Aucun CUDA Toolkit requis. Correspondance PCI device/subsystem unique des deux inventaires; les cartes identiques ambigues sont refusees, pas choisies par index. Mesures GPU global, memoire active, VRAM, frequences, puissance, temperature, PCIe, video, ventilateur et P-state selon le pilote. Pas de compteurs SM/TMU/RT/Tensor/L2 detailles ni de filtrage PID (fallback global explicite possible). NVML utilise des fenetres glissantes internes: moyenne des lectures, pas couverture temporelle MDAPI; ne pas assimiler a l'occupation des SM. Les mesures de calibration ont 1 s warmup et 3 s observation; huit charges synthetiques DX11. Export JSON egalement en capture normale NVIDIA (nvml_summary.csv). La duree materielle et la compatibilite restent a valider. Reference NVML: https://docs.nvidia.com/deploy/nvml-api/latest/nvml-api-reference.html ; compteurs avances: https://developer.nvidia.com/nsight-perf-sdk/ .

## Calibration

13 fenetres : repos RenderBasic, compute ALU ComputeExtended, pixel ALU RenderBasic, texture chaude/froide Sampler, texture froide RenderBasic, memoire lecture MemoryReads, cache ComputeL3Cache, banques L3 L3_1, memoire ecriture MemoryWrites, raster RasterizerAndPixelBackend, dispatch TDL_1 et pipeline RenderPipeProfile. Noms verifies sur les inventaires reels HD620 du 30/11/2026. Charges DirectX11 hors ecran, buffers 32 Mio lecture/32 Mio ecriture, texture 16 Mio, cible 4 Mio, lots bornes de 2 a 4 commandes puis fence, resolution Windows 1 ms demandee et restauree. Elles ciblent des modules, mais ne les isolent pas physiquement. Aucun overclock, aucune limite materielle absolue supposee.

V003 : les mesures D3D11 timestamp/disjoint donnent la duree GPU des lots (warmup et vidage inclus), sans la confondre avec la couverture MDAPI. Le diagnostic d'horloge brute OA est limite au HD620 0x5916, format 256 octets et information QueryBeginTime disponible. Il n'est jamais substitue aux intervalles decodes. Les moyennes des deux demi-fenetres sont exportees avec leur couverture pour controler la stabilite. La version 002 a termine en 35,9 s mais seulement 2/13 phases ont atteint la couverture requise; la synchronisation a chaque commande et le timer Windows etaient des causes possibles, pas encore confirmees.

Chaque phase possede son propre set OA, rejette les deltas invalides et premier intervalle, moyenne ponderee par cycles (percent) ou duree (autres), taux par seconde seulement pour unites de comptage connues. Couverture temporelle enregistree, phase valide seulement si 65-115 % de couverture, >=10 intervalles et >=2 s, travail termine sauf repos. Les valeurs sont des plafonds observes pour ces microcharges et conditions, pas des limites a ne jamais depasser. Pas de valeur substituee pour un compteur absent; echec ou incomplet clairement indique.

## Export

%LOCALAPPDATA%/CSE WARP/Z GPU Analyzer/sessions et archives. Calibration : gpu_inventory.csv, calibration_phases.csv, calibration_metrics.csv, session.csv, inventory.csv, events.csv, manifest.json. Archive ZIP et resume JSON autonome (lisible par le connecteur GitHub), meme nom de base. Envoi au depot prive glaby91/moteur3d-telemetry/archives apres fin de capture uniquement. Jeton DPAPI Z Telemetry existant, verification depot prive, retry idempotent, copies locales conservees. L'upload peut prendre plus de temps que la calibration.

Capture normale : samples.csv, windows.csv et report.html, CSV historique, limites 48 Mio. Pas de modification de la collecte classique hormis detection GPU. Provider Intel reste a valider sur le materiel pour les phases synthetiques; CI teste compilation HLSL et workloads logiciels reduits (Microsoft WARP D3D11, pas CSE WARP), sans inventer des mesures GPU.

Compilation independante: cmake -S tools/z_gpu_analyzer -B build-zgpu -A x64 ; cmake --build build-zgpu --config Release ; ctest --test-dir build-zgpu -C Release. Windows x64, Windows PowerShell 5.1, MDAPI Intel installe. Voir AUDIT_001.md pour historique.
