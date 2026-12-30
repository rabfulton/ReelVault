/*
 * ReelGTK - Directory Scanner
 * Scans directories for video files and parses filenames
 */

#include "scanner.h"
#include "db.h"
#include "utils.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/* Supported video extensions */
static const char *VIDEO_EXTENSIONS[] = {
    ".mkv", ".mp4", ".avi", ".mov", ".m4v", ".wmv", ".flv", ".webm", NULL};

void external_id_hint_clear(ExternalIdHint *hint) {
  if (!hint)
    return;
  g_clear_pointer(&hint->imdb_id, g_free);
  hint->kind = EXTERNAL_ID_NONE;
  hint->tmdb_id = 0;
}

static gint max_valid_release_year(void) {
  GDateTime *now = g_date_time_new_now_local();
  gint y = now ? g_date_time_get_year(now) + 1 : 2030;
  if (now)
    g_date_time_unref(now);
  return y;
}

static gboolean is_valid_release_year(gint year) {
  return year >= 1888 && year <= max_valid_release_year();
}

static gboolean is_generic_library_dirname(const gchar *dir_name) {
  if (!dir_name)
    return TRUE;
  gchar *lower = g_ascii_strdown(dir_name, -1);
  g_strstrip(lower);
  if (strlen(lower) <= 1) {
    g_free(lower);
    return TRUE;
  }

  static const char *const GENERIC_DIRS[] = {
      "movies",   "movie",    "films",     "film",     "videos",   "video",
      "media",    "cinema",   "downloads", "download", "tv",       "tv shows",
      "tvshows",  "shows",    "series",    "anime",    "bluray",   "dvd",
      "4k",       "uhd",      "1080p",     "720p",     "bdmv",     "stream",
      "video_ts", "library",  "collection", NULL};
  for (int i = 0; GENERIC_DIRS[i] != NULL; i++) {
    if (g_strcmp0(lower, GENERIC_DIRS[i]) == 0) {
      g_free(lower);
      return TRUE;
    }
  }

  gboolean is_bucket =
      g_regex_match_simple("^(?:19|20)\\d{2}s?$", lower, 0, 0);
  g_free(lower);
  return is_bucket;
}

static gboolean is_generic_video_filename(const gchar *normalized_title) {
  if (!normalized_title || !*normalized_title)
    return TRUE;
  gchar *lower = g_ascii_strdown(normalized_title, -1);
  g_strstrip(lower);
  gboolean gen = g_regex_match_simple(
      "^(?:movie|film|video|feature|main|title\\s*\\d*|cd\\s*\\d+|disc\\s*\\d+|"
      "disk\\s*\\d+|part\\s*\\d+|vts\\s*\\d.*|\\d{1,5})$",
      lower, 0, 0);
  g_free(lower);
  return gen;
}

static gboolean is_video_file(const gchar *filename) {
  const gchar *ext = strrchr(filename, '.');
  if (ext == NULL)
    return FALSE;

  for (int i = 0; VIDEO_EXTENSIONS[i] != NULL; i++) {
    if (g_ascii_strcasecmp(ext, VIDEO_EXTENSIONS[i]) == 0) {
      return TRUE;
    }
  }
  return FALSE;
}

