<p align="center">
  <img src="resources/logo/multitonic.svg" width="128" alt="Logo Multitonic">
</p>

<h1 align="center">Multitonic</h1>
<p align="center"><b>La boîte à outils multimédia, en C++ / Qt 6.</b><br>
Rangez, convertissez et montez vos vidéos au même endroit.</p>

![Accueil](docs/screenshots/accueil.png)

Les outils sont **rangés par famille** (Vidéo, Audio, Image, Scène et diffusion, Travail et documents) sur
l'accueil et dans le menu latéral (familles repliables). Une **barre de recherche** retrouve un outil par son nom
ou sa description (Entrée ouvre le premier résultat), et l'**étoile ☆** d'une carte l'épingle en **favori** en
haut de l'accueil et du menu.

## Outils

### 🎞️ Dépôt de médias
Une bibliothèque persistante pour vos **vidéos, images et sons**.

- Import par fichiers, par dossier entier (récursif) ou par **glisser-déposer**.
- **Dossier du dépôt** choisi par l'utilisateur (bandeau en haut de la page ou Paramètres) : les médias importés y
  sont **copiés** (rangés dans `Vidéos`, `Images`, `Audio`) et réapparaissent à chaque démarrage. Option pour
  simplement les référencer là où ils sont.
- Le dossier est **surveillé** : tout fichier qu'on y dépose (Explorateur, autre logiciel) apparaît tout seul ;
  bouton « Actualiser » pour relire le dossier.
- Fichiers déplacés ou supprimés signalés, **« Retrouver les fichiers introuvables… »** (recherche par nom dans un
  dossier), « Localiser le fichier… », « Retirer les fichiers introuvables ».
