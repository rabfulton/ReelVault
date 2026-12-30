#ifndef REELGTK_UTILS_H
#define REELGTK_UTILS_H

#include <glib.h>
#include <gdk-pixbuf/gdk-pixbuf.h>

/* Normalize a title string (replace dots/underscores, strip release tags with
 * word boundaries, trim) */
gchar *utils_normalize_title(const gchar *raw);

/* Clean a title/filename/path for TMDB search queries (strips S01-S12, year
 * ranges like 1988-2020, S01E01, Complete Series, etc.) */
gchar *utils_clean_tmdb_query(const gchar *query);

/* Normalize a title for accent/punctuation-insensitive comparison */
gchar *utils_normalize_for_compare(const gchar *text);

/* Similarity ratio in [0.0, 1.0] combining Levenshtein + token overlap */
gdouble utils_title_similarity(const gchar *a, const gchar *b);

/* Format runtime as "Xh Ym" */
gchar *utils_format_runtime(gint minutes);

/* Load an image at scale, with a fallback path for rare multi-scan baseline
 * JPEGs. If preserve_aspect is TRUE, scales to fit within width/height. */
GdkPixbuf *utils_pixbuf_new_from_file_at_scale_safe(const gchar *path,
                                                    gint width, gint height,
                                                    gboolean preserve_aspect,
                                                    GError **error);

#endif /* REELGTK_UTILS_H */
