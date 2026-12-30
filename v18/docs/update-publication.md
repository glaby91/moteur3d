# Publications du gestionnaire WARP

Le gestionnaire cherche les versions dans les publications GitHub de la branche
de l'exécutable installé. Les artefacts Actions restent disponibles pour les
téléchargements manuels et ne sont pas des publications de mise à jour.

Après la réussite du workflow Windows, le job de publication crée une archive
dont la racine contient `CSE_WARP.exe` et `BUILD_INFO.json`. Le corps de la
publication contient le manifeste JSON avec le nom de branche, le commit,
le nom de l'archive et son SHA-256. Le préfixe du tag est
`warp-v18-` suivi des 12 premiers caractères du SHA-256 du nom de branche,
puis du commit complet. Le gestionnaire vérifie aussi la filiation des commits.

Les publications de branche sont marquées préversions. Une publication
existante différente n'est jamais remplacée. Pour un lancement manuel, activer
la construction du visualiseur et l'option de publication. Les permissions
d'écriture des publications sont limitées au job de publication.

Le téléchargement manuel porte le nom `CSE-WARP-V18.050-Windows-x64-portable.zip`
pour la version 18.050 et contient le dossier `CSE-WARP-V18.050/`.
L’artefact Windows utilise également ce dossier. Le ZIP destiné au gestionnaire
conserve sa structure interne actuelle pour les installations existantes.

## Publication après un build Windows autorisé

Le workflow `warp-v18-targeted-build.yml` publie également une mise à jour
après la réussite de la compilation, des tests et de l’empaquetage. Le job
`publish-update` utilise l’artefact de ce même lancement et le contrat de
publication existant. Si les deux workflows Windows sont déclenchés pour le
même commit, le build ciblé fournit la publication et le workflow de contrats
évite de publier un second paquet.

Le nom de branche et le commit inscrits dans `BUILD_INFO.json` doivent correspondre
au lancement. Pour une installation existante, la publication doit être sur la
même branche et son commit doit descendre du commit installé. Une archive Actions
seule ne suffit pas. Vérifier le manifeste, l’archive, son empreinte et la
détection par le gestionnaire après publication.

## Installation à la fermeture

Le visualiseur ferme son processus lorsque sa fenêtre principale est fermée,
même si la fenêtre de mise à jour est encore ouverte. Le script Windows vérifie
l'archive avec SHA-256 via .NET et conserve son journal dans le dossier
`updates/<identifiant>/install.log` de `CSE WARP` sous `LOCALAPPDATA`.
Une erreur d'installation est signalée au démarrage suivant.

Les versions antérieures contiennent leur propre installateur. Si leur
installation automatique échoue, décompresser une fois le paquet portable
de la version corrigée dans un nouveau dossier et lancer son
`CSE_WARP.exe`. Le dossier `scene` existant peut être conservé.

## Compilation et mise à jour par modules

Dans le workflow Windows, laisser `selective_base` vide pour une compilation
complète. Pour une compilation ciblée, renseigner le SHA complet du commit
de la publication installée sur la même branche. L’option `publish_selective`
publie le résultat dans les mises à jour WARP lorsqu’elle est activée.

Le plan sélectionne les backends concernés et leurs dépendances. Le
visualiseur et la bibliothèque commune sont construits pour identifier la
nouvelle version et conserver la compatibilité des liens. Sur un nouveau
serveur, ces dépendances peuvent représenter une part importante du temps.

La compilation ciblée vérifie la provenance du paquet de base, la version du
compilateur et les exports de la bibliothèque commune. Une modification de
contrat, un fichier sans cible connue ou un environnement différent exige une
compilation complète. La première publication contenant les métadonnées de
compatibilité doit donc être complète.

La publication comprend toujours une archive complète. Une archive de
modules est proposée en plus lorsque le plan a été validé. Le logiciel la
télécharge si le commit installé correspond exactement à sa base et si elle
est plus petite. En cas d’échec de vérification ou de téléchargement, il
essaie le paquet complet. Les deux formats utilisent le même installateur,
avec vérification SHA-256 et retour arrière en cas d’erreur.
