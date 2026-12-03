<p align="center">
  <img src="resources/logo/multitonic.svg" width="128" alt="Logo Multitonic">
</p>

<h1 align="center">Multitonic</h1>
<p align="center"><b>La boîte à outils multimédia, en C++ / Qt 6.</b><br>
Rangez, convertissez et montez vos vidéos au même endroit.</p>

![Accueil](docs/screenshots/accueil.png)

## Outils

### 🎞️ Dépôt de vidéos
Une bibliothèque pour toutes vos vidéos.

- Import par fichiers, par dossier entier (récursif) ou par **glisser-déposer**.
- Option pour **copier** les vidéos dans le dossier du dépôt, ou simplement les référencer là où elles sont.
- **Miniatures** générées automatiquement, durée affichée sur chaque carte, taille des cartes réglable.
- Fiche détaillée : résolution, **balayage (entrelacé / progressif)**, cadence, codecs, débit, taille…
- Titre modifiable, **étiquettes**, **favoris**, recherche instantanée (titre, étiquette, codec, « 1080i »…), tris.
- Détection des fichiers déplacés ou supprimés.
- « Convertir » envoie directement la sélection au convertisseur.

![Dépôt de vidéos](docs/screenshots/depot-videos.png)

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
- **Transitions** : fondu enchaîné, fondu au noir ou au blanc, balayages, glissements, cercle, zoom.
- **Textes et titres** : police, taille, couleur, contour, ombre, étiquette de fond, animations (fondu, pop,
  glissement). On les place en les faisant glisser directement dans l'aperçu.
- **Musique / voix off** sur la piste audio, avec volume et fondus d'entrée et de sortie, mixée au son des clips.
- **Aperçu en direct** avec le son, lecture / pause (`Espace`), image par image (`←` `→`), qualité réglable.
- **Formats** : 16:9, 9:16 (TikTok, Reels, Shorts), 1:1, 4:5, 4:3, 21:9 ; 24 à 60 i/s.
- **Export** en MP4, MOV ou MKV, de 720p à 4K, en H.264, H.265 ou H.264 NVIDIA, avec progression ;
  la vidéo peut être ajoutée automatiquement au dépôt.
- **Projets** `.mtproj` enregistrables, et sauvegarde automatique : rien n'est perdu à la fermeture.

![Montage vidéo](docs/screenshots/montage-video.png)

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

### ⚙️ Paramètres
- **Apparence** : thème sombre, clair ou celui du système, 7 couleurs d'accent, taille du texte, interface compacte.
  Les changements s'appliquent immédiatement.
- **Mises à jour** : bouton « Rechercher une mise à jour ». Sous Windows, « Mettre à jour » télécharge le nouvel
  installeur, l'installe et relance Multitonic. Vérification automatique au démarrage (désactivable).
- **FFmpeg** et dossier du dépôt.

![Thème clair](docs/screenshots/theme-clair.png)

## Installation (Windows)

Chaque push sur `main` et chaque pull request lance le workflow **Build** (onglet *Actions*).
L'artefact **Multitonic-Windows** contient :

- `Multitonic-Setup.exe` : installeur (choix du dossier, raccourcis Bureau et menu Démarrer) ;
- `Multitonic-portable.zip` : version portable, sans installation.

FFmpeg est inclus dans les deux.

### Publier une nouvelle version

1. Augmentez `VERSION` dans `CMakeLists.txt` (ex. `0.3.0` → `0.4.0`).
2. Fusionnez sur `main`.

Le workflow publie alors automatiquement une **Release** `v0.4.0` avec l'installeur. C'est elle que le bouton
« Mettre à jour » de l'application détecte. (Pousser une étiquette `v*` à la main fonctionne aussi.)

## Compiler soi-même

Prérequis : **CMake ≥ 3.21**, un compilateur **C++17**, **Qt ≥ 6.4** (modules Widgets, Svg, Concurrent, Network,
et Multimedia pour le son de l'aperçu du montage, facultatif), et **FFmpeg ≥ 6.1** (`ffmpeg` + `ffprobe`) à l'exécution.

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
    ├── library/             dépôt de vidéos (modèle, filtres, cartes, page)
    ├── converter/           convertisseur (réglages → arguments ffmpeg, file d'attente)
    └── editor/              montage : projet, couleur (LUT 3D), graphe FFmpeg, aperçu, timeline, panneaux
resources/                   logo SVG, icônes, icône Windows
packaging/windows/           script de l'installeur (Inno Setup)
tests/                       tests unitaires (Qt Test)
```

### Ajouter un outil

1. Créez `src/tools/<mon-outil>/` avec une classe qui hérite de `mt::Tool` (nom, description, icône, couleur)
   et une page qui hérite de `mt::ToolPage`.
2. Ajoutez les fichiers dans `CMakeLists.txt`.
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
