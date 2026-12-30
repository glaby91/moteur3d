# SSR et Genesys · V18.051

## SSR

Le réglage **Modules → Optique et LumaTrace → SSR** active une passe
plein écran sur DX11 et LumaTrace sous Windows. Il est exclusif de Z-Escargot
et de Z-Reflect. Vulkan et les backends CPU/Compute ne proposent pas cette
passe. L’option est désactivée par défaut.

Le module `m3d_ssr_d3d11.h` gère les ressources et la passe. Le shader
`m3d_ssr_shader.h` reconstruit les positions et les normales à partir de la
profondeur primaire, puis recherche une intersection dans cette profondeur.
Il échantillonne la couleur de la même image. La recherche est limitée à
20 pas et trois raffinements. Les bords de l’image et les écarts de profondeur
atténuent le résultat. Le passage MSAA utilise la profondeur des échantillons
et la couleur résolue.

Les objets hors écran ou cachés derrière une surface ne sont pas disponibles.
Les normales sont géométriques et la pondération de Fresnel est commune aux
surfaces. Il manque un masque de rugosité par matériau et une stabilisation
temporelle. Les reflets peuvent disparaître pendant le mouvement. Les résultats
visuels et le coût sur HD620 restent à mesurer.

## Genesys

Le chemin expérimental LumaTrace calcule une profondeur et un identifiant
de primitive par échantillon avant l’éclairage. Il ne remplace pas le moteur
de rendu courant. La géométrie transparente et les flux d’instances non pris
en charge ne font pas partie de cette expérience. En cas de dépassement des
réserves, le chemin de réparation existant reste utilisé.

Le banc compare les variantes suivantes sur les mêmes vues.

| Variante | Mode | Travail |
| --- | --- | --- |
| GEN10 | 4, compact | Projection puis relecture des primitives retenues |
| GEN17 | 28, tilehybrid | Projection par groupe, listes par tuile, choix entre traitement par pixel et atomiques partagées |
| GEN17 préparé | 29, tilehybridprepared | Prépare les équations des faces des tuiles peu chargées une fois par groupe |

Le mode 29 garde le chemin des tuiles denses et la réparation de débordement.
Le seuil de huit faces vient du mode 28. Les calculs de profondeur et les règles
de départage sont conservés. Le gain et la parité restent à vérifier.
Le code de la variante est dans `m3d_genesis017_tile_prepared.h`.

## Mesurer

Dans Laboratoire, sélectionner **Genesys GEN10 et GEN17** ou
**Géodes et Z-Escargot**. Les scripts sont vérifiés par leur SHA-256 dans
le catalogue. Chaque campagne prévoit 12 minutes et autorise 25 % de marge.
Les résultats sont conservés dans le dossier de sortie.

Pour comparer le SSR à Z-Escargot depuis PowerShell, lancer le script du
catalogue avec `-Comparison ssr`. Les paramètres `-Executable`, `-Scene`,
`-Output` et `-CancelFile` sont obligatoires. Ajouter `-SaveImages` pour
conserver une image par vue et par passage. `-Backend all` utilise DX11 et
LumaTrace dans ce mode. Le budget Z-Escargot est fixé à 120 000 pour isoler
la comparaison. `-AdaptiveBudget` réactive les variations du plafond.
`gpu_delta_ms` indique le temps GPU total du candidat moins celui de
Z-Escargot quand les horodatages sont disponibles. Ce n’est pas le temps de
la seule passe SSR.

Le banc Genesys exporte les temps du rendu et de visibilité disponibles,
les débordements et l’empreinte de la dernière image de chaque vue.
Une empreinte différente signale un écart à examiner. La comparaison d’une
seule image par vue ne garantit pas la parité de toutes les images.
