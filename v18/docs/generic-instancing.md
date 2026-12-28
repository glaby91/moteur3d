# Instanciation des maillages V18

La préparation V18 regroupe les placements opaques ordinaires qui utilisent le
même maillage et le même matériau. Une géométrie de référence est conservée
pour le groupe. Chaque placement possède une transformation affine, une matrice
de normales et ses limites. Les boîtes conservent leur chemin spécialisé.

DX11 et Vulkan utilisent des flux de sommets et de transformations séparés.
Les placements visibles contigus sont soumis ensemble. Les passes de profondeur
et de couleur utilisent la même géométrie. Les objets uniques, transparents et
les chemins optiques/LumaTrace conservent leur représentation habituelle.
Les triangles monde restent disponibles pour le BVH, les ombres et les rayons.

Une modification de transformation peut mettre à jour uniquement les
transformations du groupe concerné. Une modification incompatible ou mêlée à
un autre type d'objet utilise la reconstruction existante.

Pour comparer avec le chemin historique, définir
`CSE_WARP_GENERIC_INSTANCING=0` avant le lancement. Comparer les temps CPU et
GPU, les appels de dessin et la parité visuelle sur une scène avec des objets
répétés, des rotations et des échelles non uniformes.
