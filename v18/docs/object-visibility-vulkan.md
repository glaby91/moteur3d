# Visibilité des objets et présentation V18.018

## Fonctionnement

Les backends conservent les limites des objets et la géométrie nécessaire aux
ombres et aux réflexions. Le rejet caméra ne retire pas les objets du BVH.

Vulkan produit les commandes de dessin indirect à partir des limites des plages
opaques sur la file graphique et compute. Le chemin exige `multiDrawIndirect`,
`drawIndirectFirstInstance` et une file compatible compute. Les commandes sont
propres à chaque image en vol. Le rendu CPU habituel reste disponible si ces
capacités, le shader ou les allocations nécessaires manquent. Le mode optique et
la géométrie indexée préparée conservent leur chemin existant. Désactiver le
chemin indirect avec `CSE_WARP_VK_OBJECT_INDIRECT=0`.

Pour les boîtes opaques alignées sur les axes, DX11 et Vulkan peuvent mettre à
jour seulement les instances déplacées. Une rotation ou une modification
incompatible entraîne le chemin de reconstruction existant. Les autres maillages
restent soumis au chemin géométrique habituel. Le suivi des ombres continue de
prendre en compte les anciennes et nouvelles limites.

## Hi-Z expérimental

`CSE_WARP_OBJECT_HIZ=1` active une référence CPU conservatrice pour la vue
principale DX11/Vulkan. Elle construit une pyramide de profondeur à partir de
cellules entièrement couvertes par des triangles opaques. Les cellules
incertaines restent libres. Les passes optiques et secondaires sont exclues.
Le budget de construction est limité. Ce mode utilise le rejet CPU et désactive
le dessin indirect Vulkan pour cette comparaison. Il est désactivé par défaut.
Il ne s'agit pas encore d'une pyramide de profondeur produite par le GPU.

## Présentation et synchronisation

`CSE_WARP_DXGI_LOW_LATENCY=1` demande une swapchain DXGI avec objet d'attente et
une image maximale en attente pour la présentation native. Si la création ou
la configuration échoue, la présentation habituelle est conservée. L'attente
est bornée à 100 ms. Le réglage est facultatif pour permettre la comparaison
sur les différentes machines et politiques de synchronisation.

Lors d'une mutation de scène Vulkan, les clôtures des images en vol sont
attendues avant de modifier les ressources partagées. La destruction conserve
l'attente globale nécessaire au cycle de vie du périphérique.

## Mesures à effectuer

Comparer sur le même GPU, la même scène et le même parcours les temps CPU de
préparation et de soumission, le temps GPU, les appels de dessin et la latence
de présentation. Inclure les objets mobiles, la verrière, les reflets hors champ
et les ombres de jour et de nuit. Vérifier la parité visuelle. Aucun gain n'a
encore été mesuré pour cette révision.

## Références

- [Exemple Khronos de multi-draw indirect](https://docs.vulkan.org/samples/latest/samples/performance/multi_draw_indirect/README.html)
- [Synchronisation Vulkan](https://docs.vulkan.org/tutorial/latest/Synchronization/introduction.html)
- [Microsoft, réduction de la latence avec DXGI 1.3](https://learn.microsoft.com/fr-fr/windows/uwp/gaming/reduce-latency-with-dxgi-1-3-swap-chains)
- [Livre Vulkan, chapitre 19](https://github.com/lwjglgamedev/vulkanbook/blob/master/bookcontents/chapter-19/chapter-19.md)
