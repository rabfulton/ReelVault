/*
 * ReelGTK - TMDB Scraper
 * Fetches film metadata and posters from The Movie Database API
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Disable curl typecheck macros that conflict with GLib's __extension__ usage
 */
#define CURL_DISABLE_TYPECHECK 1
#include <curl/curl.h>
#include <json-c/json.h>
#include <gdk-pixbuf/gdk-pixbuf.h>

/* Include our headers after curl to avoid macro conflicts */
#include "config.h"
#include "db.h"
#include "scanner.h"
#include "scraper.h"
#include "utils.h"

#define TMDB_API_BASE "https://api.themoviedb.org/3"
#define TMDB_IMAGE_BASE "https://image.tmdb.org/t/p"

/* Curl write callback */
typedef struct {
  char *data;
  size_t size;
} CurlBuffer;

static size_t my_write_callback(void *contents, size_t size, size_t nmemb,
                                void *userp) {
  size_t realsize = size * nmemb;
  CurlBuffer *buf = (CurlBuffer *)userp;

  buf->data = g_realloc(buf->data, buf->size + realsize + 1);
  memcpy(&(buf->data[buf->size]), contents, realsize);
  buf->size += realsize;
  buf->data[buf->size] = 0;

  return realsize;
}

static char *http_get(const char *url) {
  CURL *curl = curl_easy_init();
  if (!curl)
    return NULL;

  CurlBuffer buf = {NULL, 0};

  curl_easy_setopt(curl, CURLOPT_URL, url);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, my_write_callback);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &buf);
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
  curl_easy_setopt(curl, CURLOPT_USERAGENT, "ReelVault/1.0");

  CURLcode res = curl_easy_perform(curl);
  curl_easy_cleanup(curl);

  if (res != CURLE_OK) {
    g_free(buf.data);
    return NULL;
  }

  return buf.data;
}

static gboolean download_file(const char *url, const char *dest_path) {
  CURL *curl = curl_easy_init();
  if (!curl)
    return FALSE;

  FILE *fp = fopen(dest_path, "wb");
  if (!fp) {
    curl_easy_cleanup(curl);
    return FALSE;
  }

  curl_easy_setopt(curl, CURLOPT_URL, url);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, fp);
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
  curl_easy_setopt(curl, CURLOPT_USERAGENT, "ReelVault/1.0");

  CURLcode res = curl_easy_perform(curl);

  fclose(fp);
  curl_easy_cleanup(curl);

  if (res != CURLE_OK) {
    unlink(dest_path);
    return FALSE;
  }

  return TRUE;
}

static gchar *clean_tmdb_query(const gchar *query) {
  return utils_clean_tmdb_query(query);
}

static gchar *tmdb_encoded_language(ReelApp *app) {
  const gchar *configured =
      (app && app->tmdb_language && strlen(app->tmdb_language) > 0)
          ? app->tmdb_language
          : TMDB_DEFAULT_LANGUAGE;
  gchar *normalized = g_strdup(configured);
  g_strstrip(normalized);
  for (gchar *p = normalized; *p; p++) {
    if (*p == '_') {
      *p = '-';
    }
  }
  if (normalized[0] == '\0') {
    g_free(normalized);
    normalized = g_strdup(TMDB_DEFAULT_LANGUAGE);
  }

  CURL *curl = curl_easy_init();
  if (!curl) {
    return normalized;
  }

  char *encoded = curl_easy_escape(curl, normalized, 0);
  curl_easy_cleanup(curl);
  if (!encoded) {
    return normalized;
  }

  gchar *ret = g_strdup(encoded);
  curl_free(encoded);
  g_free(normalized);
  return ret;
}

static void scraper_reset_film_associations(ReelApp *app, gint64 film_id) {
  if (!app)
    return;
  if (!db_film_clear_associations(app, film_id)) {
    g_printerr("Failed to clear existing associations for film %ld\n",
               (long)film_id);
  }
  /* Clearing links can remove genres from active filters even before we add
     replacement values from the new fetch. */
  app->genres_dirty = TRUE;
}

GList *scraper_search_tmdb(ReelApp *app, const gchar *query, gint year) {
  if (!app->tmdb_api_key || strlen(app->tmdb_api_key) == 0) {
    g_printerr("No TMDB API key configured\n");
    return NULL;
  }

  /* URL encode query */
  gchar *clean_query = clean_tmdb_query(query);
  if (!clean_query || strlen(clean_query) == 0) {
    g_free(clean_query);
    return NULL;
  }
  CURL *curl = curl_easy_init();
  char *encoded_query = curl_easy_escape(curl, clean_query, 0);
  curl_easy_cleanup(curl);
  g_free(clean_query);

  /* Build URL */
  gchar *url;
  gchar *encoded_language = tmdb_encoded_language(app);
  if (year > 0) {
    url =
        g_strdup_printf("%s/search/movie?api_key=%s&query=%s&year=%d&language=%s",
                        TMDB_API_BASE, app->tmdb_api_key, encoded_query, year,
                        encoded_language);
  } else {
    url = g_strdup_printf("%s/search/movie?api_key=%s&query=%s&language=%s",
                          TMDB_API_BASE, app->tmdb_api_key, encoded_query,
                          encoded_language);
  }
  curl_free(encoded_query);
  g_free(encoded_language);

  /* Fetch results */
  char *json_str = http_get(url);
  g_free(url);

  if (!json_str) {
    g_printerr("Failed to search TMDB\n");
    return NULL;
  }

  /* Parse JSON */
  struct json_object *root = json_tokener_parse(json_str);
  g_free(json_str);

  if (!root) {
    g_printerr("Failed to parse TMDB response\n");
    return NULL;
  }

  GList *results = NULL;

  struct json_object *results_array;
  if (json_object_object_get_ex(root, "results", &results_array)) {
    int len = json_object_array_length(results_array);
    for (int i = 0; i < len && i < 10; i++) {
      struct json_object *item = json_object_array_get_idx(results_array, i);

      TmdbSearchResult *result = g_new0(TmdbSearchResult, 1);

      struct json_object *val;
      if (json_object_object_get_ex(item, "id", &val)) {
        result->tmdb_id = json_object_get_int(val);
      }
      if (json_object_object_get_ex(item, "title", &val)) {
        result->title = g_strdup(json_object_get_string(val));
      }
      if (json_object_object_get_ex(item, "original_title", &val)) {
        result->original_title = g_strdup(json_object_get_string(val));
      }
      if (json_object_object_get_ex(item, "release_date", &val)) {
        const char *date = json_object_get_string(val);
        if (date && strlen(date) >= 4) {
          result->year = atoi(date);
        }
      }
      if (json_object_object_get_ex(item, "poster_path", &val)) {
        const char *path = json_object_get_string(val);
        if (path) {
          result->poster_path = g_strdup(path);
        }
      }
      if (json_object_object_get_ex(item, "overview", &val)) {
        result->overview = g_strdup(json_object_get_string(val));
      }
      if (json_object_object_get_ex(item, "vote_average", &val)) {
        result->vote_average = json_object_get_double(val);
      }
      if (json_object_object_get_ex(item, "popularity", &val)) {
        result->popularity = json_object_get_double(val);
      }
      if (json_object_object_get_ex(item, "vote_count", &val)) {
        result->vote_count = json_object_get_int(val);
      }
      result->is_tv = FALSE;

      results = g_list_append(results, result);
    }
  }

  json_object_put(root);
  return results;
}

