# Feuille de route WARP 18

Décisions de développement au 30 décembre 2026. La référence de départ est la branche `codex/v18-backend-adaptation`, dont le moteur indique 18.048. Les chantiers ci-dessous restent à développer ou à compléter.

## LumaTrace 3 et outils partagés

La V18.065 partage les contrats temporels et la mémorisation exacte de
visibilité utilisés par LT2.5. Le module temporel R002 expose aussi les
caches exacts et les règles de validité des surfaces et des zones.
Les régions de mouvement restent expérimentales. Le futur backend LT3 reste à concevoir et à
valider. Prévoir des adaptateurs de profondeur, de mouvement, de visibilité et
de présentation, puis comparer interpolation et extrapolation causale.
Mesurer séparément la cadence réelle, la cadence présentée et la latence.
Voir [les optimisations V18.064](optimisations-et-lt3-064.md) et [les outils V18.065](temporal-tools-065.md).

## Atmosphère

Faire évoluer Z-Atmosphere vers une atmosphère volumétrique complète. La passe actuelle ajoute principalement un grain lumineux discret sur les chemins GPU compatibles.

- Ajouter la brume en fonction de la distance et de la hauteur, ainsi que l’extinction de la lumière.
- Calculer la diffusion du soleil et des lumières locales pour rendre visibles les faisceaux de la verrière et des lampadaires.
- Faire varier la densité et la diffusion avec l’heure et les conditions atmosphériques, avec des réglages de scène et des commandes dans l’interface.
- Tenir compte de la profondeur et des ombres pour limiter la diffusion derrière les surfaces opaques. Définir le comportement à proximité des volumes et en scène sous-marine.
- Prévoir les chemins DX11, Vulkan et LumaTrace. Documenter les capacités et les éventuels replis de chaque backend.

Valider sur les mêmes vues de la place, de la verrière et des géodes, de jour et de nuit. Vérifier les transitions et la stabilité pendant les déplacements de caméra.

## SSR et Genesys · V18.051

Le SSR est disponible en option sur DX11 et LumaTrace. Il utilise la profondeur
et la couleur de l’image. Les objets hors écran restent absents. Le masque
de rugosité par matériau et la stabilité temporelle restent à étudier.

GEN10 et GEN17 sont comparables dans Laboratoire. La variante GEN17 à faces
préparées est expérimentale. Vérifier la parité des images, les débordements
et les temps de visibilité sur la HD620 avant une éventuelle promotion.
Voir [le protocole](optics-genesis-051.md).

## Reflets avec Z-Escargot

### V18.051

La sélection privilégie une part des faces extérieures des géodes comme
sources et réserve des emplacements pour leurs faces réfléchissantes autorisées.
La visibilité, les limites de l’atlas et le budget restent appliqués. DX11
adapte son plafond aux mesures CPU/GPU disponibles. Vulkan conserve 120 000.
Le rendu des deux géodes, les vues lointaines obliques et le coût HD620 restent
à vérifier. Voir [le protocole](z-escargot-geodes-051.md).


Enrichir Z-Escargot et ZE2 pour les miroirs, les vitres, les métaux et l’eau. Les priorités visuelles sont la continuité des reflets, leur stabilité en mouvement et la restitution des objets éloignés.

- Conserver les réglages par objet et distinguer les surfaces qui reçoivent un reflet des objets visibles dans celui-ci.
- Examiner la transparence et les réflexions sur les matériaux de la scène, notamment la piscine et les géodes.
- Comparer les mêmes vues et trajectoires avec Z-Escargot activé puis désactivé. Relever les défauts de scintillement, de géométrie et de couleur.

### Z-Reflect

Conserver Z-Reflect comme option expérimentale, désactivée par défaut. Son chemin actuel utilise des vues secondaires depuis une caméra réfléchie pour des surfaces planes et rend la géométrie opaque sans récursion. Dans l’interface V18, Z-Reflect est disponible sur LumaTrace lorsque Z-Escargot est désactivé. Toute évolution de ce chemin devra tenir compte du coût des rendus secondaires.

