# Sculptures cinétiques de la place

Trois sculptures de 8 m, chacune composée de 16 feuilles en acier miroir et
de quatre couronnes. Les 60 objets animés sont déclarés dans
`warp18/scene.json`, dans le registre `actors`.

Le placement provient d’une étude sur la scène historique V17.653. Vérifier les
appuis et dégagements sur SCENE-18.001. Le script crée une copie de la scène et
refuse les conflits d’identifiants ou une destination existante.

```bash
python source/merge_into_warp18.py --scene-dir CHEMIN_SCENE_18_001 --output CHEMIN_NOUVELLE_SCENE
python source/test_overlay.py
```

Le moteur WARP 18.056 découvre les objets depuis le script et affiche leurs
axes et états dans la fenêtre Moteur physique. La commande « Sculptures ·
lecture/pause » commande les rotations. Les mouvements sont cinématiques.
Le dimensionnement mécanique est décrit dans `physics/mecanisme.md`.
La génération des maillages demande NumPy. Les rapports de contrôle sont dans
`qa/`.
