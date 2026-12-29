# Campagne laboratoire WARP V18.038

Scénario PowerShell destiné au laboratoire intégré de WARP V18.038. Il utilise
les commandes de scénario déjà présentes dans cette version. Il ne compile
aucun composant, ne modifie pas la scène et ne publie pas les résultats.

## Utilisation

Dans **Laboratoire**, cocher **Exécuter un scénario PowerShell en ligne**.
Renseigner l'URL brute épinglée à un commit et son SHA-256, puis cliquer sur
**Lancer**. WARP demande confirmation avant l'exécution. La branche de
benchmark fournit le script. Les choix de backend de la fenêtre sont ignorés
en mode script. Par défaut, le scénario parcourt DX11 raster, Vulkan et
LumaTrace, à 960 × 540, avec trois mesures statiques après un échauffement.

La campagne est limitée à 18 minutes par défaut. Le temps restant est réparti
entre les backends à venir. Un backend en erreur ou trop lent n'empêche pas
les suivants d'être tentés. L'annulation et les résultats partiels sont
conservés. Un arrêt forcé du processus ou une erreur disque peut interrompre
l'export final. Le dossier de chaque cas contient alors les rapports produits
par WARP jusqu'à cet instant.

## Mesures

- Deux caméras disponibles dans la scène chargée, choisies automatiquement.
- Rendu statique de référence, Z-Escargot activé, et ombres désactivées sur
  la première caméra pour comparer les coûts.
- Ouverture et fermeture des articulations de la scène, par pas de 7,5 s
  simulées. Les positions effectives sont enregistrées. Les instantanés
  sont rendus après chaque lot de pas physiques.
- Construction et requêtes BVH avant et après l'ouverture. La requête utilise
  un rayon fixe de diagnostic et 10 000 répétitions.
- Profils CPU et GPU disponibles dans les diagnostics WARP. Une absence de
  chronométrage GPU reste une valeur manquante.

Les temps worker_ms sont les temps du worker hors écran, incluant la
soumission et la lecture de sortie. Ils ne mesurent pas la cadence interactive
complète. Les temps de fonctions imbriquées peuvent se recouvrir. Utiliser
les temps exclusifs pour comparer les coûts CPU et examiner séparément les
mesures GPU. Les petits échantillons donnent des percentiles indicatifs.
Le test physique évalue des lots de pas et des instantanés, avec une
présentation après chaque lot.

## Résultats

Dans le dossier de campagne créé par le laboratoire se trouvent notamment
scene-info.json, benchmark.plan.json, benchmark.state.json,
campaign.events.jsonl, render-summary.csv, functions.csv,
function-summary.csv, physics.csv et bvh.csv. Les fichiers sont produits
lorsque des mesures correspondantes sont disponibles. Les rapports détaillés,
les scénarios et les journaux du processus sont sous cases/<backend>/.
Le dossier probe/ contient la détection initiale des articulations.

La scène possède deux identifiants. sceneVersion désigne la publication
indépendante, par exemple SCENE-18.001. sceneRevision désigne la révision
source historique, par exemple V17.653. Le rapport conserve les deux.

Le code de sortie 0 indique une campagne terminée, 2 une annulation, 4 des
tests incomplets et 1 une erreur générale. Vérifier les états dans le plan
et les journaux avant de comparer les résultats.
