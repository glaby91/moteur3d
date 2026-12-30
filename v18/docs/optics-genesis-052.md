# WARP 18.052

## Visibilité GENESIS

GEN17 TileHybrid (mode 28) reste la référence. GEN19 (mode 30,
`tilehybridpruned`) est une variante facultative. Les tuiles vides restent
dans leur état initial et les tuiles contenant une seule face calculent
les équations de ses arêtes une fois par groupe de threads. Les tuiles
denses et les débordements utilisent les chemins existants.

Le banc de Laboratoire **Genesys GEN17 et GEN19** utilise un ordre ABBA
sur les mêmes vues. Il exporte les temps disponibles, les débordements
et l’empreinte de la dernière image de chaque vue. Une empreinte identique
ne démontre pas la parité de toutes les images. Les tests de parité de
profondeur et de propriétaire sont prévus sur D3D11 WARP.

## Reflets SSR

Le passage SSR de DX11 et LumaTrace reçoit un tampon des matériaux opaques.
La rugosité et la réflectance sont issues des mêmes données que le rendu
principal. Les surfaces rugueuses ne reçoivent plus de reflet net au-delà
du seuil de rugosité choisi. Les seuils 0,18 et 0,60 sont des réglages
initiaux à vérifier sur la scène. Les surfaces transparentes ne remplissent
pas ce tampon. Le SSR reste limité aux éléments visibles à l’écran et
n’est pas disponible sur Vulkan dans cette révision.

## Ombres

La carte fine et la carte globale sont communes aux moteurs DX11 et Vulkan.
La transition vers une carte globale plus grossière est une piste pour
la perte de netteté signalée au-delà de la géode. La cause reste à confirmer.

Le scénario **Ombres et SSR** conserve les mêmes vues et heures. Il compare
les ombres désactivées et activées, puis le SSR sur DX11 et LumaTrace.
Trois passages supplémentaires de jour utilisent une profondeur 32 bits,
la carte fine seule, puis un filtre plus net sur la carte globale. Dans
l’essai avec la carte fine seule les ombres peuvent disparaître hors de
cette carte. Le filtre plus net est une option expérimentale activée par
`CSE_WARP_SHADOW_SHARP_GLOBAL_052=1`. Il peut accentuer les contours en
escalier et ne restitue pas les détails absents de la carte globale. Le
rendu normal conserve le filtre précédent.

Les images restent locales. Les dossiers par moteur et par profil contiennent
les images, les journaux et les rapports. `runs.csv` indique le pas des cartes
lorsque le moteur l’a enregistré. `views.csv` donne les images et les temps
de chaque vue. L’option `-NoImages` supprime les PNG du scénario.

## Validation

Les tests et les bancs sont préparés. Cette révision n’a pas été compilée
ni exécutée. La parité GPU, les temps et le résultat visuel restent à mesurer
sur Windows.
