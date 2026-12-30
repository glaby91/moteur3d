# Objets physiques déclarés par le script de scène

WARP lit le registre `actors` de l’extension `warp.scene-script` version 1.0.
Chaque entrée nomme une instance existante et son type. La fenêtre Moteur
physique affiche les objets chargés, leurs axes, leurs paramètres et leur état.
Les identifiants sont propres à la scène. Aucun nom de sculpture ou de porte
n’est inscrit dans le moteur.

```json
{
  "id": "warp.scene-script",
  "version": "1.0",
  "requires": [],
  "data": {
    "actors": [
      {
        "type": "rotation",
        "instance": "objet.1",
        "axisLocal": [0, 1, 0],
        "amplitudeDegrees": 8,
        "periodSeconds": 48,
        "phaseDegrees": 0,
        "control": "Lecture"
      },
      {
        "type": "prismatic",
        "instance": "porte.1",
        "part": "panneau",
        "axisLocal": [1, 0, 0],
        "limitsMeters": [0, 3]
      },
      {
        "type": "rigid",
        "instance": "balle.1",
        "mode": "dynamic",
        "shape": "sphere",
        "radiusMeters": 0.2,
        "massKg": 1
      }
    ],
    "rules": [
      {
        "on": "button",
        "button": "Porte",
        "instance": "porte.1",
        "part": "panneau",
        "action": "set",
        "value": 1
      }
    ]
  }
}
```

Le type `rotation` commande la transformation locale de l’instance. L’écart
angulaire vaut A × (sin(2πt/P + φ) − sin φ) / (1 + |sin φ|). La pose du fichier
est la pose à t = 0 et |écart| reste inférieur ou égal à A. Le bouton nommé dans
`control` met en pause ou reprend toutes les rotations de ce groupe. Les axes
sont exprimés dans le repère local de la pose de repos.

Le type `prismatic` commande une pièce de l’instance. Son identifiant doit
exister dans l’asset. Les bornes contiennent zéro. Les règles existantes
acceptent aussi les déclencheurs par touche, heure et butée.

Le type `rigid` accepte les modes `dynamic` et `static`, ainsi que les formes
`sphere` et `plane`. Les corps rigides doivent être des instances racines.
Un plan utilise `normal`. Les propriétés facultatives comprennent
`velocity`, `angularVelocity`, `restitution` et `friction`.

Un registre présent, même vide, fait autorité. Les anciennes scènes sans registre
conservent la découverte des articulations et corps des extensions historiques.
Leur ancienne commande O reste disponible. Un registre explicite utilise les
commandes déclarées par le script. Les entrées invalides sont signalées dans la
fenêtre de physique. Le nombre d’entrées est limité à 4096.

## Trois sculptures

Le dossier `v18/samples/kinetic-sculptures` contient les ressources, les
transformations et les 60 pistes de rotation des trois sculptures. Le script
`source/merge_into_warp18.py` produit une nouvelle copie de la scène en
préservant les anciennes règles et en migrant les articulations historiques
dans le registre. Il vérifie les empreintes des ressources et refuse d’écraser
une destination existante.

```bash
python v18/samples/kinetic-sculptures/source/merge_into_warp18.py \
  --scene-dir CHEMIN_SCENE_18_001 --output CHEMIN_NOUVELLE_SCENE
```

Les emplacements ont été vérifiés sur la scène officielle SCENE-18.001 par neuf
mesures du sol par socle et un contrôle conservateur des obstacles dans un
rayon de 2,5 m. SCENE-18.002 publie les trois sculptures dans la scène.
Le mouvement est cinématique. La résistance des pièces et les couples des
moteurs demandent une étude de fabrication.

## Mise à jour de la scène

Le moteur 18.056 conserve la scène lors de la mise à jour des fichiers de
l’application. Au premier démarrage, `Update-WarpScene.ps1` compare le verrou
`scene-lock.json` au manifeste local. Il vérifie l’archive et les ressources,
puis remplace la scène dans un dossier de préparation. L’ancienne scène reste
disponible dans un dossier `scene-backup-…`. En cas d’échec, la scène existante
est conservée. Le journal est écrit dans `scene-update.log`.
Les versions de scène plus récentes sont conservées et les identités inconnues
ne sont pas remplacées.

## Miroirs

Une surface marquée `opticalMirror` avec forte métallicité, faible rugosité et
faible transmission conserve sa réponse métallique dans la préparation du
matériau raster. Cela évite de donner à la lumière diffuse et à son ombre le
poids d’un matériau mat. Le correctif vise le halo observé avec les ombres.
Le rendu DX11 sur le matériel cible reste à contrôler avec les ombres activées
et désactivées. Les matériaux transparents ordinaires gardent leur traitement.
