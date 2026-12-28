# Z-Escargot par objet

Dans l’éditeur de scène, onglet Objets, sélectionner un objet et choisir
Par défaut, Autorisé ou Interdit pour Z-Escargot. Le bouton applique le
réglage à la scène en cours. L’export enregistre un fragment JSON contenant
l’identifiant de l’instance et ses propriétés.

Dans un fichier de scène, la propriété booléenne
`properties.zEscargotReceiver` peut être définie sur `true` ou `false`.
En son absence, la sélection habituelle des surfaces s’applique. Les deux
géodes de la scène V17.653 sont exclues par défaut.

Autorisé permet à la surface de participer à la sélection. Les critères
optiques et le budget de Z-Escargot restent applicables. Interdit laisse
le matériau suivre son rendu habituel. Le réglage concerne les surfaces
réceptrices et ne retire pas l’objet de la scène réfléchie.

Le reflet métallique local des géodes est disponible en DX11, Vulkan
et LumaTrace. Il ne projette pas les bâtiments sur la géode.