/* TV Search */
GList *scraper_search_tv(ReelApp *app, const gchar *query, gint year) {
  if (!app->tmdb_api_key || strlen(app->tmdb_api_key) == 0)
    return NULL;

  gchar *clean_query = clean_tmdb_query(query);
  if (!clean_query || strlen(clean_query) == 0) {
    g_free(clean_query);
    return NULL;
  }

  CURL *curl = curl_easy_init();
  char *encoded_query = curl_easy_escape(curl, clean_query, 0);
  curl_easy_cleanup(curl);
  g_free(clean_query);

  gchar *url;
  gchar *encoded_language = tmdb_encoded_language(app);
  if (year > 0) {
    url = g_strdup_printf(
        "%s/search/tv?api_key=%s&query=%s&first_air_date_year=%d&language=%s",
        TMDB_API_BASE, app->tmdb_api_key, encoded_query, year,
        encoded_language);
  } else {
    url = g_strdup_printf("%s/search/tv?api_key=%s&query=%s&language=%s",
                          TMDB_API_BASE, app->tmdb_api_key, encoded_query,
                          encoded_language);
  }
  curl_free(encoded_query);
  g_free(encoded_language);

  char *json_str = http_get(url);
  g_free(url);

  if (!json_str)
    return NULL;

  struct json_object *root = json_tokener_parse(json_str);
  g_free(json_str);

  if (!root)
    return NULL;

  GList *results = NULL;
  struct json_object *results_array;
  if (json_object_object_get_ex(root, "results", &results_array)) {
    int len = json_object_array_length(results_array);
    for (int i = 0; i < len && i < 10; i++) {
      struct json_object *item = json_object_array_get_idx(results_array, i);
      TmdbSearchResult *result = g_new0(TmdbSearchResult, 1);
      struct json_object *val;

      if (json_object_object_get_ex(item, "id", &val))
        result->tmdb_id = json_object_get_int(val);
      if (json_object_object_get_ex(item, "name", &val))
        result->title = g_strdup(json_object_get_string(val));
      if (json_object_object_get_ex(item, "original_name", &val))
        result->original_title = g_strdup(json_object_get_string(val));
      if (json_object_object_get_ex(item, "first_air_date", &val)) {
        const char *date = json_object_get_string(val);
        if (date && strlen(date) >= 4)
          result->year = atoi(date);
      }
      if (json_object_object_get_ex(item, "poster_path", &val)) {
        const char *path = json_object_get_string(val);
        if (path)
          result->poster_path = g_strdup(path);
      }
      if (json_object_object_get_ex(item, "overview", &val))
        result->overview = g_strdup(json_object_get_string(val));
      if (json_object_object_get_ex(item, "vote_average", &val))
        result->vote_average = json_object_get_double(val);
      if (json_object_object_get_ex(item, "popularity", &val))
        result->popularity = json_object_get_double(val);
      if (json_object_object_get_ex(item, "vote_count", &val))
        result->vote_count = json_object_get_int(val);
      result->is_tv = TRUE;

      results = g_list_append(results, result);
    }
  }
  json_object_put(root);
  return results;
}

static TmdbSearchResult *parse_tmdb_result_item(struct json_object *item,
                                                gboolean is_tv) {
  if (!item)
    return NULL;
  struct json_object *val = NULL;
  gint id = 0;
  if (json_object_object_get_ex(item, "id", &val))
    id = json_object_get_int(val);
  if (id <= 0)
    return NULL;

  TmdbSearchResult *r = g_new0(TmdbSearchResult, 1);
  r->tmdb_id = id;
  r->is_tv = is_tv;

  if (json_object_object_get_ex(item, is_tv ? "name" : "title", &val))
    r->title = g_strdup(json_object_get_string(val));
  if (json_object_object_get_ex(item,
                                is_tv ? "original_name" : "original_title",
                                &val))
    r->original_title = g_strdup(json_object_get_string(val));
  if (json_object_object_get_ex(
          item, is_tv ? "first_air_date" : "release_date", &val)) {
    const char *date = json_object_get_string(val);
    if (date && strlen(date) >= 4)
      r->year = atoi(date);
  }
  if (json_object_object_get_ex(item, "poster_path", &val)) {
    const char *path = json_object_get_string(val);
    if (path)
      r->poster_path = g_strdup(path);
  }
  if (json_object_object_get_ex(item, "overview", &val))
    r->overview = g_strdup(json_object_get_string(val));
  if (json_object_object_get_ex(item, "vote_average", &val))
    r->vote_average = json_object_get_double(val);
  if (json_object_object_get_ex(item, "popularity", &val))
    r->popularity = json_object_get_double(val);
  if (json_object_object_get_ex(item, "vote_count", &val))
    r->vote_count = json_object_get_int(val);
  return r;
}

