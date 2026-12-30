#ifndef REELGTK_SCANNER_H
#define REELGTK_SCANNER_H

#include "app.h"

typedef enum {
  EXTERNAL_ID_NONE = 0,
  EXTERNAL_ID_IMDB = 1,
  EXTERNAL_ID_TMDB_MOVIE = 2,
  EXTERNAL_ID_TMDB_TV = 3
} ExternalIdKind;

typedef struct {
  ExternalIdKind kind;
  gchar *imdb_id;
  gint tmdb_id;
} ExternalIdHint;

void external_id_hint_clear(ExternalIdHint *hint);

/* Scan a directory for video files and add to database */
gint scanner_scan_directory(ReelApp *app, const gchar *path);

/* Parse a filename (or folder name) to extract title and year */
gboolean scanner_parse_filename(const gchar *filename, gchar **title,
                                gint *year);

/* Attempt to extract title and year from immediate parent folder */
gboolean scanner_parse_parent_folder_fallback(const gchar *file_path,
                                              gchar **title, gint *year);

/* Detect embedded IMDb/TMDB IDs in filename, parent folder, or sidecar .nfo */
gboolean scanner_detect_external_id(const gchar *file_path, gboolean prefer_tv,
                                    ExternalIdHint *out_hint);

#endif /* REELGTK_SCANNER_H */
