# Feuille de route WARP 18

Décisions de développement au 30 décembre 2026. La référence de départ est la branche `codex/v18-backend-adaptation`, dont le moteur indique 18.048. Les chantiers ci-dessous restent à développer ou à compléter.

## Atmosphère

Faire évoluer Z-Atmosphere vers une atmosphère volumétrique complète. La passe actuelle ajoute principalement un grain lumineux discret sur les chemins GPU compatibles.

- Ajouter la brume en fonction de la distance et de la hauteur, ainsi que l’extinction de la lumière.
- Calculer la diffusion du soleil et des lumières locales pour rendre visibles les faisceaux de la verrière et des lampadaires.
- Faire varier la densité et la diffusion avec l’heure et les conditions atmosphériques, avec des réglages de scène et des commandes dans l’interface.
- Tenir compte de la profondeur et des ombres pour limiter la diffusion derrière les surfaces opaques. Définir le comportement à proximité des volumes et en scène sous-marine.
- Prévoir les chemins DX11, Vulkan et LumaTrace. Documenter les capacités et les éventuels replis de chaque backend.

Valider sur les mêmes vues de la place, de la verrière et des géodes, de jour et de nuit. Vérifier les transitions et la stabilité pendant les déplacements de caméra.

## Reflets avec Z-Escargot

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