GList *scraper_find_by_imdb_id(ReelApp *app, const gchar *imdb_id,
                               gboolean prefer_tv) {
  if (!app || !app->tmdb_api_key || !*app->tmdb_api_key || !imdb_id ||
      !*imdb_id)
    return NULL;

  gchar *encoded_language = tmdb_encoded_language(app);
  gchar *url = g_strdup_printf(
      "%s/find/%s?api_key=%s&external_source=imdb_id&language=%s",
      TMDB_API_BASE, imdb_id, app->tmdb_api_key, encoded_language);
  g_free(encoded_language);

  char *json_str = http_get(url);
  g_free(url);
  if (!json_str)
    return NULL;

  struct json_object *root = json_tokener_parse(json_str);
  g_free(json_str);
  if (!root)
    return NULL;

  GList *results = NULL;
  const char *order[2] = {prefer_tv ? "tv_results" : "movie_results",
                          prefer_tv ? "movie_results" : "tv_results"};
  gboolean flags[2] = {prefer_tv, !prefer_tv};

  for (int pass = 0; pass < 2; pass++) {
    struct json_object *arr = NULL;
    if (json_object_object_get_ex(root, order[pass], &arr) && arr) {
      int len = json_object_array_length(arr);
      for (int i = 0; i < len; i++) {
        TmdbSearchResult *r =
            parse_tmdb_result_item(json_object_array_get_idx(arr, i), flags[pass]);
        if (r)
          results = g_list_append(results, r);
      }
    }
  }

  json_object_put(root);
  return results;
}

GList *scraper_lookup_by_tmdb_id(ReelApp *app, gint tmdb_id, gboolean is_tv) {
  if (!app || !app->tmdb_api_key || !*app->tmdb_api_key || tmdb_id <= 0)
    return NULL;

  gchar *encoded_language = tmdb_encoded_language(app);
  gchar *url = g_strdup_printf("%s/%s/%d?api_key=%s&language=%s", TMDB_API_BASE,
                               is_tv ? "tv" : "movie", tmdb_id,
                               app->tmdb_api_key, encoded_language);
  g_free(encoded_language);

  char *json_str = http_get(url);
  g_free(url);
  if (!json_str)
    return NULL;

  struct json_object *root = json_tokener_parse(json_str);
  g_free(json_str);
  if (!root)
    return NULL;

  GList *results = NULL;
  TmdbSearchResult *r = parse_tmdb_result_item(root, is_tv);
  if (r)
    results = g_list_append(results, r);
  json_object_put(root);
  return results;
}

GList *scraper_search_manual(ReelApp *app, const gchar *raw_input,
                             gboolean prefer_tv) {
  if (!app || !raw_input || !*raw_input)
    return NULL;

  gchar *trimmed = g_strdup(raw_input);
  g_strstrip(trimmed);
  if (!*trimmed) {
    g_free(trimmed);
    return NULL;
  }

  /* 1. IMDb ID or URL */
  GRegex *re_imdb = g_regex_new("(?:^|[^a-zA-Z0-9])(tt\\d{6,10})(?:$|[^0-9])",
                                G_REGEX_CASELESS, 0, NULL);
  GMatchInfo *mi = NULL;
  if (g_regex_match(re_imdb, trimmed, 0, &mi)) {
    gchar *id = g_match_info_fetch(mi, 1);
    gchar *lower = g_ascii_strdown(id, -1);
    g_free(id);
    g_match_info_free(mi);
    g_regex_unref(re_imdb);
    g_free(trimmed);
    GList *res = scraper_find_by_imdb_id(app, lower, prefer_tv);
    g_free(lower);
    return res;
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_imdb);

  /* 2. TMDB URL */
  GRegex *re_url = g_regex_new("themoviedb\\.org/(movie|tv)/(\\d+)",
                               G_REGEX_CASELESS, 0, NULL);
  mi = NULL;
  if (g_regex_match(re_url, trimmed, 0, &mi)) {
    gchar *tp = g_match_info_fetch(mi, 1);
    gchar *ids = g_match_info_fetch(mi, 2);
    gboolean is_tv = (g_ascii_strcasecmp(tp, "tv") == 0);
    gint id = atoi(ids);
    g_free(tp);
    g_free(ids);
    g_match_info_free(mi);
    g_regex_unref(re_url);
    g_free(trimmed);
    return scraper_lookup_by_tmdb_id(app, id, is_tv);
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_url);

  /* 3. Explicit tmdb: prefix (tmdb:603, tmdb:movie:603, tmdb:tv:1396) */
  GRegex *re_pfx = g_regex_new("^tmdb\\s*:\\s*(?:(movie|tv)\\s*:\\s*)?(\\d+)$",
                               G_REGEX_CASELESS, 0, NULL);
  mi = NULL;
  if (g_regex_match(re_pfx, trimmed, 0, &mi)) {
    gchar *tp = g_match_info_fetch(mi, 1);
    gchar *ids = g_match_info_fetch(mi, 2);
    gboolean is_tv =
        (tp && *tp) ? (g_ascii_strcasecmp(tp, "tv") == 0) : prefer_tv;
    gint id = atoi(ids);
    g_free(tp);
    g_free(ids);
    g_match_info_free(mi);
    g_regex_unref(re_pfx);
    g_free(trimmed);
    return scraper_lookup_by_tmdb_id(app, id, is_tv);
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_pfx);

  /* 4. Title with optional trailing year like "Dune (2021)" */
  gchar *query_title = NULL;
  gint year = 0;
  GRegex *re_year =
      g_regex_new("^(.+?)\\s+[\\(\\[]?((?:19|20)\\d{2})[\\)\\]]?$", 0, 0, NULL);
  mi = NULL;
  if (g_regex_match(re_year, trimmed, 0, &mi)) {
    gchar *tpart = g_match_info_fetch(mi, 1);
    gchar *ypart = g_match_info_fetch(mi, 2);
    g_strstrip(tpart);
    if (*tpart) {
      query_title = tpart;
      year = atoi(ypart);
    } else {
      g_free(tpart);
    }
    g_free(ypart);
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_year);

  GList *res = NULL;
  if (query_title && year > 0) {
    res = prefer_tv ? scraper_search_tv(app, query_title, year)
                    : scraper_search_tmdb(app, query_title, year);
    if (!res) {
      res = prefer_tv ? scraper_search_tv(app, trimmed, 0)
                      : scraper_search_tmdb(app, trimmed, 0);
    }
  } else {
    res = prefer_tv ? scraper_search_tv(app, trimmed, 0)
                    : scraper_search_tmdb(app, trimmed, 0);
  }

  g_free(query_title);
  g_free(trimmed);
  return res;
}