gboolean scanner_parse_filename(const gchar *filename, gchar **title,
                                gint *year) {
  *title = NULL;
  *year = 0;
  if (!filename || !*filename)
    return FALSE;

  gchar *basename = g_path_get_basename(filename);
  if (is_video_file(basename)) {
    gchar *dot = strrchr(basename, '.');
    if (dot && dot > basename)
      *dot = '\0';
  }

  /* Strip embedded ID tags like {imdb-tt...} before scanning for years */
  GRegex *re_curly = g_regex_new("\\{[^\\}]*\\}", 0, 0, NULL);
  gchar *clean_base = g_regex_replace_literal(re_curly, basename, -1, 0, "", 0,
                                              NULL);
  g_regex_unref(re_curly);
  g_free(basename);

  gint chosen_year = 0;
  gint chosen_cut_pos = -1;

  /* Pass 1: Prefer last parenthesized/bracketed valid release year */
  GRegex *re_paren = g_regex_new(
      "[\\(\\[]\\s*((?:18[89]\\d|19\\d\\d|20\\d\\d))\\s*[\\)\\]]", 0, 0, NULL);
  GMatchInfo *mi = NULL;
  if (g_regex_match(re_paren, clean_base, 0, &mi)) {
    while (g_match_info_matches(mi)) {
      gchar *ys = g_match_info_fetch(mi, 1);
      gint y = atoi(ys);
      g_free(ys);
      gint start_pos = 0, end_pos = 0;
      g_match_info_fetch_pos(mi, 0, &start_pos, &end_pos);
      if (is_valid_release_year(y) && start_pos > 0) {
        chosen_year = y;
        chosen_cut_pos = start_pos;
      }
      g_match_info_next(mi, NULL);
    }
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_paren);

  /* Pass 2: Fallback to last bare valid release year after title start */
  if (chosen_year == 0) {
    GRegex *re_bare = g_regex_new(
        "(?<![\\p{L}\\p{N}])((?:18[89]\\d|19\\d\\d|20\\d\\d))(?![\\p{L}\\p{N}])",
        0, 0, NULL);
    mi = NULL;
    if (g_regex_match(re_bare, clean_base, 0, &mi)) {
      while (g_match_info_matches(mi)) {
        gchar *ys = g_match_info_fetch(mi, 1);
        gint y = atoi(ys);
        g_free(ys);
        gint start_pos = 0, end_pos = 0;
        g_match_info_fetch_pos(mi, 0, &start_pos, &end_pos);
        if (is_valid_release_year(y) && start_pos > 0) {
          chosen_year = y;
          chosen_cut_pos = start_pos;
        }
        g_match_info_next(mi, NULL);
      }
    }
    if (mi)
      g_match_info_free(mi);
    g_regex_unref(re_bare);
  }

  if (chosen_year > 0 && chosen_cut_pos > 0) {
    *year = chosen_year;
    gchar *title_part = g_strndup(clean_base, (gsize)chosen_cut_pos);
    *title = utils_normalize_title(title_part);
    g_free(title_part);
  }

  if (*title == NULL || strlen(*title) == 0) {
    g_free(*title);
    *title = utils_normalize_title(clean_base);
  }

  g_free(clean_base);
  return (*title != NULL && strlen(*title) > 0);
}

gboolean scanner_parse_parent_folder_fallback(const gchar *file_path,
                                              gchar **title, gint *year) {
  *title = NULL;
  *year = 0;
  if (!file_path || !*file_path)
    return FALSE;

  gchar *parent = g_path_get_dirname(file_path);
  gchar *dir_name = parent ? g_path_get_basename(parent) : NULL;
  g_free(parent);
  if (!dir_name || is_generic_library_dirname(dir_name)) {
    g_free(dir_name);
    return FALSE;
  }

  gboolean ok = scanner_parse_filename(dir_name, title, year);
  g_free(dir_name);
  return ok;
}

