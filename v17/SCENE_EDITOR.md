# Éditeur de scène CSE WARP V17

## Lancer

Ouvrir `CSE_WARP_Scene_Editor.exe` (Windows) ou `CSE_WARP_Scene_Editor` (Linux/macOS). Dans les paquets portables, le moteur V17 et son dossier `backends` se trouvent à côté de l'éditeur. L'éditeur détecte `moteur3d_v17` automatiquement ; sinon, utiliser **Choisir moteur…**.

Sans argument, l'éditeur démarre sur une grille 3D vide. Utiliser **Nouveau** pour créer un dossier de scène compatible `m3d-scene-v16`, ou **Ouvrir** pour charger une scène WARP existante. Une scène passée en argument s'ouvre directement.

Le menu **Ajouter** crée un cube, une sphère, un cylindre ou un tore dans la scène. Les primitives et leurs instances sont enregistrées dans les ressources natives de la scène, que le moteur WARP sait lire.

## Naviguer dans l'aperçu

La barre **Affichage** propose :

- **Triangles** : arêtes du maillage triangulé sur fond sombre.
- **Couleur** : couleurs des matériaux sans les détails de texture, avec l'éclairage du moteur.
- **Texturé** : rendu du moteur ; DirectX 11 sous Windows, CPU sur Linux/macOS.

Sélectionner un objet dans l'arbre puis cocher **Objet sélectionné seul** pour isoler et cadrer cette instance. Sans cette option, l'aperçu montre la scène complète et utilise sa première caméra. Glisser le bouton gauche dans la vue pour tourner autour du cadrage ; faire défiler la molette pour zoomer ; cliquer sur **Recentrer** pour remettre la rotation et le zoom à zéro. L'aperçu se recalcule après une modification ou un changement de vue.

## Modifier

Sélectionner un objet pour modifier position, dimensions, rotation autour de Y, maillage et matériau. Sélectionner un maillage triangulé pour déplacer un sommet ou modifier les indices d'un triangle. **Matériaux…** ouvre une fenêtre séparée pour modifier couleur de base, rugosité, métallicité, transmission, réflectivité, indice optique et émission.

**Dupliquer l'objet** crée une instance à un mètre sur l'axe X en réutilisant la géométrie et le matériau. **Supprimer l'objet** retire l'instance, supprime ses lumières attachées et nettoie les liens parentaux. **Enregistrer** écrit les fichiers de ressources concernés de façon atomique ; **Enregistrer une copie…** recopie le dossier complet de la scène et continue les modifications dans cette copie. L'éditeur demande quoi faire lorsqu'on ouvre une autre scène ou ferme la fenêtre avec des changements non enregistrés.

La bibliothèque persistante d'assets et l'import direct de GLB ne sont pas encore reliés à cette première étape de création de scène. La base catalogue est commune à WARP et WARP Architect; Architect pourra y rattacher plus tard ses assemblages et analyses.

## Bibliothèque de matériaux de construction

La base commune des matériaux et références commerciales se trouve dans `v17/materials/shared_material_catalogue.json`. Elle regroupe des profils thermiques génériques sourcés et des exemples de produits réellement référencés chez Gedimat et Point.P (brique, laine de verre, laine de roche, tuile, plaque BA13, bloc béton, mortier). WARP peut s’en servir pour nommer et afficher les matériaux; WARP Architect pourra exploiter les fiches techniques, FDS, FDES, DoP et certificats associés. Les propriétés thermiques restent distinctes des réglages PBR utilisés pour afficher la surface dans WARP.

Ces valeurs sont des valeurs par défaut de cadrage. Lorsqu'un produit précis est connu, son profil documenté et applicable doit remplacer le profil générique. Les tuiles et les dalles décoratives sont présentes comme catégories visuelles, sans lambda inventé. Une brique en terre cuite n'est pas assimilée à une tuile de couverture. Les parois sont composées de couches; le profil matériau seul ne suffit pas à caractériser une paroi.

INIES sert aux FDES/PEP et données environnementales utiles à la RE2020; ce n'est pas la source unique des valeurs thermiques. Une future connexion au service INIES devra conserver l'identifiant et la validité de chaque fiche produit. L'éditeur fournit et affiche les matériaux; WARP Architect porte les estimations énergétiques et leurs contrôles.