static gboolean fetch_tv_season_details(ReelApp *app, Film *film,
                                        gint show_id) {
  gchar *encoded_language = tmdb_encoded_language(app);
  gchar *url =
      g_strdup_printf("%s/tv/%d/season/%d?api_key=%s&language=%s", TMDB_API_BASE,
                      show_id, film->season_number, app->tmdb_api_key,
                      encoded_language);

  char *json_str = http_get(url);
  g_free(url);
  g_free(encoded_language);
  if (!json_str)
    return FALSE;

  struct json_object *root = json_tokener_parse(json_str);
  g_free(json_str);
  if (!root)
    return FALSE;

  struct json_object *val;
  const char *season_name = NULL;
  if (json_object_object_get_ex(root, "name", &val)) {
    season_name = json_object_get_string(val);
  }

  if (json_object_object_get_ex(root, "overview", &val)) {
    const char *overview = json_object_get_string(val);
    if (overview && strlen(overview) > 0) {
      g_free(film->plot);
      film->plot = g_strdup(overview);
    }
  }

  if (json_object_object_get_ex(root, "air_date", &val)) {
    const char *date = json_object_get_string(val);
    if (date && strlen(date) >= 4)
      film->year = atoi(date);
  }

  /* Prefer a stable "Show Name - Season X" title. Season endpoint doesn't
     include the show name, so fetch it separately. */
  if (app->tmdb_api_key) {
    gchar *encoded_show_language = tmdb_encoded_language(app);
    gchar *show_url =
        g_strdup_printf("%s/tv/%d?api_key=%s&language=%s", TMDB_API_BASE,
                        show_id, app->tmdb_api_key, encoded_show_language);
    char *show_json = http_get(show_url);
    g_free(show_url);
    g_free(encoded_show_language);

    if (show_json) {
      struct json_object *show_root = json_tokener_parse(show_json);
      g_free(show_json);
      if (show_root) {
        /* Replace any previously linked associations with this fetch's
           localized data. */
        scraper_reset_film_associations(app, film->id);

        const char *show_name = NULL;
        if (json_object_object_get_ex(show_root, "name", &val)) {
          show_name = json_object_get_string(val);
        }

        /* Copy show-level genres onto this season so genre filtering works for TV. */
        struct json_object *show_genres = NULL;
        if (json_object_object_get_ex(show_root, "genres", &show_genres) &&
            show_genres) {
          int glen = json_object_array_length(show_genres);
          for (int i = 0; i < glen; i++) {
            struct json_object *genre =
                json_object_array_get_idx(show_genres, i);
            if (!genre)
              continue;
            struct json_object *name_val = NULL;
            if (json_object_object_get_ex(genre, "name", &name_val)) {
              const char *gname = json_object_get_string(name_val);
              if (gname && *gname) {
                db_genre_add_to_film(app, film->id, gname);
                app->genres_dirty = TRUE;
              }
            }
          }
        }

        if (show_name && *show_name) {
          const char *sn = (season_name && *season_name) ? season_name : NULL;
          gchar *fallback = NULL;
          if (!sn) {
            if (film->season_number == 0) {
              sn = "Specials";
            } else {
              fallback = g_strdup_printf("Season %d", film->season_number);
              sn = fallback;
            }
          }

          g_free(film->title);
          film->title = g_strdup_printf("%s - %s", show_name, sn);
          g_free(fallback);
        }
        json_object_put(show_root);
      }
    }
  }

  /* Poster */
  if (json_object_object_get_ex(root, "poster_path", &val)) {
    const char *poster_path = json_object_get_string(val);
    /* Use a namespaced filename to avoid collisions with movie IDs and between
     * seasons of the same show. */
    if (poster_path) {
      gchar *url = g_strdup_printf("%s/w500%s", TMDB_IMAGE_BASE, poster_path);
      gchar *dest = g_build_filename(
          app->poster_cache_path,
          g_strdup_printf("tv_%d_s%d.jpg", show_id, film->season_number), NULL);
      gboolean ok = download_file(url, dest);
      g_free(url);

      if (ok) {
        g_free(film->poster_path);
        film->poster_path = dest; /* Takes ownership */
        gchar *thumb = g_build_filename(
            app->poster_cache_path,
            g_strdup_printf("tv_%d_s%d_thumb.jpg", show_id, film->season_number),
            NULL);
        /* Always refresh thumb to avoid stale/wrong grid posters. */
        GError *thumb_err = NULL;
        GdkPixbuf *pixbuf = utils_pixbuf_new_from_file_at_scale_safe(
            dest, POSTER_THUMB_WIDTH, POSTER_THUMB_HEIGHT, TRUE, &thumb_err);
        if (pixbuf) {
          gdk_pixbuf_save(pixbuf, thumb, "jpeg", &thumb_err, "quality", "85",
                          NULL);
          g_object_unref(pixbuf);
        }
        if (thumb_err)
          g_error_free(thumb_err);
        g_free(thumb);
      } else {
        g_free(dest);
      }
    }
  }

  film->tmdb_id = show_id;
  film->match_status = MATCH_STATUS_AUTO;

  db_film_update(app, film);

  /* Episodes */
  struct json_object *episodes;
  if (json_object_object_get_ex(root, "episodes", &episodes)) {
    int len = json_object_array_length(episodes);
    GList *local_episodes = db_episodes_get_for_season(app, film->id);

    for (int i = 0; i < len; i++) {
      struct json_object *ep_json = json_object_array_get_idx(episodes, i);
      int ep_num = 0;
      if (json_object_object_get_ex(ep_json, "episode_number", &val))
        ep_num = json_object_get_int(val);

      for (GList *l = local_episodes; l != NULL; l = l->next) {
        Episode *local_ep = (Episode *)l->data;
        if (local_ep->episode_number == ep_num) {
          if (json_object_object_get_ex(ep_json, "name", &val)) {
            g_free(local_ep->title);
            local_ep->title = g_strdup(json_object_get_string(val));
          }
          if (json_object_object_get_ex(ep_json, "overview", &val)) {
            g_free(local_ep->plot);
            local_ep->plot = g_strdup(json_object_get_string(val));
          }
          if (json_object_object_get_ex(ep_json, "runtime", &val))
            local_ep->runtime_minutes = json_object_get_int(val);
          if (json_object_object_get_ex(ep_json, "id", &val))
            local_ep->tmdb_id = json_object_get_int(val);
          if (json_object_object_get_ex(ep_json, "air_date", &val)) {
            g_free(local_ep->air_date);
            local_ep->air_date = g_strdup(json_object_get_string(val));
          }
          db_episode_update(app, local_ep);
          break;
        }
      }
    }
    g_list_free_full(local_episodes, (GDestroyNotify)episode_free);
  }

  json_object_put(root);
  return TRUE;
}

