# NRU dans WARP V18

NRU apparaît dans le sélecteur avec son entrée désactivée. Le lancement
par l’interface et par `--backend nru` reste bloqué. Aucun changement de
backend automatique n’est effectué.

## Périmètre du module

`nru_reference` fournit un module dynamique séparé qui implémente le contrat
C V18. Il ne charge aucun moteur V17 et ne dépend ni de Blender, ni de Python,
ni de Qt, ni d’un SDK graphique à l’exécution. Le compositeur CPU lit des
points locaux précalculés, applique les transformations d’instance et les
normales, projette des disques et utilise un tampon de profondeur. Il accepte
les lumières directionnelles, ponctuelles et les spots avec un éclairage
approché. Les mises à jour de transformation ne rechargent pas les points.

Il s’agit d’un compositeur de référence. Les ombres, réflexions, réfraction,
transparence physique, anticrénelage complet et illumination globale restent
à développer. Les options non prises en charge signalent un repli de fonction
dans le résultat. Le module ne propose pas de présentation GPU native.

## Ressources et association

L’outil `v18/tools/export_nru038_bank.py` convertit les masters EXR NRU038
en une banque dérivée. Il nécessite Python 3.11 ou ultérieur, NumPy et
OpenEXR. Il vérifie les empreintes des tuiles et conserve les données EXR
originales intactes. Blender sert à produire les masters en amont.

La conversion exige une liste JSON d’associations validées pour la scène V18.
Chaque entrée contient `item_id`, `master` (identifiant SHA-256 du
master) et `mesh_from_master` (matrice affine de 16 valeurs en ordre colonne).
La matrice convertit les coordonnées du master vers celles du mesh local
V18. Les identifiants doivent correspondre aux draw items du contrat V18.
Le module refuse la scène si un élément ne possède pas d’association.
Aucune correspondance automatique par nom ou proximité n’est supposée.

```sh
python v18/tools/export_nru038_bank.py --bank /chemin/masters --bindings /chemin/bindings.json --out /chemin/scene.wnru --step 8
```

Le chemin de la banque est fourni au module par `CSE_WARP_NRU_BANK`.
Le sélecteur reste désactivé même si cette variable est renseignée.
Le format dérivé WNRU038 v1 est en little endian. Il contient un en-tête,
les plages de points par master, les associations par item et les points
float32 de position, normale, couleur, rugosité, métallité et rayon.
La banque de référence est limitée à 2 Gio. Elle est chargée en mémoire
au début de la scène. Un système de chargement progressif reste à prévoir.

## Validation

Un test de référence est déclaré sous `warp_v18_nru_reference_test`.
Il couvre une projection simple, une transformation invalide et l’annulation.
Les tests et la compilation n’ont pas été exécutés lors de l’intégration.
Aucune banque de scène complète n’est livrée. Avant activation, vérifier
les associations réelles, la parité visuelle, les coûts mémoire et les
temps de rendu sur le matériel cible.
