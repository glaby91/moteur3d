# CPU, mémoire et comparaison V18.070

## Organisation du rendu

Les mises à jour de géométrie sont découpées en blocs indépendants de 4 096
triangles. Les rotations et transformations générales utilisent au maximum
quatre voies CPU pour les gros lots. Les translations utilisent au maximum
deux voies à partir de 131 072 triangles. Les petits lots restent sur le
thread appelant. Les limites tiennent compte du nombre de processeurs logiques
et laissent de la capacité au pilote et à la simulation.

Les voies sont réutilisées sur le thread de rendu. Le calcul des ombres
utilise le même mécanisme borné. Les résultats sont réunis avant le refit du
BVH et la publication des données. Les tests comparent les champs des
triangles obtenus en série et en parallèle.

Vulkan conserve la correspondance entre triangles et objets tant que la
révision de disposition de la géométrie ne change pas. Une transformation
rigide seule ne provoque plus un parcours complet de cette correspondance.
Le profilage distingue aussi la construction du catalogue optique.

Le visualiseur interactif conserve une requête de rendu en cours à la fois.
LumaTrace peut préparer une visibilité N+1 sur un chemin limité à la
présentation directe. Vulkan possède un chemin optionnel à deux images en vol
pour la présentation directe avec `CSE_WARP_VK_FRAMES_IN_FLIGHT=2`.
Les scénarios hors écran restent synchrones. La préparation complète de N+1
pour les trois backends reste à concevoir avec des instantanés immuables de la
scène et une gestion explicite des dépendances de la physique.

Les catalogues optiques sont encore reconstruits lorsque leurs entrées
changent. Une reconstruction après mouvement peut donc rester coûteuse.
Le profilage permet de vérifier ce coût avant de modifier leur validité.

## Mesure de la mémoire

Ouvrir **Matériel GPU**, puis **Mémoire CPU / GPU**, et enregistrer le rapport
JSON. Le rendu et la physique interactifs sont suspendus pendant le test.
Une commande directe est aussi disponible.

```powershell
.\CSE_WARP.exe --memory-benchmark .\WARP-memoire.json
```

Le test mesure lecture, écriture et copie CPU sur 64 Mio, ainsi que l’accès
aléatoire dépendant sur 4 et 64 Mio. DX11 et Vulkan mesurent les copies de
tampons sur le GPU et les transferts dans les deux sens, sur 4 et 64 Mio.
Les débits indiquent les octets utiles en Go/s décimaux. Le temps mural inclut
les opérations de synchronisation et, selon le sens, les copies hôte.
DX11 expose aussi un horodatage GPU lorsque le pilote le permet. Vulkan
rapporte ici le temps mural. L’adaptateur et les erreurs sont enregistrés.
Sur un GPU intégré, la mémoire peut être partagée avec Windows.

Utiliser le même mode secteur, fermer les tâches lourdes et comparer plusieurs
exécutions. Une hausse de capacité RAM peut réduire la pagination. Elle ne
garantit pas un gain de bande passante ni une baisse du temps GPU.

## Comparaison des versions

Le workflow ciblé compare les deux exécutables sur la même machine, avec des
processus séparés et un ordre alterné. Il teste DX11, Vulkan et LumaTrace en
qualité moyenne, avec et sans physique, sans Z-Escargot et sans ombres.
Les rapports contiennent les temps par image, les fonctions profilées, les
journaux de déplacement et le hachage d’une vue fixe. Un hachage différent
demande une inspection visuelle. Un seul point de vue ne prouve pas la parité
de toute la scène.

La campagne GitHub utilise 640 × 360, deux secondes par cas et un budget global
de dix minutes. DX11 et LumaTrace utilisent le pilote logiciel Microsoft WARP
sur ce runner. Vulkan peut être indisponible. Les délais et indisponibilités
restent visibles dans les rapports. Ces mesures ne valident pas les objectifs
33 ms et 25 ms sur Intel HD 620.

Sur une machine équipée, le script accepte les exécutables et la scène locale.

```powershell
python .github/scripts/warp_cpu_pipeline_ab.py --before C:\\WARP069\\CSE_WARP.exe --after C:\\WARP070\\CSE_WARP.exe --scene C:\\WARP\\scene --output C:\\WARP-bench
```

Le temps CPU occupé rapporté par les voies est une somme de durées murales.
Il ne mesure pas les cycles, les instructions retirées ou les défauts de cache.
Pour attribuer les attentes aux instructions et à la mémoire, enregistrer une
trace matérielle sur le PC cible avec un outil de profilage compatible.