gboolean scraper_fetch_and_update(ReelApp *app, gint64 film_id, gint tmdb_id) {
  if (!app->tmdb_api_key)
    return FALSE;

  Film *film = db_film_get_by_id(app, film_id);
  if (!film)
    return FALSE;

  if (film->media_type == MEDIA_TV_SEASON) {
    gboolean ret = fetch_tv_season_details(app, film, tmdb_id);
    film_free(film);
    return ret;
  }

  /* Fetch movie details with credits */
  gchar *encoded_language = tmdb_encoded_language(app);
  gchar *url =
      g_strdup_printf("%s/movie/%d?api_key=%s&append_to_response=credits&language=%s",
                      TMDB_API_BASE, tmdb_id, app->tmdb_api_key,
                      encoded_language);
  g_free(encoded_language);

  char *json_str = http_get(url);
  g_free(url);

  if (!json_str) {
    film_free(film);
    return FALSE;
  }

  struct json_object *root = json_tokener_parse(json_str);
  g_free(json_str);

  if (!root) {
    film_free(film);
    return FALSE;
  }

  /* Replace previously linked scraped data so language re-fetches don't
     accumulate stale genre/cast/crew values. */
  scraper_reset_film_associations(app, film_id);

  /* Update film fields */

  /* Update film fields */
  struct json_object *val;

  if (json_object_object_get_ex(root, "title", &val)) {
    g_free(film->title);
    film->title = g_strdup(json_object_get_string(val));
  }

  if (json_object_object_get_ex(root, "release_date", &val)) {
    const char *date = json_object_get_string(val);
    if (date && strlen(date) >= 4) {
      film->year = atoi(date);
    }
  }

  if (json_object_object_get_ex(root, "runtime", &val)) {
    film->runtime_minutes = json_object_get_int(val);
  }

  if (json_object_object_get_ex(root, "overview", &val)) {
    g_free(film->plot);
    film->plot = g_strdup(json_object_get_string(val));
  }

  if (json_object_object_get_ex(root, "vote_average", &val)) {
    film->rating = json_object_get_double(val);
  }

  if (json_object_object_get_ex(root, "imdb_id", &val)) {
    g_free(film->imdb_id);
    film->imdb_id = g_strdup(json_object_get_string(val));
  }

  film->tmdb_id = tmdb_id;
  film->match_status = MATCH_STATUS_AUTO;

  /* Download poster */
  if (json_object_object_get_ex(root, "poster_path", &val)) {
    const char *poster_path = json_object_get_string(val);
    if (poster_path && scraper_download_poster(app, poster_path, tmdb_id)) {
      g_free(film->poster_path);
      film->poster_path = g_build_filename(
          app->poster_cache_path, g_strdup_printf("%d.jpg", tmdb_id), NULL);
    }
  }

  /* Update film in database */
  db_film_update(app, film);

  /* Process genres */
  struct json_object *genres;
  if (json_object_object_get_ex(root, "genres", &genres)) {
    int len = json_object_array_length(genres);
    for (int i = 0; i < len; i++) {
      struct json_object *genre = json_object_array_get_idx(genres, i);
      if (json_object_object_get_ex(genre, "name", &val)) {
        db_genre_add_to_film(app, film_id, json_object_get_string(val));
      }
    }
    app->genres_dirty = TRUE;
  }

  /* Process credits */
  struct json_object *credits;
  if (json_object_object_get_ex(root, "credits", &credits)) {
    /* Cast */
    struct json_object *cast;
    if (json_object_object_get_ex(credits, "cast", &cast)) {
      int len = json_object_array_length(cast);
      for (int i = 0; i < len && i < 10; i++) {
        struct json_object *person = json_object_array_get_idx(cast, i);

        const char *name = NULL;
        const char *character = NULL;
        int person_id = 0;

        if (json_object_object_get_ex(person, "name", &val)) {
          name = json_object_get_string(val);
        }
        if (json_object_object_get_ex(person, "character", &val)) {
          character = json_object_get_string(val);
        }
        if (json_object_object_get_ex(person, "id", &val)) {
          person_id = json_object_get_int(val);
        }

        if (name) {
          db_actor_add_to_film(app, film_id, name, character, i, person_id);
        }
      }
    }

    /* Crew - find directors */
    struct json_object *crew;
    if (json_object_object_get_ex(credits, "crew", &crew)) {
      int len = json_object_array_length(crew);
      for (int i = 0; i < len; i++) {
        struct json_object *person = json_object_array_get_idx(crew, i);

        if (json_object_object_get_ex(person, "job", &val)) {
          if (g_strcmp0(json_object_get_string(val), "Director") == 0) {
            const char *name = NULL;
            int person_id = 0;

            if (json_object_object_get_ex(person, "name", &val)) {
              name = json_object_get_string(val);
            }
            if (json_object_object_get_ex(person, "id", &val)) {
              person_id = json_object_get_int(val);
            }

            if (name) {
              db_director_add_to_film(app, film_id, name, person_id);
            }
          }
        }
      }
    }
  }

  film_free(film);
  json_object_put(root);

  g_print("Updated film from TMDB: %d\n", tmdb_id);
  return TRUE;
}

