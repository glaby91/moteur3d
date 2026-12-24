# Audio V18

`radio-test-v17.wav` est le signal de test local déjà distribué dans le
paquet V17.050. Son générateur d’origine est
`assets/audio/pripyat_radio/generate_test_wav.py`. Il contient du bruit et
des tonalités de test. Il ne contient pas une émission historique.

La radio Internet utilise, sur activation explicite, la playlist employée en
V17. Si le flux échoue, WARP tente le WAV local choisi. Le lecteur est global
et indépendant du moteur de rendu. La spatialisation par quatre haut-parleurs
de la scène V17 n’est pas appliquée à cette scène convertie.
