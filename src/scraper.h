#ifndef REELGTK_SCRAPER_H
#define REELGTK_SCRAPER_H

#include "app.h"

/* Search result from TMDB */
typedef struct {
  gint tmdb_id;
  gchar *title;
  gchar *original_title;
  gint year;
  gchar *poster_path;
  gchar *overview;
  gdouble vote_average;
  gdouble popularity;
  gint vote_count;
  gboolean is_tv;
} TmdbSearchResult;

/* Start background scraping of unmatched films */
void scraper_start_background(ReelApp *app);

/* Stop background scraping */
void scraper_stop(ReelApp *app);

typedef void (*ScraperProgressFunc)(ReelApp *app, gint done, gint total,
                                    const gchar *current_title,
                                    gpointer user_data);
typedef void (*ScraperDoneFunc)(ReelApp *app, gboolean canceled,
                                gpointer user_data);

/* Start background scraping of unmatched films with progress callbacks */
void scraper_start_background_with_progress(ReelApp *app,
                                            ScraperProgressFunc progress_cb,
                                            ScraperDoneFunc done_cb,
                                            gpointer user_data);

/* Search TMDB for a film (synchronous) */
GList *scraper_search_tmdb(ReelApp *app, const gchar *query, gint year);

/* Search TMDB for a TV series (synchronous) */
GList *scraper_search_tv(ReelApp *app, const gchar *query, gint year);

/* Lookup by IMDb ID (tt...) via TMDB /find */
GList *scraper_find_by_imdb_id(ReelApp *app, const gchar *imdb_id,
                               gboolean prefer_tv);

/* Direct lookup by TMDB movie/TV ID */
GList *scraper_lookup_by_tmdb_id(ReelApp *app, gint tmdb_id, gboolean is_tv);

/* Smart manual search supporting IMDb ID/URL, TMDB ID/URL, and title + year */
GList *scraper_search_manual(ReelApp *app, const gchar *raw_input,
                             gboolean prefer_tv);

/* Select best confident auto-match from TMDB search results (returns newly
 * copied TmdbSearchResult* or NULL if ambiguous/weak) */
TmdbSearchResult *scraper_select_best_auto_match(const gchar *query_title,
                                                 gint query_year,
                                                 gboolean is_tv,
                                                 GList *results);

/* Fetch full details and update film in database */
gboolean scraper_fetch_and_update(ReelApp *app, gint64 film_id, gint tmdb_id);

/* Download poster image */
gboolean scraper_download_poster(ReelApp *app, const gchar *poster_path,
                                 gint tmdb_id);

/* Free search result */
void tmdb_search_result_free(TmdbSearchResult *result);

#endif /* REELGTK_SCRAPER_H */