gboolean scraper_download_poster(ReelApp *app, const gchar *poster_path,
                                 gint tmdb_id) {
  gchar *url = g_strdup_printf("%s/w500%s", TMDB_IMAGE_BASE, poster_path);
  gchar *dest = g_build_filename(app->poster_cache_path,
                                 g_strdup_printf("%d.jpg", tmdb_id), NULL);

  gboolean success = download_file(url, dest);

  if (success) {
    gchar *thumb =
        g_build_filename(app->poster_cache_path,
                         g_strdup_printf("%d_thumb.jpg", tmdb_id), NULL);

    /* Always refresh thumb so grid never shows a stale poster. */
    GError *error = NULL;
    GdkPixbuf *pixbuf = utils_pixbuf_new_from_file_at_scale_safe(
        dest, POSTER_THUMB_WIDTH, POSTER_THUMB_HEIGHT, TRUE, &error);
    if (pixbuf) {
      gdk_pixbuf_save(pixbuf, thumb, "jpeg", &error, "quality", "85", NULL);
      g_object_unref(pixbuf);
    }
    if (error)
      g_error_free(error);

    g_free(thumb);
  }

  g_free(url);
  g_free(dest);

  return success;
}

void tmdb_search_result_free(TmdbSearchResult *result) {
  if (result) {
    g_free(result->title);
    g_free(result->original_title);
    g_free(result->poster_path);
    g_free(result->overview);
    g_free(result);
  }
}

static TmdbSearchResult *tmdb_search_result_copy(const TmdbSearchResult *r) {
  if (!r)
    return NULL;
  TmdbSearchResult *c = g_new0(TmdbSearchResult, 1);
  c->tmdb_id = r->tmdb_id;
  c->title = g_strdup(r->title);
  c->original_title = g_strdup(r->original_title);
  c->year = r->year;
  c->poster_path = g_strdup(r->poster_path);
  c->overview = g_strdup(r->overview);
  c->vote_average = r->vote_average;
  c->popularity = r->popularity;
  c->vote_count = r->vote_count;
  c->is_tv = r->is_tv;
  return c;
}

static gchar *strip_tv_season_suffix(const gchar *title) {
  if (!title)
    return g_strdup("");
  GRegex *re = g_regex_new(
      "\\s*(?:-\\s*)?(?:season\\s*\\d+|series\\s*\\d+|specials|s\\d{1,2})\\s*$",
      G_REGEX_CASELESS, 0, NULL);
  gchar *out = g_regex_replace_literal(re, title, -1, 0, "", 0, NULL);
  g_regex_unref(re);
  g_strstrip(out);
  return out;
}

TmdbSearchResult *scraper_select_best_auto_match(const gchar *query_title,
                                                 gint query_year,
                                                 gboolean is_tv,
                                                 GList *results) {
  if (!results || !query_title || !*query_title)
    return NULL;

  gchar *stripped =
      is_tv ? strip_tv_season_suffix(query_title) : g_strdup(query_title);
  gchar *cleaned = utils_clean_tmdb_query(stripped);
  const gchar *base_title =
      (cleaned && *cleaned) ? cleaned : stripped;

  if (!base_title || !*base_title) {
    g_free(stripped);
    g_free(cleaned);
    return NULL;
  }

  const TmdbSearchResult *best_r = NULL;
  gdouble best_score = -1.0;
  gdouble best_sim = 0.0;
  gdouble second_score = 0.0;
  gint valid_count = 0;

  for (GList *l = results; l != NULL; l = l->next) {
    const TmdbSearchResult *cand = (const TmdbSearchResult *)l->data;
    if (!cand || cand->tmdb_id <= 0)
      continue;

    gdouble sim = utils_title_similarity(base_title, cand->title);
    if (cand->original_title && *cand->original_title) {
      gdouble orig_sim =
          utils_title_similarity(base_title, cand->original_title);
      if (orig_sim > sim)
        sim = orig_sim;
    }

    if (sim < 0.55)
      continue;

    gdouble score = sim;
    if (query_year > 0 && cand->year > 0) {
      gint diff = abs(cand->year - query_year);
      if (diff == 0)
        score += 0.25;
      else if (diff == 1)
        score += 0.10;
      else if (diff == 2)
        score -= 0.10;
      else
        score -= 0.35;
    }

    if (cand->vote_count > 0) {
      gdouble vf = log10((gdouble)cand->vote_count + 1.0) / 3.0;
      if (vf > 1.0)
        vf = 1.0;
      score += 0.04 * vf;
    }

    valid_count++;
    if (score > best_score) {
      if (best_score >= 0.0)
        second_score = best_score;
      best_score = score;
      best_sim = sim;
      best_r = cand;
    } else if (score > second_score) {
      second_score = score;
    }
  }

  g_free(stripped);
  g_free(cleaned);

  if (!best_r)
    return NULL;

  gdouble margin = best_score - second_score;
  if (query_year > 0) {
    gboolean year_close =
        (best_r->year > 0 && abs(best_r->year - query_year) <= 1);
    if (year_close && best_sim >= 0.72 && best_score >= 0.85) {
      if (valid_count == 1 || margin >= 0.06 || best_sim >= 0.96) {
        return tmdb_search_result_copy(best_r);
      }
    }
    return NULL;
  }

  gdouble min_sim = is_tv ? 0.78 : 0.88;
  if (best_sim >= min_sim && (valid_count == 1 || margin >= 0.10)) {
    return tmdb_search_result_copy(best_r);
  }
  return NULL;
}

static GPtrArray *generate_fallback_queries(const gchar *title) {
  GPtrArray *arr = g_ptr_array_new_with_free_func(g_free);
  if (!title || !*title)
    return arr;

  gchar *base = g_strdup(title);
  g_strstrip(base);

  if (strchr(base, '&') != NULL) {
    GRegex *re = g_regex_new("\\s*&\\s*", 0, 0, NULL);
    gchar *alt = g_regex_replace_literal(re, base, -1, 0, " and ", 0, NULL);
    g_regex_unref(re);
    g_strstrip(alt);
    if (*alt && g_ascii_strcasecmp(alt, base) != 0)
      g_ptr_array_add(arr, alt);
    else
      g_free(alt);
  } else {
    GRegex *re = g_regex_new("\\band\\b", G_REGEX_CASELESS, 0, NULL);
    if (g_regex_match(re, base, 0, NULL)) {
      gchar *alt = g_regex_replace_literal(re, base, -1, 0, "&", 0, NULL);
      g_strstrip(alt);
      if (*alt && g_ascii_strcasecmp(alt, base) != 0)
        g_ptr_array_add(arr, alt);
      else
        g_free(alt);
    }
    g_regex_unref(re);
  }

  static const char *const ROMANS[] = {"II", "III", "IV", "V", NULL};
  static const char *const ARABICS[] = {"2", "3", "4", "5", NULL};
  for (int i = 0; ROMANS[i] != NULL; i++) {
    gchar *rpat = g_strdup_printf("\\b%s\\b", ROMANS[i]);
    GRegex *re_r = g_regex_new(rpat, 0, 0, NULL);
    g_free(rpat);
    if (g_regex_match(re_r, base, 0, NULL)) {
      gchar *alt =
          g_regex_replace_literal(re_r, base, -1, 0, ARABICS[i], 0, NULL);
      g_ptr_array_add(arr, alt);
    }
    g_regex_unref(re_r);

    gchar *apat = g_strdup_printf("\\b%s\\b$", ARABICS[i]);
    GRegex *re_a = g_regex_new(apat, 0, 0, NULL);
    g_free(apat);
    if (g_regex_match(re_a, base, 0, NULL)) {
      gchar *alt =
          g_regex_replace_literal(re_a, base, -1, 0, ROMANS[i], 0, NULL);
      g_ptr_array_add(arr, alt);
    }
    g_regex_unref(re_a);
  }

  gchar *norm = utils_normalize_for_compare(base);
  if (norm && *norm && g_ascii_strcasecmp(norm, base) != 0)
    g_ptr_array_add(arr, norm);
  else
    g_free(norm);

  g_free(base);
  return arr;
}

