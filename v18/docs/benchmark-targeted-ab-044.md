# Comparaison ciblée des backends WARP · scénario 044

Dans **Laboratoire**, cocher **Exécuter un scénario PowerShell en ligne**,
choisir `codex/v18-backend-adaptation`, actualiser le catalogue et sélectionner
**Comparaison courte des backends · V18.049**. Le catalogue et le script sont
résolus sur le même commit. Le lanceur vérifie l’empreinte SHA-256 du script.

Le scénario prévoit 12 minutes et 25 % de marge, soit 15 minutes au maximum.
Le premier passage couvre DX11 Raster, Vulkan, LumaTrace et Compute avant
la vérification physique et les tours supplémentaires. Le rendu GPU utilise
1280 × 720 sur deux vues disponibles, avec et sans Z-Escargot. Compute utilise
640 × 360. Un premier rendu par processus est distingué des mesures stabilisées.
Les caches du pilote et du disque peuvent déjà être chauds.

## Comparer deux exécutables

Sans référence, seule la nouvelle version est mesurée. Pour comparer deux
révisions, définir `CSE_WARP_BASELINE_EXE` vers l’ancien exécutable avant de
démarrer WARP, ou utiliser `-BaselineExecutable` en ligne de commande.
Conserver les distributions complètes dans des dossiers distincts.

Depuis la racine du dépôt, sous Windows PowerShell 5.1.

```powershell
powershell.exe -NoProfile -File .\v18\tools\scenarios\warp-v18-044-targeted-ab.ps1 `
  -Executable 'C:\WARP\candidate\CSE_WARP.exe' `
  -BaselineExecutable 'C:\WARP\reference\CSE_WARP.exe' `
  -Scene 'C:\WARP\scene' -Output 'C:\WARP\bench-044' `
  -CancelFile 'C:\WARP\annuler.flag'
```

Utiliser un dossier de sortie neuf et un fichier d’annulation absent au
démarrage. Créer ce dernier pour demander l’annulation. `-Rounds`,
`-MaxMinutes` et `-OverrunPercent` règlent le budget. `-SaveImages` conserve
des PNG locaux et augmente les écritures disque.

## Résultats

- `render-summary.csv` contient les temps médians et les percentiles 95 par cas.
- `comparisons.csv` et `comparison-summary.csv` contiennent les paires valides
  si une référence est fournie. Un gain positif indique un temps réduit.
- `functions.csv` contient les mesures instrumentées disponibles.
- `physics-validation.csv` vérifie les mouvements de la verrière lorsqu’ils
  ont pu être mesurés.
- `runs.csv`, `campaign-summary.json`, `scene-info.json` et `raw/` conservent
  les statuts, empreintes et rapports disponibles.

Le code 2 indique une annulation, 4 des essais en échec et 6 une limite de
temps avant la fin du premier passage. Si le premier passage est terminé,
une limite sur les essais complémentaires peut donner le code 0 avec
`stop_reason=optional_budget`. Vérifier les statuts et la couverture avant
de conclure à un gain. Les temps incluent la lecture des pixels vers l’hôte.