static gboolean extract_external_id_from_string(const gchar *text,
                                                gboolean prefer_tv,
                                                ExternalIdHint *out) {
  if (!text || !*text || !out)
    return FALSE;

  GRegex *re_imdb = g_regex_new(
      "(?:^|[^a-zA-Z0-9])(tt\\d{6,10})(?:$|[^0-9])", G_REGEX_CASELESS, 0, NULL);
  GMatchInfo *mi = NULL;
  if (g_regex_match(re_imdb, text, 0, &mi)) {
    gchar *id = g_match_info_fetch(mi, 1);
    out->kind = EXTERNAL_ID_IMDB;
    out->imdb_id = g_ascii_strdown(id, -1);
    g_free(id);
    g_match_info_free(mi);
    g_regex_unref(re_imdb);
    return TRUE;
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_imdb);

  GRegex *re_url = g_regex_new("themoviedb\\.org/(movie|tv)/(\\d+)",
                               G_REGEX_CASELESS, 0, NULL);
  mi = NULL;
  if (g_regex_match(re_url, text, 0, &mi)) {
    gchar *tp = g_match_info_fetch(mi, 1);
    gchar *ids = g_match_info_fetch(mi, 2);
    gint id = atoi(ids);
    if (id > 0) {
      out->kind = (g_ascii_strcasecmp(tp, "tv") == 0) ? EXTERNAL_ID_TMDB_TV
                                                      : EXTERNAL_ID_TMDB_MOVIE;
      out->tmdb_id = id;
      g_free(tp);
      g_free(ids);
      g_match_info_free(mi);
      g_regex_unref(re_url);
      return TRUE;
    }
    g_free(tp);
    g_free(ids);
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_url);

  GRegex *re_tag = g_regex_new(
      "[\\{\\[\\(]tmdb(?:id)?[-:=](?:(movie|tv)[-:=])?(\\d+)[\\}\\]\\)]",
      G_REGEX_CASELESS, 0, NULL);
  mi = NULL;
  if (g_regex_match(re_tag, text, 0, &mi)) {
    gchar *tp = g_match_info_fetch(mi, 1);
    gchar *ids = g_match_info_fetch(mi, 2);
    gint id = atoi(ids);
    if (id > 0) {
      gboolean is_tv =
          (tp && *tp) ? (g_ascii_strcasecmp(tp, "tv") == 0) : prefer_tv;
      out->kind = is_tv ? EXTERNAL_ID_TMDB_TV : EXTERNAL_ID_TMDB_MOVIE;
      out->tmdb_id = id;
      g_free(tp);
      g_free(ids);
      g_match_info_free(mi);
      g_regex_unref(re_tag);
      return TRUE;
    }
    g_free(tp);
    g_free(ids);
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_tag);

  GRegex *re_nfo = g_regex_new(
      "<(?:tmdbid|uniqueid[^>]*type=[\"']tmdb[\"'][^>]*)>\\s*(\\d+)\\s*<",
      G_REGEX_CASELESS, 0, NULL);
  mi = NULL;
  if (g_regex_match(re_nfo, text, 0, &mi)) {
    gchar *ids = g_match_info_fetch(mi, 1);
    gint id = atoi(ids);
    g_free(ids);
    if (id > 0) {
      out->kind = prefer_tv ? EXTERNAL_ID_TMDB_TV : EXTERNAL_ID_TMDB_MOVIE;
      out->tmdb_id = id;
      g_match_info_free(mi);
      g_regex_unref(re_nfo);
      return TRUE;
    }
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_nfo);

  return FALSE;
}

static gboolean read_nfo_external_id(const gchar *nfo_path, gboolean prefer_tv,
                                     ExternalIdHint *out) {
  if (!nfo_path || !g_file_test(nfo_path, G_FILE_TEST_IS_REGULAR))
    return FALSE;
  gchar *contents = NULL;
  gsize len = 0;
  if (!g_file_get_contents(nfo_path, &contents, &len, NULL) || !contents) {
    g_free(contents);
    return FALSE;
  }
  if (len > 65536)
    contents[65536] = '\0';
  gboolean found = extract_external_id_from_string(contents, prefer_tv, out);
  g_free(contents);
  return found;
}

gboolean scanner_detect_external_id(const gchar *file_path, gboolean prefer_tv,
                                    ExternalIdHint *out_hint) {
  if (!out_hint)
    return FALSE;
  memset(out_hint, 0, sizeof(*out_hint));
  if (!file_path || !*file_path)
    return FALSE;

  gchar *base = g_path_get_basename(file_path);
  if (extract_external_id_from_string(base, prefer_tv, out_hint)) {
    g_free(base);
    return TRUE;
  }

  gchar *parent = g_path_get_dirname(file_path);
  gchar *parent_name = parent ? g_path_get_basename(parent) : NULL;
  if (parent_name && !is_generic_library_dirname(parent_name) &&
      extract_external_id_from_string(parent_name, prefer_tv, out_hint)) {
    g_free(parent_name);
    g_free(parent);
    g_free(base);
    return TRUE;
  }
  g_free(parent_name);

  gboolean found = FALSE;
  if (g_file_test(file_path, G_FILE_TEST_IS_DIR)) {
    gchar *nfo1 = g_build_filename(parent, "tvshow.nfo", NULL);
    gchar *nfo2 = g_build_filename(file_path, "tvshow.nfo", NULL);
    found = read_nfo_external_id(nfo1, TRUE, out_hint) ||
            read_nfo_external_id(nfo2, TRUE, out_hint);
    g_free(nfo1);
    g_free(nfo2);
  } else {
    gchar *stem = g_strdup(base);
    gchar *dot = strrchr(stem, '.');
    if (dot && dot > stem)
      *dot = '\0';
    gchar *nfo_name = g_strdup_printf("%s.nfo", stem);
    gchar *nfo1 = g_build_filename(parent, nfo_name, NULL);
    gchar *nfo2 = g_build_filename(parent, "movie.nfo", NULL);
    found = read_nfo_external_id(nfo1, prefer_tv, out_hint) ||
            read_nfo_external_id(nfo2, prefer_tv, out_hint);
    g_free(stem);
    g_free(nfo_name);
    g_free(nfo1);
    g_free(nfo2);
  }

  g_free(parent);
  g_free(base);
  return found;
}