/* Background scraping */

typedef struct {
  ReelApp *app;
  gboolean running;
  ScraperProgressFunc progress_cb;
  ScraperDoneFunc done_cb;
  gpointer user_data;
  gint total;
  gint done;
  gint pending_callbacks;
  gboolean genres_updated;
} ScraperContext;

static ScraperContext *active_scraper = NULL;

typedef struct {
  ScraperContext *ctx;
  gchar *title;
} ScraperProgressPayload;

static gboolean scraper_progress_idle(gpointer data) {
  ScraperProgressPayload *p = (ScraperProgressPayload *)data;
  if (p->ctx->progress_cb) {
    p->ctx->progress_cb(p->ctx->app, p->ctx->done, p->ctx->total, p->title,
                        p->ctx->user_data);
  }
  p->ctx->pending_callbacks--;
  g_free(p->title);
  g_free(p);
  return G_SOURCE_REMOVE;
}

static gboolean scraper_done_idle(gpointer data) {
  ScraperContext *ctx = (ScraperContext *)data;
  if (ctx->pending_callbacks > 0) {
    return G_SOURCE_CONTINUE;
  }
  gboolean canceled = !ctx->running;
  if (ctx->genres_updated && ctx->app) {
    ctx->app->genres_dirty = TRUE;
  }
  if (ctx->done_cb) {
    ctx->done_cb(ctx->app, canceled, ctx->user_data);
  }
  /* Mark scraper as inactive once UI is notified. */
  if (active_scraper == ctx)
    active_scraper = NULL;
  g_free(ctx);
  return G_SOURCE_REMOVE;
}

static gint try_auto_match_query(ReelApp *thread_app, const gchar *query,
                                 gint year, gboolean is_tv,
                                 volatile gboolean *running) {
  if (!query || !*query || (running && !*running))
    return 0;

  if (year > 0) {
    GList *results = is_tv ? scraper_search_tv(thread_app, query, year)
                           : scraper_search_tmdb(thread_app, query, year);
    TmdbSearchResult *best =
        scraper_select_best_auto_match(query, year, is_tv, results);
    g_list_free_full(results, (GDestroyNotify)tmdb_search_result_free);
    if (best) {
      gint id = best->tmdb_id;
      tmdb_search_result_free(best);
      return id;
    }
    if (running && !*running)
      return 0;
  }

  GList *broad = is_tv ? scraper_search_tv(thread_app, query, 0)
                       : scraper_search_tmdb(thread_app, query, 0);
  TmdbSearchResult *best =
      scraper_select_best_auto_match(query, year, is_tv, broad);
  g_list_free_full(broad, (GDestroyNotify)tmdb_search_result_free);
  if (best) {
    gint id = best->tmdb_id;
    tmdb_search_result_free(best);
    return id;
  }
  return 0;
}

