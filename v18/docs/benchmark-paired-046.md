# Comparaison équilibrée des backends 046

Le script exécute deux paires dans l’ordre référence, candidat, candidat,
référence pour chaque backend. Il utilise deux vues, avec et sans Z-Escargot,
à 1280 × 720. Les temps de travail incluent la lecture des pixels vers l’hôte.
Le profil rapide prévoit 12 minutes et autorise 25 % de marge, soit 15 minutes
au maximum. Le profil détaillé prévoit 30 minutes et 25 % de marge par défaut.

## Lancement

Depuis le dépôt, avec un exécutable V18.050 et une scène installée

~~~powershell
powershell.exe -NoProfile -File .\v18\tools\scenarios\warp-v18-046-backend-paired.ps1 `
  -Executable 'C:\WARP\CSE_WARP.exe' -Scene 'C:\WARP\scene' `
  -Output 'C:\WARP\bench-046' -CancelFile 'C:\WARP\annuler.flag'
~~~

Le dossier de sortie doit être neuf. Créer le fichier d’annulation pour
interrompre la campagne. Ajouter -SaveImages pour garder les PNG locaux.

| Expérience | Backends par défaut | Variation |
| --- | --- | --- |
| packed_inputs | LumaTrace et Vulkan | Préparation des lumières et des données de parité Vulkan |
| light_pack | LumaTrace et Vulkan | Préparation des lumières uniquement |
| vk_parity | Vulkan | Réutilisation des tableaux CPU de parité |
| zero_light | LumaTrace et DX11 | Rejet des lumières nulles dans le shader |
| lt_no_prepass | LumaTrace | Suppression expérimentale de la prépasse principale |
| lt_depth_equal | LumaTrace | Test de profondeur égale sur les instances admissibles |
| vk_upload | Vulkan | Réutilisation de l’envoi de parité si les octets sont identiques |

Choisir une expérience avec -Experiment light_pack. Le paramètre -Backend
permet de limiter la campagne aux backends compatibles. Ajouter -Rounds 2
pour deux cycles lorsque le budget le permet.

## Lire les résultats

- runs.csv indique les processus, leurs statuts et les marqueurs observés.
- comparisons.csv contient les paires et balanced-comparisons.csv les cycles
  ABBA complets. Le gain est calculé à partir de la moyenne des deux médianes
  de chaque variante.
- activation_verified indique qu’un marqueur pertinent a été observé dans le
  processus candidat. Il ne prouve pas l’activation à chaque image.
- functions.csv contient les mesures instrumentées disponibles.
- campaign-summary.json indique la raison de l’arrêt et les essais terminés.

Une variante sans marqueur ne reçoit pas de gain publié. Les images doivent
être inspectées sur la machine cible. Une égalité de fichiers PNG ne couvre
que les captures enregistrées. Les profils GPU peuvent être absents selon le
backend et le pilote. Un résultat partiel ne vaut pas validation complète.
