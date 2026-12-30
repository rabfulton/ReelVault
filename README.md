# ReelVault

A native GTK3 application for browsing and launching your local film collection. Requires a TMDB API key to fetch film details.

> **Looking for a Qt 6 version?** Check out [ReelVault Qt](https://github.com/rabfulton/reelvault-qt) (also on the AUR as [`reelvault-qt`](https://aur.archlinux.org/packages/reelvault-qt)), which uses the exact same database and settings format.

![ReelVault screenshot](screenshots/screenshot.png)

## Features

- **Poster Grid:** Browse your film collection with cover art scraped from TMDB
- **Metadata:** View cast, crew, ratings, plot summaries, and more
- **Filtering:** Filter by genre and year
- **Sorting:** Sort by title, year, rating, date added
- **External Player:** Launch films in your preferred video player
- **Manual Matching:** Fix incorrect matches or identify unrecognized films

## Installation

### Arch Linux (AUR)

- Package: https://aur.archlinux.org/packages/reelvault

Using an AUR helper:
```bash
yay -S reelvault
```

### Debian/Ubuntu (.deb)

Download the `.deb` from GitHub Releases, then install it:
```bash
sudo apt install ./reelvault_*.deb
```

### Fedora/RHEL (.rpm)

Download the `.rpm` from GitHub Releases, then install it:
```bash
sudo dnf install ./reelvault-*.rpm
```

## Running

```bash
reelvault
```

On first run, you'll be prompted to:
1. Enter your TMDB API key (get one free at https://www.themoviedb.org/settings/api)
2. Add your film library directories

The config file is stored here: `~/.config/reelvault/config.ini`

You can also set the TMDB metadata language in **Settings** using a locale code
such as `en-US`, `es-ES`, or `fr-FR`. If left blank, ReelVault defaults to
`en-US`.

## Advanced Search

The search bar supports `key:value` tokens (prefix any token with `-` to exclude it) combined with plain text:

- **Title & Plot:** `title:dune`, `plot:"time travel"`, plain text searches the title
- **Year & Decade:** `year:1999`, `year:1990-1999`, `year:>=2015`, `year:<1980`, `year:90s`, `decade:80s`, `decade:1990s`
- **People & Genres:** `actor:"Jason Momoa"` (or `cast:`), `director:"Denis Villeneuve"`, `genre:sci-fi`, `genre:comedy`
- **Rating & Runtime:** `rating:>=8`, `rating:8+`, `rating:7-8.5`, `runtime:<90`, `runtime:<=1h45m`, `runtime:90-120`
- **Library Management:** `type:movie` / `type:tv`, `status:unmatched` / `status:matched` / `status:manual` (or `is:unmatched`, `is:tv`), `path:4k` (or `file:`), `imdb:tt0133093`, `tmdb:326`

Examples:
```text
actor:"Jason Momoa" dune
director:villeneuve decade:2010s rating:>=7.5
genre:sci-fi runtime:<2h -type:tv
status:unmatched path:Series
```

## Building From Source

### Dependencies

- GTK 3.0
- SQLite 3
- libcurl
- json-c
- libjpeg-turbo (libturbojpeg)

#### Arch Linux
```bash
sudo pacman -S base-devel gtk3 sqlite curl json-c libjpeg-turbo
```

#### Debian/Ubuntu
```bash
sudo apt install build-essential pkg-config libgtk-3-dev libsqlite3-dev libcurl4-openssl-dev libjson-c-dev libturbojpeg0-dev
```

### Build

```bash
make
```

### Run

```bash
./reelvault
```

## License

MIT