static gpointer scraper_thread_func(gpointer data) {
  ScraperContext *ctx = (ScraperContext *)data;
  ReelApp *app = ctx->app;

  sqlite3 *db = NULL;
  if (sqlite3_open(app->db_path, &db) != SQLITE_OK) {
    if (db)
      sqlite3_close(db);
    g_idle_add(scraper_done_idle, ctx);
    return NULL;
  }
  sqlite3_busy_timeout(db, 5000);
  sqlite3_exec(db, "PRAGMA foreign_keys = ON;", NULL, NULL, NULL);

  ReelApp thread_app = *app;
  thread_app.db = db;

  /* Pre-index already-matched TV seasons by parent show directory */
  GHashTable *show_dir_to_tmdb =
      g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
  GList *all_films = db_films_get_all(&thread_app, NULL);
  for (GList *l = all_films; l != NULL; l = l->next) {
    Film *f = (Film *)l->data;
    if (f && f->media_type == MEDIA_TV_SEASON && f->tmdb_id > 0 &&
        f->match_status != MATCH_STATUS_UNMATCHED && f->file_path) {
      gchar *parent = g_path_get_dirname(f->file_path);
      if (parent && *parent) {
        g_hash_table_insert(show_dir_to_tmdb, parent,
                            GINT_TO_POINTER(f->tmdb_id));
      } else {
        g_free(parent);
      }
    }
  }
  g_list_free_full(all_films, (GDestroyNotify)film_free);

  GList *unmatched = db_films_get_unmatched(&thread_app);
  ctx->total = g_list_length(unmatched);
  ctx->done = 0;

  for (GList *l = unmatched; l != NULL && ctx->running; l = l->next) {
    Film *film = (Film *)l->data;
    gboolean is_tv = (film->media_type == MEDIA_TV_SEASON);
    gint matched_tmdb_id = 0;

    /* Stage 0 (TV): Reuse TMDB show ID from an already-matched sibling season */
    if (is_tv && film->file_path) {
      gchar *parent = g_path_get_dirname(film->file_path);
      gpointer found_ptr =
          parent ? g_hash_table_lookup(show_dir_to_tmdb, parent) : NULL;
      g_free(parent);
      if (found_ptr) {
        matched_tmdb_id = GPOINTER_TO_INT(found_ptr);
      }
    }

    /* Stage 1: Exact embedded ID or companion .nfo sidecar */
    if (matched_tmdb_id == 0 && film->file_path) {
      ExternalIdHint hint;
      if (scanner_detect_external_id(film->file_path, is_tv, &hint)) {
        if (hint.kind == EXTERNAL_ID_IMDB && hint.imdb_id) {
          GList *found =
              scraper_find_by_imdb_id(&thread_app, hint.imdb_id, is_tv);
          for (GList *fl = found; fl != NULL; fl = fl->next) {
            TmdbSearchResult *r = (TmdbSearchResult *)fl->data;
            if (r && r->is_tv == is_tv) {
              matched_tmdb_id = r->tmdb_id;
              break;
            }
          }
          if (matched_tmdb_id == 0 && found) {
            matched_tmdb_id = ((TmdbSearchResult *)found->data)->tmdb_id;
          }
          g_list_free_full(found, (GDestroyNotify)tmdb_search_result_free);
        } else if (hint.tmdb_id > 0) {
          matched_tmdb_id = hint.tmdb_id;
        }
        external_id_hint_clear(&hint);
      }
    }

    /* Infer premiere year from TV year ranges like "1988-2020" */
    gint effective_year = film->year;
    if (effective_year == 0 && is_tv) {
      GRegex *re_yr = g_regex_new(
          "\\b((?:19|20)\\d{2})\\s*-\\s*(?:(?:19|20)\\d{2}|present|ongoing)\\b",
          G_REGEX_CASELESS, 0, NULL);
      GMatchInfo *mi = NULL;
      if ((film->title && g_regex_match(re_yr, film->title, 0, &mi)) ||
          (film->file_path && g_regex_match(re_yr, film->file_path, 0, &mi))) {
        gchar *ys = g_match_info_fetch(mi, 1);
        effective_year = atoi(ys);
        g_free(ys);
      }
      if (mi)
        g_match_info_free(mi);
      g_regex_unref(re_yr);
    }

    /* Stage 2: Primary title + candidate scoring */
    if (matched_tmdb_id == 0 && film->title && *film->title) {
      matched_tmdb_id = try_auto_match_query(
          &thread_app, film->title, effective_year, is_tv, &ctx->running);
    }

    /* Stage 3: Simplified alternate query fallbacks */
    if (matched_tmdb_id == 0 && ctx->running && film->title && *film->title) {
      gchar *stripped = is_tv ? strip_tv_season_suffix(film->title)
                              : g_strdup(film->title);
      gchar *cleaned = utils_clean_tmdb_query(stripped);
      GPtrArray *alts =
          generate_fallback_queries((cleaned && *cleaned) ? cleaned : stripped);
      for (guint i = 0; i < alts->len && ctx->running && matched_tmdb_id == 0;
           i++) {
        const gchar *alt = (const gchar *)g_ptr_array_index(alts, i);
        matched_tmdb_id = try_auto_match_query(
            &thread_app, alt, effective_year, is_tv, &ctx->running);
      }
      g_ptr_array_unref(alts);
      g_free(cleaned);
      g_free(stripped);
    }

    /* Stage 4: Parent folder fallback for movies */
    if (matched_tmdb_id == 0 && ctx->running && !is_tv && film->file_path) {
      gchar *folder_title = NULL;
      gint folder_year = 0;
      if (scanner_parse_parent_folder_fallback(film->file_path, &folder_title,
                                               &folder_year)) {
        gboolean differs =
            (!film->title ||
             g_ascii_strcasecmp(folder_title, film->title) != 0) ||
            (folder_year > 0 && folder_year != film->year);
        if (differs) {
          gint use_year = (folder_year > 0) ? folder_year : film->year;
          matched_tmdb_id = try_auto_match_query(&thread_app, folder_title,
                                                 use_year, FALSE, &ctx->running);
        }
        g_free(folder_title);
      }
    }

    if (matched_tmdb_id > 0 && ctx->running) {
      if (scraper_fetch_and_update(&thread_app, film->id, matched_tmdb_id)) {
        ctx->genres_updated = TRUE;
        if (is_tv && film->file_path) {
          gchar *parent = g_path_get_dirname(film->file_path);
          if (parent && *parent) {
            g_hash_table_insert(show_dir_to_tmdb, parent,
                                GINT_TO_POINTER(matched_tmdb_id));
          } else {
            g_free(parent);
          }
        }
      }
    }

    ctx->done++;
    if (ctx->progress_cb) {
      ctx->pending_callbacks++;
      ScraperProgressPayload *p = g_new0(ScraperProgressPayload, 1);
      p->ctx = ctx;
      p->title = g_strdup(film->title ? film->title : "");
      g_idle_add(scraper_progress_idle, p);
    }

    /* Rate limiting */
    g_usleep(250000); /* 250ms between requests */
  }

  g_hash_table_destroy(show_dir_to_tmdb);
  g_list_free_full(unmatched, (GDestroyNotify)film_free);
  sqlite3_close(db);
  g_idle_add(scraper_done_idle, ctx);

  return NULL;
}

void scraper_start_background(ReelApp *app) {
  if (active_scraper && active_scraper->running) {
    g_print("Scraper already running\n");
    return;
  }

  ScraperContext *ctx = g_new0(ScraperContext, 1);
  ctx->app = app;
  ctx->running = TRUE;
  active_scraper = ctx;

  g_thread_new("scraper", scraper_thread_func, ctx);
}

void scraper_start_background_with_progress(ReelApp *app,
                                            ScraperProgressFunc progress_cb,
                                            ScraperDoneFunc done_cb,
                                            gpointer user_data) {
  if (active_scraper && active_scraper->running) {
    g_print("Scraper already running\n");
    return;
  }

  ScraperContext *ctx = g_new0(ScraperContext, 1);
  ctx->app = app;
  ctx->running = TRUE;
  ctx->progress_cb = progress_cb;
  ctx->done_cb = done_cb;
  ctx->user_data = user_data;
  active_scraper = ctx;

  g_thread_new("scraper", scraper_thread_func, ctx);
}

void scraper_stop(ReelApp *app) {
  (void)app;
  if (active_scraper) {
    active_scraper->running = FALSE;
  }
}
