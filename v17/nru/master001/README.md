# WARP CPU • Préparation des sources NoRender

Ce programme autonome utilise l’intégrateur CPU PBR + GI de WARP. Il conserve les trois images linéaires avant conversion d’affichage, débruitage et lissage des contours. Le chemin interactif garde son intégrateur et ses réglages habituels.

## Comparer la piscine

Extraire le paquet Windows avec son dossier benchmark-civic. Exécuter COMPARER_PISCINE.bat. Dans le nouveau dossier Piscine, ouvrir les PNG pour comparer, puis utiliser les PFM pour le traitement HDR. Les calculs CPU peuvent être longs.

Le profil capture-piscine reprend la pose affichée sur la capture de V17.650, avec les arrondis du HUD. Position (19,597 m, 3,300 m, −19,768 m), cap 229,5°, inclinaison 0,4°, champ horizontal 70°. L’heure vient de la scène. Ce point diffère du point initial de la caméra prédéfinie v7_pool_fresco.

| Sortie | Empreinte de texture au premier impact | Éclairage du ciel |
|---|---|---|
| reference | Standard | Rebonds et appoint hémisphérique historique |
| detail | Demi-largeur dès 16 échantillons | Identique à reference |
| master | Identique à detail | Rebonds seuls pour la contribution du ciel |

La demi-largeur privilégie un niveau de mipmap plus fin pour les rayons primaires sur les surfaces qui utilisent cette empreinte. Les rayons secondaires gardent le comportement initial. Vérifier le scintillement des textures obliques. L'appoint historique dépend de l'orientation de la normale, sans mesurer la visibilité du ciel. Le retirer peut améliorer le contraste des zones protégées mais peut aussi sous-exposer les intérieurs lorsque la profondeur des chemins est limitée. Le nom master identifie une variante expérimentale.

Les images PFM sont en RVB linéaire float32, rangées du bas vers le haut et divisées par le nombre d’échantillons. Elles conservent les hautes lumières. Ce sont des images de caméra déjà éclairées. Leur contenu ne remplace ni l’albédo ni l’atlas canonique. Pour éviter de figer les reflets dans une texture de surface, séparer ultérieurement les contributions dépendant de la vue.

## Options

```text
nru_cpu_master benchmark-civic/scene.json Piscine 400 272 32 capture-piscine 1024
```

Arguments dans l’ordre — manifeste, nouveau dossier, largeur, hauteur, échantillons par pixel, identifiant caméra, résolution limite des textures. Les trois variantes sont calculées successivement avec les mêmes graines et 8 rebonds. Le budget de l’intégrateur est limité à 8 294 400 pixels et 4 096 échantillons par pixel. Le plafond de chaque axe est 3 840 pixels. Aucun export direct 16K. Ne pas confondre le nombre d’échantillons de la vue avec la résolution des textures.

Compiler la cible CMake nru_cpu_master dans le projet v17. Le workflow lance un contrôle Linux de 400 × 272 à 32 échantillons par pixel et un essai Windows de 64 × 48 à 4 échantillons par pixel.
