<p align="center">
  <img src="resources/logo/multitonic.svg" width="128" alt="Logo Multitonic">
</p>

<h1 align="center">Multitonic</h1>
<p align="center"><b>La boîte à outils multimédia, en C++ / Qt 6.</b><br>
Rangez, analysez et convertissez vos vidéos au même endroit.</p>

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

1. Augmentez `VERSION` dans `CMakeLists.txt` (ex. `0.2.0` → `0.3.0`).
2. Fusionnez sur `main`.

Le workflow publie alors automatiquement une **Release** `v0.3.0` avec l'installeur. C'est elle que le bouton
« Mettre à jour » de l'application détecte. (Pousser une étiquette `v*` à la main fonctionne aussi.)

## Compiler soi-même

Prérequis : **CMake ≥ 3.21**, un compilateur **C++17**, **Qt ≥ 6.4** (modules Widgets, Svg, Concurrent, Network),
et **FFmpeg** (`ffmpeg` + `ffprobe`) à l'exécution.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build        # tests unitaires
./build/Multitonic            # Windows : build\Multitonic.exe
```

- **Windows** : installez Qt 6 (MSVC 2022 64 bits) avec l'installeur Qt, puis ouvrez le dossier dans
  Visual Studio ou Qt Creator. Lancez `windeployqt` sur l'exécutable pour le rendre autonome.
- **Ubuntu/Debian** : `sudo apt install qt6-base-dev qt6-svg-dev libgl-dev ffmpeg`.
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
    └── converter/           convertisseur (réglages → arguments ffmpeg, file d'attente)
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
