# Z Scene Compiler 001 — architecture cible

Statut : décision de conception du 29 novembre 2026 ; spécification uniquement. Aucun changement de code, de scène ou de workflow. Chantier indépendant de LT2.007 et des anomalies #96 et #97.

## 1. Principe
Une seule scène MASTER riche, indépendante des backends et des machines. Le créateur conserve la géométrie source, objets, instances, hiérarchie, transformations, matériaux, textures, normales, UV, éclairages, caméras, collisions et propriétés physiques. Les données spécifiques à la scène ne sont pas codées en dur dans le moteur (#97). Aucune limite arbitraire de triangles imposée au MASTER ; limites physiques de mémoire et de formats explicitement signalées. Le dépôt moteur3d-scene reste le lieu des données de scène ; le moteur fournit les contrats et outils génériques.

Le compilateur hors ligne transforme cette source immuable en packages dérivés, adaptés à la combinaison backend / machine / qualité. Les profils peuvent partager un package lorsque leurs contraintes sont identiques. Pas de copies manuelles divergentes de la scène, pas de remaillage global imposé à tous les backends.

## 2. Modes obligatoires
- MASTER : ouvrir directement la scène source, avec toute sa richesse, sans simplification ni réduction de précision géométrique. Accepter un rendu très lent (même 0,5 FPS) ; conserver l'interface réactive autant que possible. Préparation native strictement nécessaire autorisée (triangulation fidèle, conversion de format, indexation sans perte). Si mémoire ou format insuffisants, diagnostic explicite ; aucun remplacement silencieux par une scène réduite. La source reste intacte.
- COMPILED : charger le package compilé correspondant au backend et au profil cible ; pas de recompilation lourde pendant le rendu. Charger uniquement les données nécessaires.
- COMPARE : captures successives MASTER puis COMPILED, même backend lorsque possible, mêmes caméras, heure, éclairage, résolution, exposition, paramètres et convergence. Comparer à la fois la géométrie, les silhouettes, détails, normales, UV, matériaux et la lumière. Ne pas attribuer une différence de backend à la simplification. Ne pas charger les deux scènes simultanément par défaut.

## 3. Contrat de profil (proposition à valider)
Entrées : identifiant et hash de la source, backend, cible matérielle, qualité, maxTriangles, budgets RAM/VRAM du processus, résolution et objectif FPS indicatifs, seuils d'erreur géométrique, règles de préservation et version du compilateur.
- maxTriangles est un plafond strict pour la géométrie finale développée en instances, toutes catégories comprises, avant culling de visibilité. Les triangles uniques stockés, triangles soumis par passe et triangles visibles sont comptés séparément. Pour les LOD, rapporter aussi le pire cas simultanément actif et le total stocké. Le plafond s'applique au pire cas géométrique actif, pas au cumul de toutes les passes.
- Un utilisateur peut fixer un plafond inférieur au profil matériel. Ne pas dépasser la limite effective sans modification explicite du profil. Les budgets mémoire et qualité peuvent rendre la compilation impossible même si le nombre de triangles est respecté.
- Arbitrage : conserver silhouettes, ouvertures, raccords, géométrie des luminaires, objets protégés, topologie et sémantique ; simplifier les objets surdétaillés ; subdiviser localement les surfaces LT si nécessaire. Préserver autant que possible les instances, matériaux, normales, UV, identifiants et liens des objets.
- Si aucune solution respecte simultanément les contraintes dures, retourner INFEASIBLE avec raisons et suggestions de nouveaux budgets ; un diagnostic de qualité insuffisante n'est pas un package conforme. Un mode dégradé doit être explicite. Ne jamais dépasser silencieusement le plafond ou remplacer le MASTER.

Budgets illustratifs (non mesurés, pas de valeurs par défaut définitives) : CPC expérimental 32 triangles (aucun backend CPC existant), Retro 10k, HD620 800k, Iris Xe 1.5M, GPU intermédiaire 3M, RTX 4070 8M, Ultra 16M. MASTER sans plafond de simplification. Les profils réels seront calibrés par backend, résolution, mémoire et benchmarks. Un budget de triangles seul ne garantit pas le FPS.

## 4. Cibles
DX11 Raster : préserver instanciation, indexation, lots et coût de soumission.
Vulkan Raster : mêmes objectifs, structures natives compatibles avec le backend.
LumaTrace 1/2 : contrôler les surfaces trop grandes, continuité, subdivision locale, budget d'échantillons lumineux distinct du budget géométrique, préserver mutualisation et BVH. Comparer avec et sans remaillage. La matrice P4 reste une politique lumineuse indépendante.
CPU PBR/GI : géométrie et structures d'accélération adaptées, préserver intersections et matériaux.
GPU Compute : dispositions et structures compatibles avec le calcul.
DX12 : cible future, pas un backend actuellement garanti. Rétro CPC : exemple extrême de compilation, pas une promesse de portage.

## 5. Modules (noms provisoires)
- Z Mesh Control : inventaire, topologie, dégénérescences, normales, tailles, avertissements.
- Z Mesh Adaptive : simplification et subdivision locale avec raccords conformes.
- Z Mesh LOD : niveaux de détails, plafonds et erreurs.
- Z Mesh Profile : contraintes matérielles/backend/qualité, politique configurable.
- Z Scene Compiler : orchestration déterministe hors ligne, validation, rapport et publication atomique.
- Z Scene Loader : résolution des variantes, vérification des versions et hashes, chargement exclusif et gestion des ressources.
- Z Scene Compare : captures et rapports reproductibles.

## 6. Chargement et mémoire
La source MASTER et les variantes restent sur disque ou dans le dépôt de scènes. Le runtime charge uniquement le profil demandé. Pour changer de variante : conserver caméra/heure/état, arrêter les travaux en cours et synchroniser le GPU, libérer les ressources dépendantes du maillage (BVH et caches lumineux inclus), charger le nouveau package, rétablir l'état. Réutiliser seulement les ressources communes dont le hash et la compatibilité sont identiques. Prévoir récupération explicite en cas d'échec, sans dépasser le budget de mémoire de transition. Un changement DX11/Vulkan ou LT1/LT2 ne nécessite pas de rechargement si les packages géométriques sont identiques. Comparaison séquentielle par défaut.

## 7. Artefacts et versioning
Exemple conceptuel : MASTER V18.001 -> V18.001-DX11.001-HD620, V18.001-VK.001-HD620, V18.001-LT.001-HD620, V18.001-CPU.001. Aucun changement réel de version produit ici.
Manifest par package : source SHA-256, version de schéma, compilateur, profil et hash de configuration, backend(s) compatibles, dépendances et hash des ressources, nombres de triangles source/final/uniques/instances/LOD, mémoire estimée et mesurée si disponible, objets modifiés/protégés, diagnostics, erreurs géométriques et lumineuses, provenance des transformations. Sortie reproductible pour une même entrée et mêmes paramètres ; ne jamais écraser le MASTER. Invalider les BVH et caches dépendants de la géométrie modifiée.

## 8. Feuille de route / critères de validation
1. Audit des contrats source/runtime actuels et inventaire exact V17.634 / V17.636 BETA ; aucune suppression de données codées en dur dans ce chantier sans autorisation distincte. Les nombres historiques 1.329M et 1.642M restent à vérifier sur les artefacts exacts.
2. Spécifier schéma de profil, manifest, comptage et budgets ; prototype offline en lecture seule, sorties isolées.
3. Tester simplification/remeshing sur primitives puis scènes réelles, invariants (raccords, normales, UV, matériaux, identifiants), contraintes impossibles, déterminisme, limites et overflow.
4. Construire profils Raster et LT, comparer scène de référence sans modification et scènes compilées ; mesurer RAM/VRAM (pic inclus), temps de chargement, temps CPU/GPU, triangles uniques/soumis/visibles et distribution lumineuse LT.
5. Intégrer MASTER / COMPILED / COMPARE et le chargement exclusif dans une branche dédiée, sans régression sur les backends existants. Validation sur HD620 puis autres matériels accessibles.
6. Cinq passes méthode (cohérence, architecture, optimisation, simulation, gains), puis cinq passes code (implémentation, audit, performance, simulation/overflow, revue). Compilation moteur, publication et fusion uniquement après autorisation explicite.

Critères minimaux : MASTER accessible et inchangé ; budget strict respecté ou échec explicite ; absence de duplication permanente des géométries ; comparaison déterministe ; gains et écarts mesurés, pas présumés ; aucune régression imposée à DX11/Vulkan par les besoins LT.


## Suivi 29/11/2026
Voir [registre de reprise](../roadmap/2026-11-29_ZSCENE_LT2.md) et [générateur](Z_SCENE_GENERATOR.md). Les profils BETA existent ; le générateur automatique et la validation graphique restent à réaliser. L'éditeur autonome est différé.