/* TV Series detection */
static gboolean is_season_directory(const gchar *name, gint *season_number) {
  if (g_ascii_strncasecmp(name, "Season", 6) == 0 ||
      g_ascii_strncasecmp(name, "Series", 6) == 0) {
    /* Extract number */
    const char *p = name + 6;
    while (*p && !isdigit(*p))
      p++;
    if (*p) {
      *season_number = atoi(p);
      return TRUE;
    }
  } else if (g_ascii_toupper(name[0]) == 'S') {
    /* Common shorthand: S01, S1, S 01, S-01, S_01 */
    const char *p = name + 1;
    while (*p && (*p == ' ' || *p == '-' || *p == '_' || *p == '.'))
      p++;
    if (isdigit(*p)) {
      *season_number = atoi(p);
      return TRUE;
    }
  } else if (g_ascii_strcasecmp(name, "Specials") == 0) {
    *season_number = 0;
    return TRUE;
  }
  return FALSE;
}

static gboolean detect_season_from_episode_filenames(const gchar *path,
                                                     gint *season_number) {
  *season_number = 0;

  GDir *dir = g_dir_open(path, 0, NULL);
  if (!dir)
    return FALSE;

  GRegex *re = g_regex_new("[Ss](\\d{1,2})[Ee](\\d{1,2})", 0, 0, NULL);
  gboolean found = FALSE;
  gint season = 0;

  const gchar *name;
  while ((name = g_dir_read_name(dir)) != NULL) {
    if (name[0] == '.')
      continue;
    if (!is_video_file(name))
      continue;

    GMatchInfo *match_info = NULL;
    if (g_regex_match(re, name, 0, &match_info)) {
      gchar *season_str = g_match_info_fetch(match_info, 1);
      gint s = atoi(season_str);
      g_free(season_str);

      if (!found) {
        found = TRUE;
        season = s;
      } else if (s != season) {
        /* Avoid mis-grouping multi-season folders for now. */
        found = FALSE;
        break;
      }
    }
    if (match_info)
      g_match_info_free(match_info);
  }

  g_dir_close(dir);
  g_regex_unref(re);

  if (found && season >= 0) {
    *season_number = season;
    return TRUE;
  }
  return FALSE;
}

static gboolean parse_sxxeyy_from_filename(const gchar *name, gint *season_number,
                                          gint *episode_number) {
  if (!name) {
    *season_number = 0;
    *episode_number = 0;
    return FALSE;
  }

  GRegex *re = g_regex_new("[Ss](\\d{1,2})[Ee](\\d{1,2})", 0, 0, NULL);
  GMatchInfo *match_info = NULL;
  gboolean matched = g_regex_match(re, name, 0, &match_info);

  if (!matched) {
    if (match_info)
      g_match_info_free(match_info);
    g_regex_unref(re);
    *season_number = 0;
    *episode_number = 0;
    return FALSE;
  }

  gchar *season_str = g_match_info_fetch(match_info, 1);
  gchar *episode_str = g_match_info_fetch(match_info, 2);
  *season_number = atoi(season_str);
  *episode_number = atoi(episode_str);
  g_free(season_str);
  g_free(episode_str);

  g_match_info_free(match_info);
  g_regex_unref(re);
  return TRUE;
}

static gchar *derive_show_name_from_dirname(const gchar *dir_name) {
  if (!dir_name)
    return NULL;

  gchar *show = utils_clean_tmdb_query(dir_name);
  if (!show)
    return NULL;

  char *sep = strstr(show, " - ");
  if (sep)
    *sep = '\0';

  g_strstrip(show);
  return show;
}

