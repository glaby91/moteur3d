# NRU 016 • Reconstruction WebGPU

Ce banc autonome compare la coque extérieure de Z-ORB V17.650 à sa reconstruction NR15. Les backends du moteur et la scène restent inchangés.

## Windows x64

Extraire tout le ZIP, y compris _internal, dans un répertoire accessible en écriture. LANCER_NRU016.bat produit le comparatif en 1920 × 1080. LANCER_NRU016_4K.bat produit le comparatif en 3840 × 2160. Chaque lanceur ouvre son propre dossier de résultats. Le mode 4K utilise davantage de mémoire. En cas d'échec, consulter le journal du lanceur.

## Mesures

Le calcul utilise les distances et normales du master 16K ×64, échantillonnées tous les 16 texels pour la banque embarquée de 1024 × 512. La référence indépendante conserve les 353 triangles. Le shader compute reconstruit les sommets et indices une fois par grille. Les trois grilles réutilisent la même banque sur douze poses. Une extension de la grille d'une cellule et le masque de couverture fin corrigent le contour de la porte. L'éclairage de comparaison utilise un ciel et un sol procéduraux communs aux deux chemins.

- report.json indique le périphérique, le backend et les moyennes sur les poses. Un adaptateur CPU correspond à un rendu logiciel.
- poses.csv contient les résultats par vue. IoU désigne l'intersection des silhouettes divisée par leur union. mae255 mesure l'écart absolu RVB sur leur union. depth_mm porte sur l'intersection. La distance est quantifiée en float16, ce qui limite la précision millimétrique.
- ref_ms et nru_ms mesurent la médiane des durées de soumission et d'attente de fin du dessin, hors lecture et comparaison. build_ms peut inclure la première compilation des shaders. Ces mesures ne représentent pas les FPS du moteur.
- Les planches PNG présentent trois angles, avec l'écart RVB amplifié quatre fois à droite. Les vues des planches sont réduites après mesure.

## Reproduction depuis la racine du dépôt

Installer Python 3.12, NumPy, Pillow, wgpu 0.28.1 et zstd. Générer master avec le mode --outer-orb de NRU 015. Puis exécuter

```sh
python v17/nru/gpu016/prepare.py master civic/benchmark-civic/scene.json orb.npz
python v17/nru/gpu016/run.py --data orb.npz
```

Le test vise une enveloppe radiale simple. Les surfaces cachées, les matériaux complets et les reflets des objets de la scène ne sont pas reconstruits. Les grilles régulières dépassent le nombre de triangles de la géode originale. Conserver le rendu classique tant que le coût et la fidélité sur matériel physique ne justifient pas le remplacement.
