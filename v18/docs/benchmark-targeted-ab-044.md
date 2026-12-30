# Comparaison courte des backends WARP V18.044

Dans **Outils → Laboratoire**, choisir la branche
`codex/v18-backend-adaptation`, actualiser le catalogue et sélectionner
**Comparaison courte des backends · V18.044**. Le scénario est compatible avec
les exécutables V18.042 et ultérieurs qui disposent du lanceur de scénarios.

La campagne est limitée à 12 minutes par défaut. Elle teste DX11 Raster,
Vulkan et LumaTrace à 1280 × 720 sur deux vues disponibles, avec et sans
Z-Escargot. Compute est testé à 640 × 360. Chaque bloc sépare un premier
rendu à basse résolution des mesures stabilisées. Le premier rendu peut
bénéficier des caches du pilote ou du disque. Une vérification physique
commande les articulations de la verrière et contrôle les déplacements
d’ouverture et de fermeture.

## Comparer deux exécutables

Le laboratoire utilise l’exécutable courant. Pour une comparaison entre
révisions, définir `CSE_WARP_BASELINE_EXE` vers l’ancien exécutable avant
de démarrer WARP. Garder les deux distributions complètes dans des dossiers
distincts, avec leurs DLL, shaders et ressources associés. Sans cette
variable, seule la nouvelle version est mesurée.

Le script peut aussi être lancé directement sous Windows PowerShell 5.1.

```powershell
powershell.exe -NoProfile -File .\v18\tools\scenarios\warp-v18-044-targeted-ab.ps1 `
  -Executable 'C:\WARP\candidate\warp.exe' `
  -BaselineExecutable 'C:\WARP\reference\warp.exe' `
  -Scene 'C:\WARP\scene' -Output 'C:\WARP\bench-court' `
  -CancelFile 'C:\WARP\annuler.flag'
```

Adapter les chemins aux distributions présentes. Utiliser un dossier de
sortie neuf et un fichier d’annulation absent au démarrage. Créer ce dernier
pour interrompre la campagne. Les paramètres `-Rounds` et `-MaxMinutes`
permettent de régler la durée. `-SaveImages` conserve une image par cas et
augmente les écritures disque.

## Résultats

- `render-summary.csv` contient les temps médians et les percentiles 95 par cas.
- `comparisons.csv` et `comparison-summary.csv` comparent les paires valides.
  Un gain positif indique une réduction du temps de rendu. Le seuil de 5 %
  est indiqué pour chaque paire et pour la médiane des gains appariés.
- `functions.csv` contient les temps de fonctions disponibles. Les mesures CPU
  et GPU peuvent se chevaucher.
- `physics-validation.csv` vérifie les mouvements mesurés.
- `runs.csv`, `campaign-summary.json`, `scene-info.json` et `raw/` conservent
  les statuts, empreintes et rapports. Une campagne interrompue garde les
  résultats déjà recueillis.

Les temps du worker incluent la lecture des pixels vers l’hôte. Vérifier les
statuts et la couverture avant de conclure à un gain. Avec `-SaveImages`,
les empreintes indiquent uniquement une égalité binaire des PNG.