static gchar *derive_show_name_from_episode_filename(const gchar *name) {
  if (!name)
    return NULL;

  gchar *normalized = utils_normalize_title(name);
  if (!normalized)
    return NULL;

  /* Chop at SxxEyy if present */
  GRegex *re = g_regex_new("(?i)\\bS\\s*\\d{1,2}\\s*E\\s*\\d{1,2}\\b", 0, 0,
                           NULL);
  GMatchInfo *match_info = NULL;
  if (g_regex_match(re, normalized, 0, &match_info)) {
    gint start_pos = 0, end_pos = 0;
    g_match_info_fetch_pos(match_info, 0, &start_pos, &end_pos);
    if (start_pos > 0) {
      gchar *tmp = g_strndup(normalized, start_pos);
      g_free(normalized);
      normalized = tmp;
    }
  }
  if (match_info)
    g_match_info_free(match_info);
  g_regex_unref(re);

  g_strstrip(normalized);
  return normalized;
}

static gint scan_tv_season(ReelApp *app, const gchar *path, gint season_num,
                           const gchar *show_name) {
  gint added = 0;

  /* Check if season already exists */
  Film *season = db_film_get_by_path(app, path);
  if (!season) {
    season = film_new();
    season->file_path = g_strdup(path);
    season->title = g_strdup_printf("%s - Season %d", show_name,
                                    season_num); /* Initial title */
    season->year = 0; /* Will be updated by scraper */
    season->media_type = MEDIA_TV_SEASON;
    season->season_number = season_num;
    season->added_date = g_get_real_time() / 1000000;
    season->match_status = MATCH_STATUS_UNMATCHED;

    if (db_film_insert(app, season)) {
      g_print("Added Season: %s\n", path);
    } else {
      film_free(season);
      return 0;
    }
  } else if (season->media_type != MEDIA_TV_SEASON ||
             season->season_number != season_num) {
    /* Upgrade/repair existing entry (e.g. previously scanned incorrectly). */
    season->media_type = MEDIA_TV_SEASON;
    season->season_number = season_num;
    if (!season->title || strlen(season->title) == 0) {
      g_free(season->title);
      season->title =
          g_strdup_printf("%s - Season %d", show_name, season_num);
    }
    db_film_update(app, season);
  }

  /* Scan episodes in season directory */
  GDir *dir = g_dir_open(path, 0, NULL);
  if (dir) {
    const gchar *name;
    while ((name = g_dir_read_name(dir)) != NULL) {
      if (name[0] == '.')
        continue;

      gchar *full_path = g_build_filename(path, name, NULL);
      if (!g_file_test(full_path, G_FILE_TEST_IS_DIR) && is_video_file(name)) {
        /* If this episode file was previously inserted as a film, remove it so
           episodes live only in the episodes table and don't clutter the grid. */
        Film *wrong_film = db_film_get_by_path(app, full_path);
        if (wrong_film) {
          db_film_delete(app, wrong_film->id);
          film_free(wrong_film);
        }

        /* Check if episode exists */
        Episode *ep = db_episode_get_by_path(app, full_path);
        if (!ep) {
          ep = episode_new();
          ep->season_id = season->id;
          ep->file_path = g_strdup(full_path);
          ep->title = g_strdup(name);

          /* Try to extract episode number SxxExx or Exx */
          GRegex *ep_regex = g_regex_new("[Ee](\\d+)", 0, 0, NULL);
          GMatchInfo *match_info;
          if (g_regex_match(ep_regex, name, 0, &match_info)) {
            gchar *ep_str = g_match_info_fetch(match_info, 1);
            ep->episode_number = atoi(ep_str);
            g_free(ep_str);
          }
          g_match_info_free(match_info);
          g_regex_unref(ep_regex);

          if (db_episode_insert(app, ep)) {
            added++;
          }
          episode_free(ep);
        } else {
          episode_free(ep);
        }
      }
      g_free(full_path);
    }
    g_dir_close(dir);
  }

  film_free(season);
  return added;
}