- **Publier sur YouTube** : titre, description, mots-clés, catégorie, visibilité (privée, non répertoriée,
  publique), publication programmée, « conçue pour les enfants », miniature ; envoi avec reprise automatique
  après une coupure, lien de la vidéo gardé dans la fiche (voir [Publication YouTube](#publication-youtube)).
- **Après chaque import**, Multitonic demande si les nouvelles vidéos doivent partir sur YouTube (choix vidéo par
  vidéo, « Ne plus me le demander » possible, réactivable en bas du dépôt). Les identifiants de l'API ne sont
  demandés qu'une fois, puis gardés chiffrés.
- **Miniatures** générées automatiquement, durée affichée sur chaque carte, taille des cartes réglable.
- Fiche détaillée : résolution, **balayage (entrelacé / progressif)**, cadence, codecs, débit, taille…
- Titre modifiable, **étiquettes**, **favoris**, recherche instantanée (titre, étiquette, codec, « 1080i »…), tris.
- « Convertir » envoie directement la sélection au convertisseur ; une image s'envoie à Fill et Key ou au
  redimensionneur.

![Dépôt de médias](docs/screenshots/depot-videos.png)

### 🔁 Convertisseur de médias
Conversion par lots, avec suivi de progression, vitesse et temps restant.

- **Codec vidéo** : H.264, H.265/HEVC, AV1, VP9, ProRes 422, MPEG-2, NVENC (GPU NVIDIA), copie sans réencodage, ou audio seul.
- **Conteneur** : MP4, MKV, MOV, WebM, M4A, MP3.
- **Résolution** : 2160, 1440, 1080, 720, 576, 480, 360 lignes ou taille personnalisée (bandes noires si besoin).
- **Balayage i ↔ p** :
  - *Progressif (p)* : désentrelace (ex. 1080i50 → 1080p25) avec le filtre `bwdif` ;
  - *Progressif double cadence* : une image par trame (ex. 1080i50 → 1080p50), plus fluide ;
  - *Entrelacé (i)* : produit de l'entrelacé trame haute d'abord (ex. 1080p50 → 1080i50).
- **Fréquence d'images** : 23.976 à 120 i/s ou valeur libre, par suppression/duplication d'images, fondu, ou **interpolation de mouvement**.
- **Audio** : AAC, MP3, Opus, AC-3, FLAC, PCM, copie ou suppression, débit réglable.
- Préréglages prêts à l'emploi (YouTube 1080p, partage léger 720p, archivage HEVC, montage ProRes, désentrelacement TV/DVD, diffusion 1080i50, 60 i/s fluide, extraction MP3).
- Avertissements de compatibilité (ex. WebM ⇒ VP9/AV1 + Opus) et **aperçu de la commande FFmpeg** exacte.
- Les encodeurs absents de votre FFmpeg sont grisés automatiquement.

- **Taille cible** : visez une taille de fichier (ex. 25 Mo pour Discord ou un e-mail), le débit est calculé selon la durée.
- Les derniers réglages sont mémorisés, les fichiers convertis peuvent être ajoutés automatiquement au dépôt.

![Convertisseur](docs/screenshots/convertisseur.png)

### 🎬 Montage vidéo
Un éditeur simple, inspiré des applis de montage mobiles : on importe, on coupe, on étalonne, on exporte.

- **Médias** : vidéos, images et sons, importés par fichier, par glisser-déposer ou **depuis le dépôt de vidéos**
  (bouton dédié, ou « Monter dans l'éditeur » dans le menu du dépôt). Vignettes et durées affichées.
- **Timeline à trois pistes** : textes, vidéo principale *magnétique* (les clips se suivent sans trou) et audio.
  - Cliquer pour sélectionner, glisser pour réordonner ou déplacer, tirer les bords pour raccourcir.
  - **Diviser** à la tête de lecture (`S`), dupliquer (`Ctrl+D`), supprimer (`Suppr`), annuler / rétablir à volonté.
  - Magnétisme sur les bords des clips et la tête de lecture, zoom à la molette (`Ctrl`), pellicule d'images et
    forme d'onde sur les clips.
- **Clips** : vitesse de 0,25× à 4× (le son suit sans changer de hauteur), volume jusqu'à 200 %, muet,
  cadrage *ajuster* / *remplir* et zoom, durée des images fixes.
- **57 transitions** en galerie de vignettes animées (survolez pour les voir) : fondus (rapide, lent, au noir,
  au blanc, en gris, dissolution), balayages nets ou doux, coins, diagonales, horloge, glissements, recouvrements,
  dévoilements, cercles, iris, rideaux, zoom, pixelisation, flou de vitesse, lamelles, coups de vent…
  Durée réglable de 0,1 à 5 s. L'aperçu refait le calcul exact du filtre `xfade` de FFmpeg utilisé à l'export.
- **25 effets visuels** par clip, cumulables et réordonnables, avec intensité et aperçu en direct : flou, netteté,
  vignette, grain de film, bandes cinéma, ouverture / fermeture au noir, noir et blanc, sépia, négatif,
  postérisation, lueur, mosaïque, miroir, symétrie, **glitch**, **aberration chromatique (RGB split)**, **VHS**,
  **zoom progressif (Ken Burns)**, zoom pulsé, tremblement, flash, arc-en-ciel, et **stabilisation** (calculée à
  l'export). Les vignettes de la galerie montrent l'effet sur l'image du clip.
- **Textes et titres** façon CapCut :
  - **20 styles prêts à l'emploi** (Néon, Youtubeur, Cinéma, Élégant doré, Gaming, Synthwave, BD, Pixel,
    Horreur, Bulle…), applicables à un texte ou à tous ;
  - **28 belles polices intégrées** (Bebas Neue, Anton, Montserrat, Poppins, Pacifico, Lobster, Great Vibes,
    Bangers, Luckiest Guy, Monoton, Press Start 2P, Cinzel…), plus toutes les polices du système ;
  - couleur unie ou **dégradé**, espacement des lettres, contour, **ombre douce** (couleur, distance, flou),
    **lueur néon**, étiquette de fond ;
  - **13 animations d'entrée et de sortie** (fondu, pop, glissements, zoom, machine à écrire, lettre par lettre,
    mise au point, rebond, tourbillon, révélation) et **6 animations en boucle** (pulsation, balancement, vague,
    clignotement, flottement, tremblement), durée réglable.
  On les place en les faisant glisser directement dans l'aperçu.
- **Musique / voix off** sur la piste audio, avec volume et fondus d'entrée et de sortie, mixée au son des clips.
- **Aperçu en direct** avec le son, lecture / pause (`Espace`), image par image (`←` `→`), qualité réglable.
- **Formats** : 16:9, 9:16 (TikTok, Reels, Shorts), 1:1, 4:5, 4:3, 21:9 ; 24 à 60 i/s.
- **Export** en MP4, MOV ou MKV, de 720p à 4K, en H.264, H.265 ou H.264 NVIDIA, avec progression ;
  la vidéo peut être ajoutée automatiquement au dépôt.
- **Projets** `.mtproj` enregistrables, et sauvegarde automatique : rien n'est perdu à la fermeture.

![Montage vidéo](docs/screenshots/montage-video.png)

![Effets](docs/screenshots/montage-effets.png)

![Transitions](docs/screenshots/montage-transitions.png)

![Styles de texte](docs/screenshots/montage-textes.png)

#### 🎨 Colorimétrie
Chaque clip a son propre étalonnage, visible immédiatement dans l'aperçu (bouton **Avant / après** pour comparer).

- **14 filtres** prêts à l'emploi (Vif, Doré, Froid, Teal & Orange, Cinéma, Vintage, Noir & blanc, Sépia,
  Délavé, Nuit, Pastel, Dramatique, Été…) avec leur intensité, et des vignettes calculées sur l'image du clip.
- **Lumière** : exposition, luminosité, contraste, hautes lumières, ombres, blancs, noirs.
- **Couleur** : température, teinte (vert ↔ magenta), saturation, vibrance, rotation de teinte, effet délavé.
- **Roues chromatiques** pour les ombres, les tons moyens et les hautes lumières.
- **Courbes** de luminance et par canal (rouge, vert, bleu).
- **LUT 3D** `.cube` (conversion de profils log, looks de films) avec intensité.
- Copier / coller les réglages, ou les appliquer à tous les clips.

Le rendu final est identique à l'aperçu : tous les réglages d'un clip sont « cuits » dans une LUT 3D appliquée
par FFmpeg (`lut3d`), et les textes sont dessinés par le même code que l'aperçu.

![Colorimétrie : filtres](docs/screenshots/montage-couleur.png)
![Colorimétrie : réglages et roues chromatiques](docs/screenshots/montage-roues.png)

### 🎚️ Studio audio
Un éditeur sonore multipiste inspiré d'**Audacity**, pour monter un podcast, nettoyer une voix off, préparer une
musique ou un son pour une vidéo.

- **Multipiste** mono et stéréo : chaque piste a son volume, son panoramique, ses boutons **muet / solo**, sa couleur,
  sa hauteur, et s'affiche en **forme d'onde**, en **forme d'onde dB** ou en **spectrogramme**.
- **Sélection** à la souris sur une ou plusieurs pistes (glisser, Maj+clic pour étendre, Ctrl+clic pour ajouter
  une piste, bords de la sélection ajustables), saisie précise du début et de la fin, double-clic = toute la piste.
- **Édition** : couper, copier, coller, supprimer, remplacer par du silence, rogner, dupliquer, déplacer vers une
  nouvelle piste, insérer du silence, outil de **déplacement dans le temps**. **Annuler / rétablir** sur 100 étapes.
- **Lecture** en temps réel (boucle, vitesse ×0,5 à ×2, volume d'écoute, vumètres avec mémoire de crête et voyant
  d'écrêtage), zoom à la molette jusqu'à l'échantillon près.
- **Enregistrement au micro** dans une nouvelle piste, forme d'onde dessinée pendant la prise, écoute des autres
  pistes pendant l'enregistrement, vumètre d'entrée pour régler son niveau, choix des périphériques.
- **34 effets** avec **aperçu** à l'écoute, **préréglages** et réglages mémorisés, appliqués à la sélection
  (ou à toute la piste) :
  - *Volume* : amplifier, normaliser (crête), **normaliser la sonie (LUFS)**, fondus d'entrée / de sortie (4 courbes),
    fondu réglable ;
  - *Égaliseur et filtres* : **égaliseur graphique 10 bandes**, basses et aigus, filtre paramétrique
    (passe-bas, passe-haut, passe-bande, coupe-bande, cloche, plateaux, pente jusqu'à 48 dB/oct) avec courbe de réponse ;
  - *Dynamique* : **compresseur** (seuil, taux, attaque, relâchement, genou, compensation) avec courbe de transfert,
    limiteur, porte de bruit ;
  - *Restauration* : **réduction de bruit** par profil (comme Audacity), suppression du ronflement 50/60 Hz,
    dé-esseur, composante continue, adoucissement de l'écrêtage ;
  - *Temps et hauteur* : **vitesse**, **tempo sans changer la hauteur**, **hauteur sans changer la durée**,
    tronquer les silences, répéter, inverser ;
  - *Ambiance* : **réverbération** (petite pièce → cathédrale), écho, chorus, phaser, trémolo, distorsion, bitcrusher ;
  - *Canaux* : inverser la polarité, échanger gauche/droite, **supprimer la voix (karaoké)**, largeur stéréo.
- **Générateurs** : tonalité (sinus, carré, dent de scie, triangle), balayage, bruit blanc / rose / brun, DTMF, silence.
- **Pistes** : mixer et rendre, séparer la stéréo, fusionner deux pistes mono, convertir en mono, aligner, retirer le
  silence du début. **Fréquence du projet** modifiable (8 à 192 kHz, rééchantillonnage de qualité).
- **Analyse** : spectre de fréquences (FFT jusqu'à 32 768 points, note musicale sous la souris), mesures de crête,
  RMS, **sonie intégrée LUFS**, composante continue et écrêtage ; repérage automatique des écrêtages et des silences.
- **Marqueurs** (Ctrl+B) ponctuels ou régions, renommables, navigation de marqueur en marqueur.
- **Import** de tous les formats lus par FFmpeg (WAV, MP3, FLAC, OGG, Opus, M4A/AAC, AIFF, WMA… et le son des vidéos),
  par glisser-déposer. **Export** en WAV 16/24/32 bits, FLAC, AIFF, MP3, Ogg Vorbis, Opus ou M4A, avec débit,
  fréquence, mono/stéréo, **métadonnées** (titre, artiste, album…), export de la sélection ou **un fichier par marqueur**.
- **Projets** `.mtaudio` (un seul fichier contenant tout le son).

Raccourcis : `Espace` lecture/pause, `R` enregistrer, `L` boucle, `Ctrl+X/C/V`, `Suppr`, `Ctrl+L` silence,
`Ctrl+T` rogner, `Ctrl+D` dupliquer, `Ctrl+A` tout sélectionner, `Ctrl+1`/`Ctrl+3` zoom, `Ctrl+E` zoom sur la
sélection, `Ctrl+F` tout afficher, `Ctrl+R` répéter le dernier effet, `F1`/`F5` outils.

![Studio audio](docs/screenshots/studio-audio.png)
![Égaliseur graphique et spectrogramme](docs/screenshots/audio-egaliseur.png)
![Compresseur](docs/screenshots/audio-compresseur.png)
![Spectre de fréquences](docs/screenshots/audio-spectre.png)

### 🖼️ Éditeur photo
Un éditeur d'images à calques inspiré de **PhotoFiltre** et de **Photoshop**, pour retoucher une photo, préparer une
miniature ou composer une affiche.

- **Calques complets** : calques de pixels, de **texte** (police, taille, gras/italique/souligné, couleur, alignement,
  interlettrage, interligne, rotation, paragraphe), de **forme** vectorielle (rectangle, rectangle arrondi, ellipse,
  ligne, polygone, étoile, flèche, cœur ; fond, contour, tirets), de **remplissage** (couleur, dégradé, motif) et de
  **réglage** non destructif. **Groupes** imbriqués (mode Transfert ou isolé), **masques d'écrêtage**, verrous
  (pixels transparents, position, tout), étiquettes de couleur, solo (Alt+clic sur l'œil), glisser-déposer pour
  réorganiser, vignettes en direct.
- **27 modes de fusion** (Normal, Fondu, Obscurcir, Produit, Densité couleur +, Superposition, Lumière tamisée / crue /
  vive / linéaire, Différence, Exclusion, Teinte, Saturation, Couleur, Luminosité…), **opacité** et **opacité du fond**.
- **Masques de fusion** : tout afficher, tout masquer ou depuis la sélection ; peinture dans le masque, inversion,
  activation (Maj+clic), application.
- **Styles de calque** avec aperçu en direct : ombre portée, ombre interne, lueur externe et interne, biseautage et
  estampage, satin, incrustation couleur, incrustation en dégradé, contour ; copier / coller un style, préréglages.
- **25 outils** : déplacement (sélection automatique, pixels flottants), rectangle et ellipse de sélection
  (proportions ou taille fixes), lasso, lasso polygonal, **baguette magique** (tolérance, contiguë), recadrage
  (ratios), pipette, **pinceau**, crayon, gomme, **tampon de duplication**, **correcteur**, densité − / +, éponge,
  goutte d'eau, netteté, doigt, pot de peinture, **dégradé** (linéaire, radial, angulaire, réfléchi, losange),
  texte, formes, main et zoom. Taille, dureté, opacité, flux et espacement réglables dans la barre d'options.
- **Sélections** : ajouter / soustraire / intersecter (Maj / Alt), contour progressif, dilater, contracter, cadre,
  lisser, intervertir, sélection des pixels d'un calque (Ctrl+clic sur la vignette), plage de couleurs ; fourmis
  animées.
- **15 réglages** (en calque ou directement sur les pixels) : luminosité/contraste, **niveaux** et **courbes** avec
  histogramme, exposition, vibrance, **teinte/saturation** (redéfinir), balance des couleurs, noir et blanc, filtre
  photo, mélangeur de couches, correction sélective, négatif, isohélie, seuil, courbe de transfert de dégradé ;
  tons et contraste automatiques, désaturation, égalisation.
- **32 filtres** avec aperçu sur l'image : flou gaussien, de l'objectif, de mouvement, radial, tilt-shift ; plus net,
  accentuation, passe-haut ; bruit, médiane, antipoussière ; mosaïque, cristallisation, demi-teintes ; tourbillon,
  pincement, sphérisation, ondulation, onde, coordonnées polaires, décalage ; estampage, contours, contours lumineux,
  solarisation, peinture à l'huile ; vignettage, nuages, halo lumineux ; maximum, minimum, tons foncés/tons clairs.
- **Image** : taille de l'image (rééchantillonnage), taille de la zone de travail (ancrage), rotations, symétries,
  recadrer sur la sélection, rogner ; **transformation manuelle** (Ctrl+T : échelle, rotation, Maj pour garder les
  proportions), symétrie et rotation du calque, alignement sur la zone de travail ou la sélection.
- **Historique** illimité dans la session (60 étapes) avec panneau pour revenir à n'importe quel état.
- **Plusieurs documents** en onglets, coller une image du presse-papiers comme nouveau document, glisser-déposer
  d'images comme calques.
- **Fichiers** : ouverture PNG, JPEG, WebP, BMP, TIFF, GIF… (orientation EXIF respectée) ; **export** PNG, JPEG,
  WebP (avec ou sans perte), BMP, TIFF avec qualité, mise à l'échelle et estimation du poids ; **projet `.mtphoto`**
  qui conserve tous les calques, masques, styles et réglages.

Raccourcis : lettres des outils (`V` `M` `L` `W` `C` `I` `B` `E` `S` `J` `O` `R` `G` `T` `U` `H` `Z`, appuyez de nouveau
pour alterner), `[` `]` taille de l'outil, `X` inverser les couleurs, `D` couleurs par défaut, `Q` peindre dans le
masque, `Ctrl+Z/Y`, `Ctrl+T` transformation, `Ctrl+J` calque par copier, `Ctrl+Maj+N` nouveau calque, `Ctrl+G`
grouper, `Ctrl+E` fusionner, `Ctrl+A/D` sélectionner / désélectionner, `Ctrl+Maj+I` intervertir, `Ctrl+L/M/U/B/I`
niveaux, courbes, teinte/saturation, balance, négatif, `Ctrl+0/1/+/-` zoom, `Espace` main.

![Éditeur photo](docs/screenshots/editeur-photo.png)
![Styles de calque](docs/screenshots/photo-styles.png)
![Courbes avec histogramme](docs/screenshots/photo-courbes.png)

### 📡 Studio de diffusion
Un studio d'enregistrement et de direct dans l'esprit d'OBS : on compose des scènes, on prépare la suivante en
aperçu pendant que le programme est à l'antenne, et on enregistre ou diffuse sans quitter Multitonic.

- **Scènes et sources** : capture d'écran (DXGI ou GDI sous Windows), capture de fenêtre, capture de jeu
  (plein écran ou fenêtré), caméra, média (fichier en boucle ou flux réseau), image (GIF animés compris), texte
  (ou contenu d'un fichier, mis à jour chaque seconde), couleur, scène imbriquée, entrée et sortie audio.
  Une source peut être réutilisée dans plusieurs scènes.
- **Aperçu éditable** : déplacement, redimensionnement (Maj pour déformer), magnétisme et guides, flèches au pixel,
  rotation, rognage, ajustement au canevas, ordre des calques, verrouillage, masquage, modes de fusion,
  zones de sécurité. Glisser-déposer de fichiers directement dans l'aperçu.
- **Mode studio (aperçu / programme)** : transition au clic, coupure, fondu, barre en T manuelle.
  Transitions : coupure, fondu, fondu par une couleur, glissement, balayage, volet, zoom, flou.
- **Filtres vidéo** par source : correction colorimétrique, incrustation chroma (fond vert), clé de couleur, LUT 3D,
  netteté, flou, coins arrondis, masque d'image, défilement.
- **Mixeur audio** : bureau (2 périphériques), micro/aux (3), plus le son de chaque source. Vumètres avec crête,
  fader en dB, muet, écoute (monitoring) sur la sortie de votre choix, balance, mono, décalage de synchro,
  **6 pistes** de sortie. Filtres : gain, porte de bruit, expandeur, compresseur, limiteur, égaliseur 3 bandes,
  passe-haut, passe-bas, inversion de polarité.
- **Enregistrement** en MKV, MP4, MP4 fragmenté, MOV, FLV ou TS, jusqu'à 6 pistes audio, pause, remux MKV → MP4
  automatique, **replay buffer** (« enregistrer les 30 dernières secondes »), captures d'écran du programme.
- **Direct** : Twitch (serveurs les plus proches chargés en un clic), YouTube (RTMPS), Kick, Facebook, Trovo,
  TikTok, ou un serveur personnalisé RTMP / RTMPS / SRT. La **clé de flux** se saisit dans les paramètres et
  n'apparaît jamais dans les messages. Reconnexion automatique en cas de coupure.
- **Multi-diffusion** : diffusez en même temps sur plusieurs plateformes (YouTube + Twitch + Facebook + serveur
  RTMP…), une clé par plateforme, chacune activable ou non, état par plateforme (connexion, en direct, décroché)
  dans les commandes. L'image est encodée une seule fois puis recopiée vers chaque plateforme (muxer FFmpeg
  `tee`) ; si l'une décroche, les autres continuent.
- **Qualité** : x264, NVIDIA NVENC (H.264, HEVC, AV1), AMD AMF, Intel Quick Sync, x265, SVT-AV1 ; seuls les
  encodeurs réellement utilisables sur la machine sont proposés. CBR / VBR / CRF / CQP, préréglage, profil,
  images B, images clés. Résolution du canevas et de sortie, filtre de mise à l'échelle, 24 à 120 i/s,
  NV12 / I420 / I444, BT.709 / BT.601, plage limitée ou complète, 44,1 ou 48 kHz.
- **Projecteurs** plein écran (aperçu ou programme) sur un autre écran, **raccourcis clavier** configurables,
  statistiques (images perdues, débit, rendu).

Limites connues : la capture de jeu n'injecte rien dans le jeu (compatible anti-triche) ; elle utilise la
duplication d'écran pour le plein écran et la capture de fenêtre sinon, ce qui ne fonctionne pas avec tous les
jeux en plein écran exclusif. Pas de source navigateur. Les raccourcis ne marchent que lorsque Multitonic a le focus.

![Studio de diffusion](docs/screenshots/studio.png)
![Mode studio : aperçu et programme](docs/screenshots/studio-mode.png)
![Paramètres de diffusion](docs/screenshots/studio-parametres.png)
![Paramètres de sortie](docs/screenshots/studio-sortie.png)

### 💡 Plan de feu et régie
Un éditeur de schémas pour préparer une captation ou un spectacle : **synoptique de régie vidéo** câblé, ou
**plan de feu** à l'échelle.

- **Bibliothèque de plus de 150 modèles**, avec recherche, à glisser sur le canevas :
  - caméras de plateau et CCU (Sony HDC-3500 / HDCU-3500, Grass Valley LDX), **panneaux RCP-1500 / RCP-3500**, MSU ;
  - **caméras PTZ** (Panasonic AW-UE150 / UE100, Sony BRC-X1000 et FR7, Canon CR-N500, BirdDog P400) et leurs
    **remotes** (AW-RP150, AW-RP60, RM-IP500, RC-IP100, SKAARHOJ) ;
  - mélangeurs **Sony XVS-6000** (et pupitre ICP-X7000), **Ross Carbonite**, **Ross Graphite**, ATEM Constellation,
    ATEM Television Studio, ATEM Mini Extreme, Grass Valley Kayenne, **vMix** ;
  - graphisme : **Ross XPression**, Viz Engine, CasparCG ;
  - **infrastructure EVS** : XT-VIA, XS-VIA, LSM-VIA Remote, IPDirector, XFile3, Xeebra, XHub-VIA, Cerebrum, Neuron ;
  - enregistreurs **HyperDeck Studio Mini**, HD Plus, 4K Pro, AJA Ki Pro Ultra, Atomos ;
  - **grilles vidéo** (Smart Videohub **40×40**, 20×20, 12×12, Ross Ultrix, grille générique), **patchs à coupure**
    vidéo et audio, tiroir optique, brassage RJ45 ;
  - **synchro** : générateurs Tektronix SPG8000A et Evertz, **synchroniseur d'images**, distributeurs, secours ;
  - **glue** Ross openGear et cartes de conversion, convertisseurs Blackmagic, fibre, embedders, NDI, 2110 ;
  - **Lawo VSM** (serveur, panneaux, GadgetServer), Bitfocus Companion, Stream Deck ;
  - audio : **Mixer 12FX** (Allen & Heath ZED-12FX), Soundcraft Notepad-12FX, Yamaha MG12XU et QL1, Lawo mc²36,
    stagebox Dante, HF Shure ; intercom Riedel et Clear-Com, tally, monitoring, switches, diffusion (LiveU, SRT…).
- **Câblage** : on tire un câble d'un port à l'autre, les ports compatibles s'allument. Chaque signal a sa couleur
  et son trait (SDI, HDMI, fibre, NDI / IP, Ethernet, synchro, audio, AES / MADI, Dante, RS-422, DMX…). Tracés à
  angles droits arrondis, courbes ou droits, coude réglable à la souris, nom de câble (PGM, CAM 1…).
- **Nombre de ports réglable** par appareil (ex. 12 entrées sur le XVS, 8 × 8 sur la grille).
- **Plan de feu** : PC, Fresnel, découpes, PAR, PAR LED, barres LED, SkyPanel, lyres spot / wash / beam,
  stroboscopes, blinders, horiziodes, poursuite, fumée ; perches, ponts, pieds, scène (cour, jardin, lointain,
  face, graduations), cyclo, public. Gélatines Lee avec leur couleur, orientation, **numérotation des circuits**
  et **adressage DMX automatiques**, puissance totale.
- **Légende automatique** (signaux utilisés ou projecteurs, quantités et puissances), **cartouche**, zones
  (plateau, régie, car…) et textes.
- Grille magnétique, zoom, alignement et répartition, copier / coller, annuler / rétablir, **vérifications**
  (adresses DMX qui se chevauchent, appareils non câblés).
- **Export PNG, SVG et PDF (A3)** sur fond blanc prêt à imprimer, projets `.mtschema`, sauvegarde automatique.

![Synoptique de régie vidéo](docs/screenshots/regie-video.png)
![Plan de feu](docs/screenshots/plan-de-feu.png)

### 🌐 Téléchargeur web
- **Vidéos et audio** depuis YouTube et les centaines de sites pris en charge par **yt-dlp** (téléchargé au
  premier usage, mis à jour d'un clic) : aperçu (titre, durée, miniature), **MP4** de 240p à 4K (H.264 de
  préférence pour la compatibilité) ou **audio seul** en MP3, M4A, Opus, FLAC ou WAV avec débit au choix.
- Plusieurs liens à la fois, playlists, sous-titres, miniature et métadonnées intégrées, cookies du navigateur
  pour les contenus qui demandent une connexion, file d'attente avec progression, ajout au dépôt de vidéos.
- **Images d'une page web** : lien direct vers une image, ou toutes les images d'une page (balises `img`,
  `srcset`, chargement différé, `og:image`, fonds CSS…) en grille de vignettes à cocher, filtres de taille et
  de type, enregistrement dans le dossier choisi (conversion PNG/JPG possible).
- Rappel : ne téléchargez que des contenus dont vous avez les droits.

### 🎧 Convertisseur audio
- Conversion **par lots** de fichiers audio (et de la piste son des vidéos) en **MP3**, M4A (AAC), Opus, OGG,
  FLAC, ALAC, WAV ou AIFF.
- Débit constant ou variable, fréquence d'échantillonnage, mono/stéréo, résolution (16 ou 24 bits),
  **normalisation du volume** (EBU R128), conservation des métadonnées et de la pochette.
- Glisser-déposer de fichiers ou de dossiers entiers, conversions en parallèle.

### ✂️ Détourage (Remove BG)
- Suppression de l'arrière-plan **hors ligne**, sur l'ordinateur, par réseau neuronal (**IS-Net**, BiRefNet,
  U²-Net, U²-Net humains, Silueta) via **ONNX Runtime** ; le modèle est téléchargé au premier usage.
- Aperçu sur damier avec comparaison avant/après, zoom, **affinage des bords** (dureté, décalage, adoucissement,
  sujet principal seulement), **pinceaux** pour garder ou effacer à la main.
- Fond **transparent**, couleur unie, image de remplacement ou flou ; décontamination des couleurs des bords.
- Export **PNG transparent**, WebP ou JPG, recadrage sur le sujet, copie dans le presse-papiers, traitement par lots.

### 📄 Word vers PDF
- Conversion **par lots** de documents Word (`.docx`, `.doc`, `.rtf`), OpenDocument (`.odt`), texte, Markdown, HTML, et aussi tableurs et présentations via LibreOffice
  en **PDF**.
- Moteur au choix : **LibreOffice** (fidélité maximale, gratuit), **Microsoft Word** s'il est installé
  (Windows), ou le **moteur intégré** qui fonctionne sans rien installer pour les `.docx`/`.odt` courants
  (titres, styles, listes, tableaux, images, liens, sauts de page, format et marges de page).
- Le mode *Automatique* choisit le meilleur moteur disponible pour chaque fichier.

### 🟧 Fill et Key
Pour la régie vidéo (mélangeur, serveur de titrage) : transforme une image transparente (PNG, TGA, TIFF, WebP)
en deux images.

- **Fill** : les couleurs, sans transparence, **prémultiplié** (sur noir, le plus courant) ou **non prémultiplié**.
- **Key** : la transparence en niveaux de gris (blanc = opaque), avec niveaux noir/blanc et inversion.
- **Cadre** : taille d'origine, 1920 × 1080, 1280 × 720, 3840 × 2160 ou 720 × 576, image centrée.
- Image Fill | Key **côte à côte** en option ; export PNG, **TGA**, TIFF, BMP ou JPEG ; **par lots**, avec aperçu.
- Sens inverse : **Fill + Key → image transparente** (le key est retrouvé par le nom : `titre_fill` ↔ `titre_key`,
  `logo` ↔ `logo_alpha`…).

### 📐 Redimensionneur d'images
- **Par lots** : pourcentage, largeur × hauteur, largeur ou hauteur fixe, plus grand côté.
- **Préréglages** : HD, Full HD, QHD, 4K, Instagram, Story / Reels / TikTok, miniature YouTube, Facebook, X, web, e-mail.
- Ratio : ajuster, **remplir et recadrer**, étirer, ou **bandes** de couleur (ou transparentes).
- Rééchantillonnage rapide, bilinéaire ou **Lanczos 3** (le plus net) ; option « ne jamais agrandir ».
- Sortie **JPEG, PNG, WebP**, TIFF, BMP ou format d'origine, qualité réglable, nom de fichier modèle
  (`{nom}_{l}x{h}`), dossier de sortie au choix. Les originaux ne sont jamais modifiés.

### ⏱️ TempTaff — suivi d'heures 35h
- Reprise du site **TempTaff** pour les techniciens du spectacle : semaines ISO, **nuit 22h-6h majorée x2** (ou x1),
  **récupération**, pause, catégorie, poste, spectacle, patch & notes ; ajout, **modification** et suppression.
- Bilan de la semaine (compté, réel, nuit, solde base 35h), **solde global** d'heures supp et valeur estimée
  selon le taux horaire, graphiques (semaine, mois, an, 5 ans), podium des spectacles, **PDF** du relevé
  d'heures supp à signer et **CSV** pour Excel. Calculs identiques au site.
- **Mêmes comptes que le site** (identifiant + PIN) : l'outil lit et écrit la base Firebase Firestore du site via
  son API REST ; création de compte possible depuis le logiciel. **Radar crew** du jour.
- **Compte hors ligne** (fichier sur le PC) et **sauvegarde JSON** (export / import sans doublon) si le réseau ou
  les règles Firebase bloquent.
- Le **site web** (un seul fichier, `web/temptaff/index.html`) est embarqué : « Ouvrir le site » ou « Enregistrer
  le site » pour le mettre en ligne (GitHub Pages, Firebase Hosting…).
- Existe aussi en **application à part entière** (voir ci-dessous).

### 🎨 Régie Chauny — stock de gélatines et planning de salle
- Reprise du site **« Régie Technique - Chauny »** : tableau de bord (stock, événements de la saison, prochain
  événement), **stock de gélatines LEE** (catalogue complet, recherche par référence ou nom, « En stock
  uniquement ») et **planning de la saison** (calendrier mois par mois, couleurs par type : spectacle, scolaire,
  résidence, location, maintenance).
- **Une seule base de données** : `web/regie-chauny/data.js`, lue par les pages du site **et** compilée dans
  Multitonic et l'application Régie Chauny. On ajoute une gélatine au stock ou un événement au planning à un seul
  endroit ; la prochaine version de l'application l'embarque.
- Sur l'appareil, une gélatine peut être marquée « manquante » ou « en stock » (clic droit ou double-clic) ; le
  bouton copier donne la liste du stock à recopier dans `data.js`. « Ouvrir le site web » ouvre les pages du site.
- **Importer un PDF** (onglet Planning, 0.18.0) : on envoie un emploi du temps en PDF, le texte est lu sur
  l'appareil (Qt PDF, sans service en ligne) et les dates sont retrouvées automatiquement (« lundi 12 janvier »,
  « 12/01/2026 », « du 12 au 16 janvier », titres de mois « JANVIER 2026 » suivis de « Lun 12 »…), avec le type
  deviné (scolaire, location, installation → maintenance, résidence…). Un aperçu permet de corriger dates, titres
  et types ; ce qui est déjà au planning est décoché. Les événements importés sont enregistrés sur l'appareil
  (`evenements-importes.json`, `data.js` n'est pas modifié) ; le bouton « Importés » permet d'annuler le dernier
  import, de tout supprimer ou de copier les lignes au format `data.js`. Un PDF scanné (image) ne peut pas être
  lu : on peut alors coller le texte dans l'aperçu.
- Existe aussi en **application à part entière** (voir ci-dessous).

## Application TempTaff autonome

TempTaff s'installe aussi seul, sans Multitonic : `TempTaff-Setup.exe` (Windows) et `TempTaff-Android.apk`
(téléphone, à côté de Multitonic), publiés dans chaque Release. Même écran que l'outil, mêmes comptes et même
base Firebase que le site, plus :

- un bouton **« Mise à jour »** en haut de la fenêtre : il cherche la dernière version sur GitHub, puis la
  télécharge et l'installe (Windows, TempTaff redémarre tout seul) ou ouvre l'APK (Android) ;
- une recherche discrète au démarrage (désactivable) ;
- des **réglages** : base Firebase, mises à jour, thème sombre / clair ;
- au premier lancement, le compte, la base Firebase et l'apparence déjà réglés dans Multitonic sont repris.

Code : `src/temptaff_app/` (fenêtre et `main`), qui réutilise la bibliothèque `multitonic_core`.

## Application Régie Chauny autonome

Même principe que TempTaff : `RegieChauny-Setup.exe` (Windows) et `RegieChauny-Android.apk` (téléphone),
publiés dans chaque Release. Même écran que l'outil et **même base de données que le site** (`data.js`), plus un
bouton **« Mise à jour »** qui cherche la dernière version sur GitHub, affiche ses **notes de version** (patch
note), puis l'installe ; une recherche discrète au démarrage (désactivable) et des réglages (mises à jour, thème).

Code : `src/regie_app/` ; le bouton « Mise à jour » est commun aux deux applications (`src/app/UpdateButton`).

### ⚙️ Paramètres
Rangés en rubriques (liste à gauche, ou liste déroulante sur téléphone) ; toutes vos données personnelles se
saisissent ici :
- **Apparence** : thème sombre, clair ou celui du système, 7 couleurs d'accent, taille du texte, interface compacte.
  Les changements s'appliquent immédiatement.
- **Comptes et clés** : identifiants Google Cloud **YouTube** (ID client, secret), **valeurs par défaut des
  publications** (description, mots-clés, visibilité, catégorie), **base Firebase de TempTaff** (ID du projet et
  clé web) et résumé des **destinations et clés de diffusion** du studio (bouton « Modifier » vers ses réglages).
  Les secrets sont chiffrés sous Windows (DPAPI).
- **Programmes** : dossier de **FFmpeg**, exécutable **yt-dlp** et **LibreOffice** (détection automatique ou
  chemin choisi), avec leur état.
- **Dossiers** : dossier du **dépôt de médias**, emplacement de la base de données et des programmes téléchargés.
- **Mises à jour** : bouton « Rechercher une mise à jour ». Sous Windows, « Mettre à jour » télécharge le nouvel
  installeur, l'installe et relance Multitonic. Vérification automatique au démarrage (désactivable).

![Thème clair](docs/screenshots/theme-clair.png)

## Publication YouTube

Multitonic n'embarque aucun identifiant Google : chacun utilise son propre projet Google Cloud (gratuit).

1. Sur [console.cloud.google.com](https://console.cloud.google.com/), créez un projet.
2. *API et services → Bibliothèque* : activez **YouTube Data API v3**.
3. *Écran de consentement OAuth* : type **Externe**, puis ajoutez votre adresse Google dans **Utilisateurs test**.
4. *Identifiants → Créer des identifiants → ID client OAuth*, type **Application de bureau**.
5. Dans Multitonic (*Paramètres → Comptes et clés* ou la fenêtre « Publier »), collez l'**ID client** et le
   **secret client**, puis « Se connecter à YouTube » : le navigateur s'ouvre, vous autorisez, c'est fini.

La connexion utilise OAuth 2.0 avec redirection locale (`http://127.0.0.1:<port>`) et PKCE ; le jeton de
renouvellement et le secret client sont gardés dans les réglages de l'utilisateur, chiffrés sous Windows (DPAPI,
liés à la session Windows), comme les clés de flux du studio. Limites côté Google à connaître :

- Tant que le projet n'a pas passé l'**audit** de l'API YouTube, les vidéos envoyées par l'API restent **privées**
  (on peut les rendre publiques ensuite dans YouTube Studio).
- En mode « test », l'autorisation expire au bout de **7 jours** : il suffit de se reconnecter.
- Le quota quotidien gratuit de l'API limite le nombre d'envois par jour (voir le calculateur de quota de Google).
- Les miniatures personnalisées demandent une chaîne validée par téléphone.

## Installation (Windows)

Chaque push sur `main` et chaque pull request lance le workflow **Build** (onglet *Actions*).
L'artefact **Multitonic-Windows** contient :

- `Multitonic-Setup.exe` : installeur (choix du dossier, raccourcis Bureau et menu Démarrer) ;
- `Multitonic-portable.zip` : version portable, sans installation ;
- `TempTaff-Setup.exe` et `TempTaff-portable.zip` : l'application TempTaff seule ;
- `RegieChauny-Setup.exe` et `RegieChauny-portable.zip` : l'application Régie Chauny seule.

FFmpeg est inclus dans les deux.

## Installation (Android : Google Pixel 9, Pixel 11…)

Le même workflow produit aussi l'artefact **Multitonic-Android** (`Multitonic-Android.apk`, téléphones arm64,
Android 9 minimum), ajouté à chaque Release à côté de l'installeur Windows.

1. Sur le téléphone, ouvrez la page de la dernière Release dans Chrome et téléchargez `Multitonic-Android.apk`.
2. Ouvrez le fichier téléchargé. Android demande d'autoriser Chrome (ou l'application Fichiers) à
   **installer des applications inconnues** : acceptez pour cette application seulement.
3. Si Google Play Protect affiche un avertissement (« application inconnue »), choisissez
   *Plus de détails → Installer quand même*.

Sur téléphone, les outils qui n'ont pas besoin de programmes externes sont disponibles : **TempTaff**
(interface pensée pour le téléphone, synchronisée avec le site), **Régie Chauny**, **Éditeur photo**, **Plan de feu et régie**,
**Word vers PDF**, **Fill et Key** et **Redimensionneur** (ces cinq gardent l'interface ordinateur, plus
confortable en mode paysage). Les outils qui utilisent FFmpeg, yt-dlp ou ONNX Runtime (dépôt, convertisseurs,
montage, studios, téléchargeur, détourage) affichent « Disponible sur ordinateur uniquement ».

**Clé de signature.** Pour que chaque nouvelle version s'installe par-dessus la précédente, l'APK doit toujours
être signé avec la même clé. Ajoutez une fois, dans *Settings → Secrets and variables → Actions* du dépôt,
les secrets `ANDROID_KEYSTORE_BASE64` (fichier `.jks` encodé en base64), `ANDROID_KEYSTORE_PASSWORD`,
`ANDROID_KEY_ALIAS` et `ANDROID_KEY_PASSWORD`. Sans eux, la CI signe avec une clé temporaire et il faut
désinstaller l'ancienne version avant d'installer la nouvelle (les données TempTaff en ligne restent sur Firebase).

```bash
keytool -genkeypair -keystore multitonic.jks -alias multitonic -keyalg RSA -keysize 2048 -validity 10000
base64 -w0 multitonic.jks   # contenu du secret ANDROID_KEYSTORE_BASE64 (gardez le .jks en lieu sûr)
```

Compiler l'APK soi-même : Qt 6.8 pour Android (arm64-v8a) + Qt de bureau, SDK Android, NDK r26b, JDK 17 et
[KDAB/android_openssl](https://github.com/KDAB/android_openssl) :

```bash
<Qt>/6.8.3/android_arm64_v8a/bin/qt-cmake -S . -B build-android -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DQT_HOST_PATH=<Qt>/6.8.3/gcc_64 -DANDROID_SDK_ROOT=<sdk> -DANDROID_NDK_ROOT=<sdk>/ndk/26.1.10909125 \
  -DANDROID_OPENSSL_DIR=<android_openssl>
cmake --build build-android --target apk
```

Pour essayer l'interface téléphone sur ordinateur : lancez Multitonic avec la variable d'environnement
`MULTITONIC_MOBILE=1` et une fenêtre étroite.

### Publier une nouvelle version

1. Augmentez `VERSION` dans `CMakeLists.txt` (ex. `0.3.0` → `0.4.0`).
2. Fusionnez sur `main`.

Le workflow publie alors automatiquement une **Release** `v0.4.0` avec l'installeur (et l'APK Android,
ajouté quelques minutes plus tard). C'est elle que le bouton
« Mettre à jour » de l'application détecte. (Pousser une étiquette `v*` à la main fonctionne aussi.)

## Compiler soi-même

Prérequis : **CMake ≥ 3.21**, un compilateur **C++17**, **Qt ≥ 6.4** (modules Widgets, Svg, Concurrent, Network,
et Multimedia pour le son : aperçu du montage, lecture et enregistrement du studio audio — facultatif), et **FFmpeg ≥ 6.1** (`ffmpeg` + `ffprobe`) à l'exécution.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build        # tests unitaires
./build/Multitonic            # Windows : build\Multitonic.exe
```

- **Windows** : installez Qt 6 (MSVC 2022 64 bits) avec l'installeur Qt, puis ouvrez le dossier dans
  Visual Studio ou Qt Creator. Lancez `windeployqt` sur l'exécutable pour le rendre autonome.
- **Ubuntu/Debian** : `sudo apt install qt6-base-dev qt6-svg-dev qt6-multimedia-dev libgl-dev ffmpeg`.
- **macOS** : `brew install qt ffmpeg`.

FFmpeg est cherché dans le dossier de l'application, puis dans le `PATH`. Un autre dossier peut être
choisi dans **Paramètres**.

## Architecture

```
src/
├── main.cpp                 point d'entrée
├── app/                     fenêtre principale, accueil, paramètres
├── core/                    socle commun : thème, icônes, FFmpeg, mises à jour, registre d'outils
└── tools/
    ├── library/             dépôt de médias (modèle, dossier surveillé, filtres, cartes, page, YouTube)
    ├── converter/           convertisseur (réglages → arguments ffmpeg, file d'attente)
    ├── editor/              montage : projet, couleur (LUT 3D), graphe FFmpeg, aperçu, timeline, panneaux
    ├── audio/               studio audio : DSP, effets, pistes, lecture / enregistrement, vue multipiste
    ├── photo/               éditeur photo : document à calques, compositeur, réglages, filtres, outils, panneaux
    ├── studio/              studio de diffusion : scènes, sources, rendu, mixeur, sorties FFmpeg
    ├── schema/              plan de feu et régie : bibliothèque de matériel, document, scène, exports
    ├── downloader/          téléchargeur web : yt-dlp (vidéo/audio), images d'une page
    ├── audioconv/           convertisseur audio par lots
    ├── removebg/            détourage : ONNX Runtime chargé à la demande, matting, export
    ├── document/            Word vers PDF : LibreOffice, Word, moteur intégré (DOCX/ODT → PDF)
    ├── imaging/             base commune des outils d'images par lots, lecture/écriture (dont TGA)
    ├── fillkey/             Fill et Key pour la régie vidéo
    ├── resizer/             redimensionneur d'images (Lanczos 3)
    ├── temptaff/            suivi d'heures 35h : calculs, client REST Firestore, comptes, statistiques
    └── regie/               Régie Chauny : base data.js, stock de gélatines, calendrier de saison
web/temptaff/                site web TempTaff (un seul fichier HTML, Firebase), embarqué dans l'application
web/regie-chauny/            site Régie Chauny + data.js, la base partagée (gélatines, stock, planning)
resources/                   logo SVG, icônes, icône Windows
packaging/windows/           script de l'installeur (Inno Setup)
tests/                       tests unitaires (Qt Test)
```

### Ajouter un outil

1. Créez `src/tools/<mon-outil>/` avec une classe qui hérite de `mt::Tool` (nom, description, icône, couleur)
   et une page qui hérite de `mt::ToolPage`.
2. Ajoutez les fichiers dans `CMakeLists.txt`, ou dans un fichier `<mon-outil>.cmake` inclus par une ligne
   (comme `src/tools/audio/audio.cmake`, qui déclare aussi ses icônes et ses tests).
3. Enregistrez l'outil dans `ToolRegistry::registerBuiltinTools()` (`src/core/ToolRegistry.cpp`).

Il apparaît alors automatiquement dans la barre latérale et sur l'accueil. Les outils communiquent via
`AppEvents` (ex. `openToolRequested("converter", fichiers)`).

## Identité visuelle

- Logo : cinq barres d'égaliseur qui dessinent un **M**, avec une « note » au creux (`resources/logo/multitonic.svg`).
- Dégradé signature : violet `#8B5CF6` → indigo `#6366F1` → cyan `#22D3EE`.
- Thème sombre : fond `#0E1017`, surfaces `#171A24`, texte `#E8EAF0`.

## Licences

Le code de Multitonic appartient à son auteur. Les versions Windows embarquent une compilation **GPL**
de FFmpeg (BtbN/FFmpeg-Builds), distribuée comme programme séparé avec sa licence (`FFMPEG-LICENSE.txt`).
Qt est utilisé sous licence LGPL v3 (liaison dynamique).
ONNX Runtime (Microsoft, licence MIT) est livré à côté de l'exécutable sous Windows (`ONNXRUNTIME-LICENSE.txt`) ;
son en-tête C est dans `third_party/onnxruntime`. yt-dlp (Unlicense) et les modèles de détourage (projet rembg,
licences d'origine des modèles) sont téléchargés à la demande et ne sont pas inclus.
Les polices intégrées au montage vidéo viennent de Google Fonts et restent sous leur licence d'origine
(SIL Open Font License 1.1, ou Apache 2.0 pour Permanent Marker, Luckiest Guy et Satisfy) : voir
`resources/fonts/LICENSES.txt`.
