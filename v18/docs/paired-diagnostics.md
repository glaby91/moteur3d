# Comparaisons avant/après

Le script `.github/scripts/warp_cpu_pipeline_ab.py` lance un processus par
version et par cas. Il compare le parcours moyen, puis coupe séparément la
physique, les optiques et les ombres. Il accepte les backends DX11, Vulkan
et LumaTrace. Les versions doivent être deux installations complètes de WARP.

```powershell
python .github/scripts/warp_cpu_pipeline_ab.py `
  --before "C:\\WARP-071\\CSE_WARP.exe" --after "C:\\WARP-072\\CSE_WARP.exe" `
  --scene "C:\\WARP-scene\\scene" --output "C:\\WARP-results-072" `
  --width 1280 --height 720 --seconds 60 --case-timeout 300 --budget 3600
```

Le script ne force le pilote logiciel que si `--software-dx11` est fourni.
Sur la machine cible, vérifier le GPU réellement utilisé dans WARP et conserver
son pilote et les réglages. Le script ne confirme pas à lui seul l’adaptateur
sélectionné. Les journaux, les temps CPU/GPU, les nombres d’images et les
comparaisons sont écrits dans le dossier de sortie. Le GPU peut ne pas fournir
de mesure. Les comparaisons excluent les arrêts forcés après rapport, les
échantillons trop petits et les empreintes d’image fixes différentes. Les valeurs
observées restent disponibles pour le diagnostic. Une empreinte fixe identique
ne garantit pas l’identité de toutes les images du parcours.

Le workflow GitHub de diagnostic utilise explicitement le pilote logiciel DX11.
Il ne mesure pas les performances d’une carte physique. Vulkan peut être
indisponible sur le runner. Lancer les campagnes graphiques sur la machine cible
pour vérifier la qualité, les percentiles et les objectifs en millisecondes.