## Scripts de scène

Étendre les commandes de scène et les associer à des événements, des boutons, des horaires et des interactions. La verrière servira de premier cas de référence avec ouverture, fermeture et butées.

## Physique

Étendre la physique existante et le contrôleur de déplacement. Étudier les corps rigides, les masses, la gravité, les frottements et les interactions entre objets, en conservant les articulations de la verrière.

## Grandes scènes

Prévoir le chargement et le déchargement progressifs des parties de scène et de leurs ressources pendant la navigation. Définir la persistance des objets modifiés et le comportement des collisions et des scripts lors des chargements.

## Validation

Prévoir des contrôles ciblés des contrats et des réglages, puis des comparaisons visuelles sur la scène de référence. Les essais GPU et les mesures sur le matériel cible restent à réaliser lors de la mise en œuvre de chaque chantier.

## État de la mise en œuvre en V18.049

### Atmosphère

Une brume de hauteur optionnelle est reliée aux réglages du visualiseur et aux
backends DX11, Vulkan et LumaTrace lorsque leur composition GPU est disponible.
Elle utilise quatre échantillons le long du rayon, la profondeur de scène et une
distance maximale de 240 m. La densité, la hauteur de référence et la décroissance
sont réglables. Le soleil tient compte de la carte d’ombres disponible et jusqu’à
quatre lumières locales contribuent à la diffusion. Les ombres des lumières
locales et la diffusion multiple restent à développer. La brume est désactivée
sous l’eau et par défaut. Le grain historique et la pluie gardent leurs réglages.

Comparer les vues de jour, de nuit et sous la verrière. Vérifier la stabilité en
déplacement et les diagnostics `z_atmosphere.fog_applied`. Le rendu sur GPU
physique reste à valider.

### Reflets

Z-Escargot conserve ses politiques par objet. Le visualiseur laisse Z-Reflect
désactivé par défaut. Le scénario de comparaison mesure les deux vues avec et sans
Z-Escargot. Utiliser l’enregistrement PNG local pour contrôler visuellement les
miroirs, la piscine et les géodes. Les vérifications de continuité temporelle et
des reflets lointains restent à effectuer sur les GPU cibles.

### Scripts de scène

Une extension de scène `warp.scene-script` version `1.0` permet de piloter les
articulations prismatiques par démarrage, touche, bouton, heure ou butée. Les
actions `set` et `toggle` ciblent une instance et une partie. Les heures
suivent le chemin le plus court autour de minuit. Les touches Z, Q, S, D et R
restent réservées à la navigation et à la sélection. Les règles invalides sont
signalées dans le panneau physique. Les actions sont limitées à 256 règles par
extension.

Exemple à adapter aux identifiants de la scène

```json
{
  "id": "warp.scene-script",
  "version": "1.0",
  "data": {
    "rules": [
      {"on":"key","key":"O","action":"toggle","instance":"verriere","part":"panneau"},
      {"on":"hour","hour":18,"action":"set","value":0,"instance":"verriere","part":"panneau"},
      {"on":"button","button":"Ouvrir","action":"set","value":1,"instance":"verriere","part":"panneau"},
      {"on":"limit","sourceInstance":"verriere","sourcePart":"panneau","limit":"minimum",
       "action":"set","value":0,"instance":"verriere","part":"panneau"}
    ]
  }
}
```

La valeur 0 vise la limite maximale du rail et 1 sa limite minimale, comme les
commandes existantes de la verrière. Le script est déclaratif et n’exécute pas de
code fourni par la scène.

### Physique

L’extension d’instance `warp.rigid-body` version `1.0` prend en charge les
sphères dynamiques ou statiques et les plans statiques. Les corps doivent être
des instances racines. Les dimensions, la normale du plan et les vitesses sont
exprimées en coordonnées du monde. La masse, la gravité, la restitution, le
frottement et la rotation sont pris en compte. Les corps au repos sont mis en
sommeil. Les articulations de la verrière gardent leur fonctionnement.

