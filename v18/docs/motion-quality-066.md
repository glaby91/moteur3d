# Déplacements et physique · V18.066

Le scénario PowerShell lance le moteur en mode scénario pour chaque cas.
Il est disponible dans **Benchmarks → scénario GitHub → Déplacements et
physique** sur une build V18.067 ou ultérieure.

## Protocole par défaut

| Paramètre | Valeur |
| --- | --- |
| Backends | LumaTrace, DX11 raster, Vulkan |
| Trajets | Parvis et monument, piscine, géode |
| Qualités | Haute, moyenne, basse |
| Physique | Active puis désactivée |
| Durée | 60 s par cas, aller et retour |
| Résolution | 1280 × 720 |
| Nombre de cas | 54 |
| Temps nominal | 54 min, plus chargements et préchauffage |

Les vues proviennent du fichier `cameras.json` de la scène installée. Les
positions et orientations sont interpolées selon le temps réel. Chaque cas
repart d’un processus et d’une scène fraîchement chargés. Un rendu de
préchauffage est mesuré séparément avant les 60 secondes. Les caches du
pilote peuvent rester chauds entre les cas.

| Réglage | Haute | Moyenne | Basse |
| --- | --- | --- | --- |
| MSAA ou échantillonnage spatial | 4× | 2× | 1× |
| Anisotropie | 16× | 8× | 2× |
| Distance des détails | 100 % | 85 % | 60 % |
| LumaTrace | LT2.5 | LT2 | LT1 |

Les ombres et réflexions sont demandées pour chaque qualité. LT1 ne prend
pas en charge Z-Escargot. SSR, sondes locales, SSAO, bloom, pluie et brume
sont désactivés pour garder un protocole stable. Les options effectivement
appliquées ou non sont visibles dans les diagnostics du backend.

En physique active, les articulations prismatiques sont commandées vers une
extrémité pendant la première moitié puis vers l’autre. Les rotations déjà
en lecture avancent. La simulation utilise des pas de 1/60 s. Une image
très lente peut entraîner un rattrapage limité à 1 200 pas (20 secondes).
Les pas abandonnés et les cas sans changement d’état sont signalés.
En physique désactivée, les
transformations de départ restent fixes.

## Fichiers produits

- `summary.csv` contient les durées, FPS, percentiles, avertissements et
  chemins de chaque cas.
- `comparisons.csv` associe les cas avec et sans physique à qualité, trajet
  et backend identiques. Une réduction positive indique un temps de rendu
  moyen plus faible sans physique.
- `cpu-functions.csv` donne les temps exclusifs moyens et maximaux par
  fonction instrumentée. La moyenne est calculée sur toutes les images du
  cas, y compris celles où la fonction n’est pas appelée.
- `scene-info.json` contient les paramètres, empreintes et informations
  matérielles disponibles. `campaign-summary.json` indique l’état final.
- `raw/` conserve pour chaque cas le scénario, le rapport, les journaux
  processus et le fichier JSONL des images. Chaque ligne inclut caméra,
  état physique, temps et diagnostics complets. Une capture PNG est prise
  environ toutes les 15 secondes.

Les mesures sont hors écran avec lecture de l’image vers le processeur.
Le temps worker et le temps de rendu mural sont distincts. L’intervalle
entre images inclut aussi la physique, l’écriture des journaux et les
captures. Le temps GPU peut être différé ou indisponible selon le backend.
Les temps CPU et GPU peuvent se chevaucher. La comparaison sans physique
inclut les conséquences des transformations sur la géométrie et les ombres.
Un parcours peu échantillonné ou des pas physiques abandonnés limitent
l’interprétation du résultat. Les journaux complets et les images peuvent
occuper beaucoup d’espace disque.

## Lancement direct

Dans Windows PowerShell, adapter les chemins à l’installation et choisir
un dossier de sortie neuf.

```powershell
$script = ".\v18\tools\scenarios\warp-v18-066-motion-quality.ps1"
& $script -Executable "C:\WARP\CSE_WARP.exe" -Scene "C:\WARP\scene" `
  -Output "C:\WARP\bench-motion-066" -CancelFile "C:\WARP\cancel-motion.request"
```

Pour un essai court sur LumaTrace, utiliser `-Backends lumatrace
-DurationSeconds 1 -NoSnapshots`. Ce mode valide le lancement et les sorties,
mais peut manquer des positions du parcours. Pour enregistrer chaque image,
ajouter `-SaveFrames` en prévoyant suffisamment d’espace. `-Width` et
`-Height` permettent de changer la résolution. Créer le fichier indiqué par
`-CancelFile` pour demander l’arrêt. Les résultats déjà écrits sont conservés.


## Correction V18.067

Lors d’un lancement depuis WARP, le rendu interactif est suspendu. Le
backend libère ses ressources avant que le processus de benchmark démarre.
La simulation interactive est également suspendue et reprend sans rattraper
le temps passé dans le benchmark. Cette suspension ne contrôle pas les autres
instances de WARP ni les scripts lancés directement dans un terminal.

Le lanceur tolère une écriture temporairement impossible du fichier de
progression. Il arrête son processus de scénario en cas d’exception, afin
d’éviter des rendus simultanés. Les dépassements du délai de rendu indiquent
l’étape concernée. Le rattrapage physique passe de 120 à 1 200 pas pour les
images lentes. Les pas abandonnés restent signalés dans le rapport.

La scène SCENE-18.003 peut dépasser la limite de 12 millions de sommets du
backend Vulkan. Ce cas doit être traité dans le rendu Vulkan. Le benchmark
signale l’échec et poursuit les autres essais.
