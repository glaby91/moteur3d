# Rendu CPU PBR + GI unifié

Les choix historiques `cpu`, `cpu_gi` et `cpu_gi_extended` passent par le même intégrateur. Ils gardent leurs identifiants pour les anciens réglages et journaux. Le CPU évalue la lumière directe PBR, puis échantillonne des rebonds de réflexion, réfraction ou diffusion. L'accumulation reste en HDR linéaire jusqu'à l'affichage.

Pour une surface, l'estimateur suit la forme générale :

\[
L_o(x,\omega_o)=L_e(x,\omega_o)+L_{direct}(x,\omega_o)+\beta L_i(x,\omega_i)
\]

Le choix du lobe est probabiliste et pondéré par Fresnel : réflexion diélectrique, transmission diélectrique ou diffusion diffuse. Les matériaux changent les paramètres du même calcul (`metallic`, `roughness`, `transmission`, `ior`, `absorption`, `thickness`), pas le moteur choisi.

## Verre et eau

- À chaque interface épaisse, les équations de Fresnel calculent la part réfléchie ; la loi de Snell calcule le rayon transmis. La réflexion totale interne renvoie toute l'énergie dans le lobe réfléchi.
- Les volumes traversés multiplient le débit lumineux par \(T(\lambda)=e^{-\sigma_a(\lambda)d}\). Le vecteur RGB `absorption` est un coefficient par unité de scène ; `d` est la longueur réelle du rayon dans le volume.
- Un matériau `thinWalled` représente une feuille sans intérieur fermé. Il conserve la direction du rayon transmis, utilise une approximation incohérente de ses deux interfaces et calcule l'atténuation avec l'angle interne obtenu par Snell.
- `surfaceModel: "water"` est volumique par défaut (`thinWalled: false`). Il faut fournir des normales orientées et une frontière suffisamment cohérente pour qu'un rayon entrant puisse ressortir.

Exemple de surface d'eau ; les valeurs d'absorption sont à ajuster aux unités, à la profondeur et à la couleur d'eau voulues :

```json
{
  "id": "pool_water",
  "baseColor": [0.72, 0.88, 0.94],
  "roughness": 0.08,
  "metallic": 0,
  "transmission": 0.98,
  "ior": 1.333,
  "surfaceModel": "water",
  "thinWalled": false,
  "absorption": [0.08, 0.025, 0.01],
  "textureSet": "water"
}
```

Exemple d'un vitrage mince :

```json
{
  "id": "window_glass",
  "baseColor": [0.96, 0.99, 1.0],
  "roughness": 0.04,
  "metallic": 0,
  "transmission": 0.96,
  "ior": 1.5,
  "thinWalled": true,
  "thickness": 0.012,
  "absorption": [0.015, 0.006, 0.002],
  "textureSet": "glass"
}
```

L'interface CPU expose 4 à 256 échantillons par pixel et 1 à 8 rebonds ; le choix par défaut reste 16 échantillons et le profil historique sélectionné peut commencer à 2 ou 4 rebonds. Pour une image fixe d'eau ou de verre, 128–256 échantillons et 6–8 rebonds offrent une option de meilleure qualité, au prix d'un temps de calcul nettement supérieur. Le débruitage existant reste optionnel et n'est pas appliqué aux rendus GPU.

## Limites à garder en tête

Le transport des interfaces diélectriques est lisse ; `roughness` intervient dans la BRDF directe existante, mais la réfraction rugueuse n'échantillonne pas encore un BTDF microfacette complet. Les caustiques étroites de verre ou de piscine peuvent donc garder du bruit avec peu d'échantillons. L'eau ne modélise ici que l'absorption, pas la diffusion volumique, et l'éclairage direct n'effectue pas encore le suivi réfracté complet des ombres. Les matériaux transparents empilés demandent des volumes fermés et des normales cohérentes. Le modèle d'eau ne déduit pas seul la turbidité : régler `absorption` dans les données de matériau. Les émissions déclarées sont génériques ; quelques noms d'émission historiques restent lus pour compatibilité avec les anciennes scènes.
