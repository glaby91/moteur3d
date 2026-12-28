# V18.014 — Physique et atmosphère

## Interface

Les boutons Physique, Environnement et Atmosphère ouvrent des panneaux réunis dans une même zone à onglets. Dans Atmosphère, les nuages et Z-Atmosphere sont synchronisés avec les réglages des modules. L’heure de scène et le cycle jour/nuit se règlent dans Environnement.

La pluie propose trois modes.

| Mode | Comportement |
| --- | --- |
| Désactivée | Aucun tracé ni copie supplémentaire pour la pluie. |
| Manuelle | Intensité choisie, indépendante des nuages. |
| Automatique | Pluie lorsque les nuages sont activés, avec intensité renforcée la nuit selon l’heure de scène. |

La pluie actuelle est un aperçu animé en espace écran. Elle ne tient pas compte des toits, de la profondeur, du vent réel ou des zones intérieures. Elle utilise une composition CPU sur l’image puis une présentation GPU. Lorsque la pluie est visible, la présentation native directe est donc remplacée par une lecture et une réémission de l’image. Une passe GPU propre aux backends reste à réaliser.

## Z-Atmosphere

La structure V18 est enregistrée dans le registre des modules, reliée aux réglages, transmise aux backends par extension et disponible dans les variantes de benchmark. Le gain est borné entre 0 et 0,0066. Le module est désactivé par défaut. Il ne contient pas encore de passe GPU. Le diagnostic indique `requested`, `applied: false` et `gpu_pass_available: false`. Aucun grain n’est affiché par ce module à ce stade. Le principe V17 documenté dans `v17/docs/ZATMOSPHERE_001.md` prévoit un grain additif discret, sans extinction ni voile.

## Physique

Le moteur d’articulations progresse dans un thread dédié. Il place ses transformations dans la file de la scène. L’interface publie les transformations et affiche les changements. Les commandes et la lecture des états physiques sont synchronisées. Le contrôleur de marche reste piloté par la navigation de la vue.

## Mesures

Le benchmark exporte les profils CPU disponibles, les temps GPU signalés par le backend et les diagnostics du dernier rendu mesuré. Les groupes de workers peuvent se chevaucher avec le thread principal. Les moyennes par fonction portent sur les images où la fonction a été rapportée. Une liste GPU vide signifie que le backend n’a fourni aucun temps GPU.

Les modes rapide et complet visent respectivement 600 et 14 400 secondes de mesure, réparties entre les cas. Le chargement, l’échauffement et les limites de temps d’une image peuvent allonger la durée. Le nombre minimal de répétitions est conservé. Les 256 premiers échantillons bruts au maximum sont exportés par cas. Les statistiques agrégées utilisent toutes les répétitions. Pour un contrôle rapide, passer `-DurationSeconds 0` au script PowerShell.

Les variantes acceptent `zAtmosphere`, `zAtmosphereGain`, `rainMode` (0, 1, 2) et `rainIntensity` (0 à 1). Les réglages de nuages utilisent `rasterClouds`. Les variantes d’exemple incluent la structure Z-Atmosphere et la pluie automatique. Le profilage est activé dans ces exemples et ajoute un coût de mesure.

```powershell
.\v18\tools\Invoke-WarpBenchmark.ps1 -Executable 'C:\WARP\CSE_WARP.exe' -Mode quick
```

Le script et le workflow restent versionnés dans le dépôt. Le workflow manuel utilise un paquet V18.014 ou ultérieur déjà construit. Les mesures sur un runner GitHub dépendent du matériel disponible. Pour le GPU cible, exécuter le script sur la machine cible.

## Validation restante

Aucune compilation ou exécution des tests n’a été effectuée pour cette révision. Les tests de politique météo sont préparés. Il reste à valider la compilation ciblée, la marche, les articulations, la synchronisation des onglets et la pluie sur une scène réelle. Les temps GPU précis par passe sur les backends qui ne les fournissent pas, l’intégration GPU de la pluie et de Z-Atmosphere, ainsi que l’audit final de parité V17/V18 restent à réaliser.
