# Éditeur de scène CSE WARP V17

## Lancer

Ouvrir `CSE_WARP_Scene_Editor.exe` (Windows) ou `CSE_WARP_Scene_Editor` (Linux/macOS). Dans les packages portables, les deux lanceurs sont dans le même dossier. L'éditeur détecte `moteur3d_v17` à côté de lui. Si le moteur est ailleurs, utiliser **Choisir moteur…**.

Ouvrir un manifeste `scene.json` de format `m3d-scene-v16`. La scène civique V17 utilise le même chargeur de ressources que V16.

## Modifier

Le panneau gauche affiche les instances regroupées par secteur. Sélectionner un objet pour modifier sa position en mètres, ses dimensions et sa rotation autour de Y. **Dupliquer l'objet** crée une instance à un mètre sur l'axe X en réutilisant la géométrie et le matériau sélectionnés. **Supprimer l'objet** retire l'instance, supprime les lumières qui lui sont attachées et efface les liens `parent` vers elle.

**Enregistrer** écrit les fichiers de ressources concernés de façon atomique. **Enregistrer une copie…** recopie le dossier complet de la scène, puis continue les modifications dans cette copie. L'éditeur demande quoi faire lorsqu'on ouvre une autre scène ou ferme la fenêtre avec des changements non enregistrés.

## Aperçu

**Afficher dans WARP** enregistre les changements puis démarre l'exécutable V17 avec le manifeste de la scène. Les changements effectués pendant que le moteur tourne s'affichent après **Recharger dans WARP**. Le rendu, les contrôles de caméra et le choix de backend restent ceux du moteur.

L'éditeur actuel gère les transformations d'instances et les opérations de duplication/suppression. L'édition de géométrie, des matériaux, des caméras et des paramètres lumineux n'est pas encore incluse.