Exemple de données pour une instance dynamique

```json
{"shape":"sphere","mode":"dynamic","radiusMeters":0.5,"massKg":2,
 "restitution":0.1,"friction":0.5,"velocity":[0,0,0],"angularVelocity":[0,0,0]}
```

Pour un sol, utiliser `{"shape":"plane","mode":"static","normal":[0,1,0]}`.
Le plan passe par la translation de l’instance. Les collisions sont discrètes.
Les boîtes orientées, les maillages de collision et les collisions continues
restent à développer.

### Grandes scènes

Le chargement progressif de cellules et leur déchargement restent à intégrer au
visualiseur. Le contrat à préserver est la durée de vie des ressources de chaque
image déjà soumise. Prévoir des cellules indépendantes avec identifiants stables,
une zone de chargement et une zone de déchargement plus large. Publier les
ressources validées sur le fil propriétaire de la scène. Les images en vol
conservent leurs ressources jusqu’à leur libération. Enregistrer les
transformations et états des scripts des objets modifiés avant le déchargement,
puis les restaurer au chargement. Valider le débit disque, la mémoire résidente,
les temps de publication et les collisions lors des franchissements de cellule.

## Reflets et effets de surface · suivi V18.054

- Z-Escargot ciblé sur les faces des géodes et les miroirs polis. Corrections
  préparées pour les identités V18, le suivi des sources et la résolution des
  miroirs principaux. Validation visuelle et coût GPU à mesurer.
- SSR sélectif et sondes locales en complément de Z-Escargot. Coordination
  disponible dans V18.053. Vérifier les transitions et les objets hors écran.
- Filtrage temporel du SSR disponible à l’arrêt. Étudier une reprojection
  pendant le déplacement et mesurer les erreurs aux disocclusions.
- Bloom HDR et occlusion ambiante disponibles en option. Valider leur coût et
  leur composition sur la HD620.
- Textures des fresques protégées à la résolution de la source sur DX11.
  Vérifier les mipmaps, l’anisotropie et le rendu dans les reflets.
- Réduire les recherches sur les surfaces rugueuses et les objets invisibles.
  Mesurer chaque fonction avec les parcours de référence.
- Conserver la physique spécialisée de la verrière. Étudier les contacts
  complexes et les objets rapides si un besoin concret apparaît.
- Comparer chaque évolution à la référence WARP sur la HD620, en qualité,
  temps CPU et GPU et mémoire. Le scénario `mirrors-054` prépare la comparaison
  des reflets. Aucun gain chiffré n’a encore été validé.

## Reflets et effets de surface · V18.055

- Le rendu mixte est disponible dans les réglages DX11 et LumaTrace avec
  « Appliquer le rendu mixte ». Chaque option reste réglable séparément.
- Z-Escargot privilégie l’eau, les miroirs et les métaux lisses autorisés.
  Les surfaces planes principales utilisent la résolution élevée lorsque leur
  empreinte le justifie. Les géodes restent soumises aux limites de sélection.
- SSR complète les pixels sans résultat Z-Escargot. Les sondes locales
  remplissent les zones que SSR ne couvre pas. Les poids sont appliqués une
  seule fois à la couleur d’origine.
- L’historique SSR est reprojeté lors des petits déplacements de caméra. La
  profondeur, la normale et la rugosité rejettent les disocclusions. Les
  changements de scène, d’éclairage, de projection ou de sondes invalident
  l’historique. La pluie et les nuages animés le désactivent.
- SSAO agit sur la part ambiante estimée avant les réflexions. Le bloom
  utilise la radiance HDR opaque et se compose en dernier.
- Le scénario `mixed-effects-055` compare les effets séparés, combinés et
  en mouvement sur les miroirs et la piscine. Les compteurs de l’eau
  indiquent la présence de candidats et de récepteurs sélectionnés.

La qualité, les temps GPU et la mémoire restent à vérifier sur la HD620.
Le contrôle des sources ne remplace pas un essai du rendu.