static gint scan_directory_recursive(ReelApp *app, const gchar *path,
                                     gint depth) {
  if (depth > 10)
    return 0; /* Prevent infinite recursion */

  GDir *dir = g_dir_open(path, 0, NULL);
  if (dir == NULL)
    return 0;

  gint added = 0;
  const gchar *name;

  while ((name = g_dir_read_name(dir)) != NULL) {
    /* Skip hidden files */
    if (name[0] == '.')
      continue;

    gchar *full_path = g_build_filename(path, name, NULL);

    if (g_file_test(full_path, G_FILE_TEST_IS_DIR)) {
      /* Check for TV Season folder */
      gint season_num = 0;
      if (is_season_directory(name, &season_num)) {
        /* Parent folder name is show name */
        gchar *parent = g_path_get_dirname(full_path);
        gchar *parent_base = g_path_get_basename(parent);
        gchar *show_name = derive_show_name_from_dirname(parent_base);
        if (!show_name || !*show_name) {
          g_free(show_name);
          show_name = g_strdup(parent_base);
        }
        g_free(parent_base);
        g_free(parent);

        added += scan_tv_season(app, full_path, season_num, show_name);
        g_free(show_name);
      } else if (detect_season_from_episode_filenames(full_path, &season_num)) {
        /* Some libraries put episodes directly in a season folder named like
           "Show.Name.S01.1080p..." (no "Season 1" directory). */
        gchar *show_name = derive_show_name_from_dirname(name);
        if (!show_name || strlen(show_name) == 0) {
          g_free(show_name);
          show_name = utils_normalize_title(name);
        }

        added += scan_tv_season(app, full_path, season_num, show_name);
        g_free(show_name);
      } else {
        /* Recurse into normal subdirectory */
        added += scan_directory_recursive(app, full_path, depth + 1);
      }
    } else if (is_video_file(name)) {
      /* Only process as individual film if NOT inside a season folder
         (This is covered because we don't recurse into season folders except
         via scan_tv_season) */

      /* If this looks like an episodic filename and the parent folder is a
         single-season directory, treat it as a TV season instead of a film. */
      gint season_num = 0;
      gint episode_num = 0;
      if (parse_sxxeyy_from_filename(name, &season_num, &episode_num)) {
        (void)episode_num;
        gchar *dir_basename = g_path_get_basename(path);
        gint inferred_season = 0;
        gboolean single_season_dir =
            is_season_directory(dir_basename, &inferred_season) ||
            detect_season_from_episode_filenames(path, &inferred_season);

        if (single_season_dir) {
          if (inferred_season > 0)
            season_num = inferred_season;

          gchar *show_name = NULL;
          if (is_season_directory(dir_basename, &inferred_season)) {
            gchar *parent = g_path_get_dirname(full_path);
            gchar *parent_base = g_path_get_basename(parent);
            show_name = derive_show_name_from_dirname(parent_base);
            g_free(parent_base);
            g_free(parent);
          } else {
            show_name = derive_show_name_from_dirname(dir_basename);
            if (!show_name || strlen(show_name) == 0) {
              g_free(show_name);
              show_name = derive_show_name_from_episode_filename(name);
            }
          }

          if (!show_name || strlen(show_name) == 0) {
            g_free(show_name);
            show_name = utils_normalize_title(dir_basename);
          }

          added += scan_tv_season(app, path, season_num, show_name);
          g_free(show_name);
          g_free(dir_basename);
          g_free(full_path);
          continue;
        }

        g_free(dir_basename);
      }

      /* Check if already in database */
      if (db_is_file_tracked(app, full_path)) {
        g_free(full_path);
        continue;
      }

      /* Parse filename */
      gchar *title = NULL;
      gint year = 0;
      scanner_parse_filename(name, &title, &year);

      /* Parent folder fallback for generic/yearless filenames */
      gchar *folder_title = NULL;
      gint folder_year = 0;
      if (scanner_parse_parent_folder_fallback(full_path, &folder_title,
                                               &folder_year)) {
        if (is_generic_video_filename(title)) {
          g_free(title);
          title = folder_title;
          folder_title = NULL;
          year = folder_year;
        } else if (year == 0 && folder_year > 0 &&
                   utils_title_similarity(title, folder_title) >= 0.5) {
          year = folder_year;
        }
        g_free(folder_title);
      }

      /* Create film entry */
      Film *film = film_new();
      film->file_path = g_strdup(full_path);
      film->title = title; /* Takes ownership */
      film->year = year;
      film->added_date = g_get_real_time() / 1000000;
      film->match_status = MATCH_STATUS_UNMATCHED;
      film->media_type = MEDIA_FILM;

      if (db_film_insert(app, film)) {
        added++;
        g_print("Added: %s\n", full_path);
      }

      film_free(film);
    }

    g_free(full_path);
  }

  g_dir_close(dir);
  return added;
}

gint scanner_scan_directory(ReelApp *app, const gchar *path) {
  g_print("Scanning: %s\n", path);
  return scan_directory_recursive(app, path, 0);
}
