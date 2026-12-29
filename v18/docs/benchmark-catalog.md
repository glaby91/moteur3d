# Catalogue du laboratoire WARP

Chaque branche du dépôt moteur peut publier
**v18/tools/scenarios/catalog.json**. Le laboratoire lit le catalogue et les
scripts au même commit, déterminé à partir de la branche saisie.

Le format de schéma 1 contient une liste **scenarios**. Chaque entrée possède
un identifiant **id** unique, un nom, une description, le nom du fichier
PowerShell dans le dossier scenarios et son empreinte **sha256**. Le champ
facultatif **minimumBuild** fixe la première révision WARP compatible.
Le champ **enabled** permet de retirer une entrée de la sélection. Une raison
peut être fournie dans **unavailableReason**.

Les scripts doivent accepter les paramètres Executable, Scene, Output et
CancelFile du lanceur distant. Le nom de fichier doit être simple, sans chemin
ni remontée de dossier. Le catalogue et les scripts sont accessibles sur le
dépôt public. La vérification utilise les octets du fichier publié, y compris
ses fins de ligne.

Pour calculer l'empreinte d'un fichier sous Windows, utiliser
**Get-FileHash -Algorithm SHA256**. Vérifier l'empreinte du contenu publié
avant de mettre à jour le catalogue. Une modification du script exige une
nouvelle empreinte dans le même commit.

Une branche sans catalogue, une entrée désactivée, une incompatibilité de
version ou une empreinte incorrecte empêche le lancement depuis la liste.
Le bouton Actualiser relit la branche. La saisie manuelle reste disponible
dans le laboratoire.
