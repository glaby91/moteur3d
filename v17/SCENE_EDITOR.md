# Éditeur de scène CSE WARP V17

## Lancer

Ouvrir `CSE_WARP_Scene_Editor.exe` (Windows) ou `CSE_WARP_Scene_Editor` (Linux/macOS). Dans les paquets portables, le moteur V17 et son dossier `backends` se trouvent à côté de l'éditeur. L'éditeur détecte `moteur3d_v17` automatiquement ; sinon, utiliser **Choisir moteur…**.

Ouvrir un manifeste `scene.json` au format `m3d-scene-v16`. La scène intégrée au paquet s'ouvre automatiquement si aucun fichier n'est passé en argument.

## Naviguer dans l'aperçu

La barre **Affichage** propose :

- **Triangles** : arêtes du maillage triangulé sur fond sombre.
- **Couleur** : couleurs des matériaux sans les détails de texture, avec l'éclairage du moteur.
- **Texturé** : rendu du moteur ; DirectX 11 sous Windows, CPU sur Linux/macOS.

Sélectionner un objet dans l'arbre puis cocher **Objet sélectionné seul** pour isoler et cadrer cette instance. Sans cette option, l'aperçu montre la scène complète et utilise sa première caméra. Glisser le bouton gauche dans la vue pour tourner autour du cadrage ; faire défiler la molette pour zoomer ; cliquer sur **Recentrer** pour remettre la rotation et le zoom à zéro. L'aperçu se recalcule après une modification ou un changement de vue.

## Modifier

Sélectionner un objet pour modifier position, dimensions, rotation autour de Y, maillage et matériau. Les boîtes primitives se redimensionnent depuis la fiche Objet. Sélectionner un maillage triangulé pour déplacer un sommet ou modifier les indices d'un triangle. Sélectionner un matériau pour changer couleur de base, rugosité, métallicité, transmission, réflectivité, indice optique et émission.

**Dupliquer l'objet** crée une instance à un mètre sur l'axe X en réutilisant la géométrie et le matériau. **Supprimer l'objet** retire l'instance, supprime ses lumières attachées et nettoie les liens parentaux. **Enregistrer** écrit les fichiers de ressources concernés de façon atomique ; **Enregistrer une copie…** recopie le dossier complet de la scène et continue les modifications dans cette copie. L'éditeur demande quoi faire lorsqu'on ouvre une autre scène ou ferme la fenêtre avec des changements non enregistrés.
