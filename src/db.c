/*
 * ReelGTK - Database Layer
 * SQLite wrapper for film library storage
 */

#include "db.h"
#include <stdio.h>
#include <string.h>

/* SQL statements for schema creation */
static const char *SCHEMA_SQL =
    "CREATE TABLE IF NOT EXISTS films ("
    "    id INTEGER PRIMARY KEY,"
    "    file_path TEXT UNIQUE NOT NULL,"
    "    title TEXT,"
    "    year INTEGER,"
    "    runtime_minutes INTEGER,"
    "    plot TEXT,"
    "    poster_path TEXT,"
    "    tmdb_id INTEGER,"
    "    imdb_id TEXT,"
    "    rating REAL,"
    "    added_date INTEGER,"
    "    match_status INTEGER DEFAULT 0,"
    "    media_type INTEGER DEFAULT 0,"
    "    season_number INTEGER DEFAULT 0"
    ");"

    "CREATE TABLE IF NOT EXISTS film_files ("
    "    id INTEGER PRIMARY KEY,"
    "    film_id INTEGER REFERENCES films(id) ON DELETE CASCADE,"
    "    file_path TEXT UNIQUE NOT NULL,"
    "    label TEXT,"
    "    sort_order INTEGER DEFAULT 0"
    ");"

    "CREATE TABLE IF NOT EXISTS episodes ("
    "    id INTEGER PRIMARY KEY,"
    "    season_id INTEGER REFERENCES films(id) ON DELETE CASCADE,"
    "    episode_number INTEGER,"
    "    title TEXT,"
    "    file_path TEXT UNIQUE,"
    "    runtime_minutes INTEGER,"
    "    plot TEXT,"
    "    tmdb_id INTEGER,"
    "    air_date TEXT"
    ");"

    "CREATE TABLE IF NOT EXISTS genres ("
    "    id INTEGER PRIMARY KEY,"
    "    name TEXT UNIQUE"
    ");"

    "CREATE TABLE IF NOT EXISTS film_genres ("
    "    film_id INTEGER REFERENCES films(id) ON DELETE CASCADE,"
    "    genre_id INTEGER REFERENCES genres(id) ON DELETE CASCADE,"
    "    PRIMARY KEY (film_id, genre_id)"
    ");"

    "CREATE TABLE IF NOT EXISTS actors ("
    "    id INTEGER PRIMARY KEY,"
    "    name TEXT UNIQUE,"
    "    tmdb_id INTEGER"
    ");"

    "CREATE TABLE IF NOT EXISTS film_actors ("
    "    film_id INTEGER REFERENCES films(id) ON DELETE CASCADE,"
    "    actor_id INTEGER REFERENCES actors(id) ON DELETE CASCADE,"
    "    role TEXT,"
    "    cast_order INTEGER,"
    "    PRIMARY KEY (film_id, actor_id)"
    ");"

    "CREATE TABLE IF NOT EXISTS directors ("
    "    id INTEGER PRIMARY KEY,"
    "    name TEXT UNIQUE,"
    "    tmdb_id INTEGER"
    ");"

    "CREATE TABLE IF NOT EXISTS film_directors ("
    "    film_id INTEGER REFERENCES films(id) ON DELETE CASCADE,"
    "    director_id INTEGER REFERENCES directors(id) ON DELETE CASCADE,"
    "    PRIMARY KEY (film_id, director_id)"
    ");"

    "CREATE INDEX IF NOT EXISTS idx_films_year ON films(year);"
    "CREATE INDEX IF NOT EXISTS idx_films_title ON films(title);"
    "CREATE INDEX IF NOT EXISTS idx_films_match_status ON films(match_status);"
    "CREATE INDEX IF NOT EXISTS idx_films_tmdb_id ON films(tmdb_id);"
    "CREATE INDEX IF NOT EXISTS idx_films_rating ON films(rating);"
    "CREATE INDEX IF NOT EXISTS idx_films_added_date ON films(added_date);"
    "CREATE INDEX IF NOT EXISTS idx_film_files_film_id ON film_files(film_id);";

gboolean db_init(ReelApp *app) {
  int rc = sqlite3_open(app->db_path, &app->db);
  if (rc != SQLITE_OK) {
    g_printerr("Cannot open database: %s\n", sqlite3_errmsg(app->db));
    return FALSE;
  }

  /* Enable foreign keys */
  char *err_msg = NULL;
  rc = sqlite3_exec(app->db, "PRAGMA foreign_keys = ON;", NULL, NULL, &err_msg);
  if (rc != SQLITE_OK) {
    g_printerr("Failed to enable foreign keys: %s\n", err_msg);
    sqlite3_free(err_msg);
  }

  /* Create schema */
  rc = sqlite3_exec(app->db, SCHEMA_SQL, NULL, NULL, &err_msg);
  if (rc != SQLITE_OK) {
    g_printerr("Failed to create schema: %s\n", err_msg);
    sqlite3_free(err_msg);
    sqlite3_close(app->db);
    app->db = NULL;
    return FALSE;
  }

  /* Migration: Add new columns if they don't exist (ignore errors if they do)
   */
  sqlite3_exec(app->db,
               "ALTER TABLE films ADD COLUMN media_type INTEGER DEFAULT 0",
               NULL, NULL, NULL);
  sqlite3_exec(app->db,
               "ALTER TABLE films ADD COLUMN season_number INTEGER DEFAULT 0",
               NULL, NULL, NULL);

  /* Additional indexes (ignore errors if already exist) */
  sqlite3_exec(app->db, "CREATE INDEX IF NOT EXISTS idx_films_rating ON films(rating);",
               NULL, NULL, NULL);
  sqlite3_exec(app->db,
               "CREATE INDEX IF NOT EXISTS idx_films_added_date ON films(added_date);",
               NULL, NULL, NULL);

  g_print("Database initialized: %s\n", app->db_path);
  return TRUE;
}

void db_close(ReelApp *app) {
  if (app->db) {
    sqlite3_close(app->db);
    app->db = NULL;
  }
}

/* Film CRUD operations */

gboolean db_film_insert(ReelApp *app, Film *film) {
  const char *sql =
      "INSERT INTO films (file_path, title, year, runtime_minutes, plot, "
      "poster_path, tmdb_id, imdb_id, rating, added_date, match_status, "
      "media_type, season_number) "
      "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";

  sqlite3_stmt *stmt;
  int rc = sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL);
  if (rc != SQLITE_OK) {
    g_printerr("Failed to prepare insert: %s\n", sqlite3_errmsg(app->db));
    return FALSE;
  }

  sqlite3_bind_text(stmt, 1, film->file_path, -1, SQLITE_STATIC);
  sqlite3_bind_text(stmt, 2, film->title, -1, SQLITE_STATIC);
  sqlite3_bind_int(stmt, 3, film->year);
  sqlite3_bind_int(stmt, 4, film->runtime_minutes);
  sqlite3_bind_text(stmt, 5, film->plot, -1, SQLITE_STATIC);
  sqlite3_bind_text(stmt, 6, film->poster_path, -1, SQLITE_STATIC);
  sqlite3_bind_int(stmt, 7, film->tmdb_id);
  sqlite3_bind_text(stmt, 8, film->imdb_id, -1, SQLITE_STATIC);
  sqlite3_bind_double(stmt, 9, film->rating);
  sqlite3_bind_int64(stmt, 10, film->added_date);
  sqlite3_bind_int(stmt, 11, film->match_status);
  sqlite3_bind_int(stmt, 12, film->media_type);
  sqlite3_bind_int(stmt, 13, film->season_number);

  rc = sqlite3_step(stmt);
  if (rc != SQLITE_DONE) {
    g_printerr("Failed to insert film: %s\n", sqlite3_errmsg(app->db));
    sqlite3_finalize(stmt);
    return FALSE;
  }

  film->id = sqlite3_last_insert_rowid(app->db);
  sqlite3_finalize(stmt);
  return TRUE;
}

gboolean db_film_update(ReelApp *app, const Film *film) {
  const char *sql =
      "UPDATE films SET title=?, year=?, runtime_minutes=?, plot=?, "
      "poster_path=?, tmdb_id=?, imdb_id=?, rating=?, match_status=?, "
      "media_type=?, season_number=? "
      "WHERE id=?";

  sqlite3_stmt *stmt;
  int rc = sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL);
  if (rc != SQLITE_OK) {
    g_printerr("Failed to prepare update: %s\n", sqlite3_errmsg(app->db));
    return FALSE;
  }

  sqlite3_bind_text(stmt, 1, film->title, -1, SQLITE_STATIC);
  sqlite3_bind_int(stmt, 2, film->year);
  sqlite3_bind_int(stmt, 3, film->runtime_minutes);
  sqlite3_bind_text(stmt, 4, film->plot, -1, SQLITE_STATIC);
  sqlite3_bind_text(stmt, 5, film->poster_path, -1, SQLITE_STATIC);
  sqlite3_bind_int(stmt, 6, film->tmdb_id);
  sqlite3_bind_text(stmt, 7, film->imdb_id, -1, SQLITE_STATIC);
  sqlite3_bind_double(stmt, 8, film->rating);
  sqlite3_bind_int(stmt, 9, film->match_status);
  sqlite3_bind_int(stmt, 10, film->media_type);
  sqlite3_bind_int(stmt, 11, film->season_number);
  sqlite3_bind_int64(stmt, 12, film->id);

  rc = sqlite3_step(stmt);
  sqlite3_finalize(stmt);

  return rc == SQLITE_DONE;
}

gboolean db_film_delete(ReelApp *app, gint64 film_id) {
  const char *sql = "DELETE FROM films WHERE id=?";

  sqlite3_stmt *stmt;
  int rc = sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL);
  if (rc != SQLITE_OK)
    return FALSE;

  sqlite3_bind_int64(stmt, 1, film_id);
  rc = sqlite3_step(stmt);
  sqlite3_finalize(stmt);

  return rc == SQLITE_DONE;
}

gboolean db_film_clear_associations(ReelApp *app, gint64 film_id) {
  if (!app || !app->db)
    return FALSE;

  const char *sqls[] = {
      "DELETE FROM film_genres WHERE film_id=?",
      "DELETE FROM film_actors WHERE film_id=?",
      "DELETE FROM film_directors WHERE film_id=?",
      NULL,
  };

  for (int i = 0; sqls[i] != NULL; i++) {
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(app->db, sqls[i], -1, &stmt, NULL) != SQLITE_OK) {
      if (stmt)
        sqlite3_finalize(stmt);
      return FALSE;
    }
    sqlite3_bind_int64(stmt, 1, film_id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE)
      return FALSE;
  }

  return TRUE;
}

static Film *film_from_row(sqlite3_stmt *stmt) {
  Film *film = film_new();

  film->id = sqlite3_column_int64(stmt, 0);
  film->file_path = g_strdup((const gchar *)sqlite3_column_text(stmt, 1));
  film->title = g_strdup((const gchar *)sqlite3_column_text(stmt, 2));
  film->year = sqlite3_column_int(stmt, 3);
  film->runtime_minutes = sqlite3_column_int(stmt, 4);
  film->plot = g_strdup((const gchar *)sqlite3_column_text(stmt, 5));
  film->poster_path = g_strdup((const gchar *)sqlite3_column_text(stmt, 6));
  film->tmdb_id = sqlite3_column_int(stmt, 7);
  film->imdb_id = g_strdup((const gchar *)sqlite3_column_text(stmt, 8));
  film->rating = sqlite3_column_double(stmt, 9);
  film->added_date = sqlite3_column_int64(stmt, 10);
  film->match_status = sqlite3_column_int(stmt, 11);

  /* Check for new columns (indices 12 and 13) */
  if (sqlite3_column_count(stmt) > 12) {
    film->media_type = sqlite3_column_int(stmt, 12);
    film->season_number = sqlite3_column_int(stmt, 13);
  }

  return film;
}

sqlite3 *db_open_readonly(const gchar *db_path) {
  sqlite3 *db = NULL;
  if (sqlite3_open_v2(db_path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
    if (db)
      sqlite3_close(db);
    return NULL;
  }
  return db;
}

void db_close_handle(sqlite3 *db) {
  if (db)
    sqlite3_close(db);
}

typedef enum {
  SQL_BIND_TEXT = 0,
  SQL_BIND_INT = 1,
  SQL_BIND_DOUBLE = 2
} SqlBindKind;

typedef struct {
  SqlBindKind kind;
  gchar *text_val;
  gint int_val;
  gdouble double_val;
} SqlBind;

static void sql_bind_clear(gpointer data) {
  SqlBind *b = (SqlBind *)data;
  g_free(b->text_val);
}

static void bind_add_text(GArray *binds, const gchar *val) {
  SqlBind b = {SQL_BIND_TEXT, g_strdup(val ? val : ""), 0, 0.0};
  g_array_append_val(binds, b);
}

static void bind_add_int(GArray *binds, gint val) {
  SqlBind b = {SQL_BIND_INT, NULL, val, 0.0};
  g_array_append_val(binds, b);
}

static void bind_add_double(GArray *binds, gdouble val) {
  SqlBind b = {SQL_BIND_DOUBLE, NULL, 0, val};
  g_array_append_val(binds, b);
}

static void add_condition(GString *sql, gboolean *has_where,
                          const gchar *expr) {
  g_string_append_printf(sql, " %s %s", (*has_where) ? "AND" : "WHERE", expr);
  *has_where = TRUE;
}

static void add_genre_condition(GString *sql, gboolean *has_where,
                                GArray *binds, const gchar *genre_name,
                                gboolean negate) {
  if (!genre_name || !*genre_name)
    return;

  const gchar *extra = NULL;
  if (g_ascii_strcasecmp(genre_name, "Science Fiction") == 0 ||
      g_ascii_strcasecmp(genre_name, "Fantasy") == 0) {
    extra = "Sci-Fi & Fantasy";
  } else if (g_ascii_strcasecmp(genre_name, "Action") == 0 ||
             g_ascii_strcasecmp(genre_name, "Adventure") == 0) {
    extra = "Action & Adventure";
  } else if (g_ascii_strcasecmp(genre_name, "War") == 0) {
    extra = "War & Politics";
  }

  g_string_append_printf(
      sql,
      " %s %s (SELECT 1 FROM film_genres fg JOIN genres g ON fg.genre_id = "
      "g.id WHERE fg.film_id = f.id AND g.name COLLATE NOCASE IN (?%s))",
      (*has_where) ? "AND" : "WHERE", negate ? "NOT EXISTS" : "EXISTS",
      extra ? ", ?" : "");
  *has_where = TRUE;

  bind_add_text(binds, genre_name);
  if (extra) {
    bind_add_text(binds, extra);
  }
}

static GList *db_films_query_internal(sqlite3 *db, const FilterState *filter,
                                      gboolean paged, gint limit, gint offset) {
  if (!db)
    return NULL;

  GString *sql = g_string_new("SELECT f.* FROM films f");
  GArray *binds = g_array_new(FALSE, TRUE, sizeof(SqlBind));
  g_array_set_clear_func(binds, sql_bind_clear);
  gboolean has_where = FALSE;

  if (filter) {
    if (filter->genre && *filter->genre) {
      add_genre_condition(sql, &has_where, binds, filter->genre, FALSE);
    }
    if (filter->include_genres) {
      for (guint i = 0; i < filter->include_genres->len; i++) {
        add_genre_condition(
            sql, &has_where, binds,
            (const gchar *)g_ptr_array_index(filter->include_genres, i), FALSE);
      }
    }
    if (filter->exclude_genres) {
      for (guint i = 0; i < filter->exclude_genres->len; i++) {
        add_genre_condition(
            sql, &has_where, binds,
            (const gchar *)g_ptr_array_index(filter->exclude_genres, i), TRUE);
      }
    }

    if (filter->year_from > 0) {
      add_condition(sql, &has_where, "f.year >= ?");
      bind_add_int(binds, filter->year_from);
    }
    if (filter->year_to > 0) {
      add_condition(sql, &has_where, "f.year > 0 AND f.year <= ?");
      bind_add_int(binds, filter->year_to);
    }
    if (filter->exclude_year_from > 0 && filter->exclude_year_to > 0) {
      add_condition(sql, &has_where, "NOT (f.year >= ? AND f.year <= ?)");
      bind_add_int(binds, filter->exclude_year_from);
      bind_add_int(binds, filter->exclude_year_to);
    } else if (filter->exclude_year_from > 0) {
      add_condition(sql, &has_where, "NOT (f.year >= ?)");
      bind_add_int(binds, filter->exclude_year_from);
    } else if (filter->exclude_year_to > 0) {
      add_condition(sql, &has_where, "NOT (f.year > 0 AND f.year <= ?)");
      bind_add_int(binds, filter->exclude_year_to);
    }

    if (filter->search_text && *filter->search_text) {
      gchar *pat = g_strdup_printf("%%%s%%", filter->search_text);
      add_condition(sql, &has_where, "f.title LIKE ?");
      bind_add_text(binds, pat);
      g_free(pat);
    }
    if (filter->exclude_titles) {
      for (guint i = 0; i < filter->exclude_titles->len; i++) {
        const gchar *t =
            (const gchar *)g_ptr_array_index(filter->exclude_titles, i);
        if (t && *t) {
          gchar *pat = g_strdup_printf("%%%s%%", t);
          add_condition(sql, &has_where, "COALESCE(f.title, '') NOT LIKE ?");
          bind_add_text(binds, pat);
          g_free(pat);
        }
      }
    }

    if (filter->plot_text && *filter->plot_text) {
      gchar *pat = g_strdup_printf("%%%s%%", filter->plot_text);
      add_condition(sql, &has_where, "f.plot LIKE ?");
      bind_add_text(binds, pat);
      g_free(pat);
    }
    if (filter->exclude_plots) {
      for (guint i = 0; i < filter->exclude_plots->len; i++) {
        const gchar *p =
            (const gchar *)g_ptr_array_index(filter->exclude_plots, i);
        if (p && *p) {
          gchar *pat = g_strdup_printf("%%%s%%", p);
          add_condition(sql, &has_where, "COALESCE(f.plot, '') NOT LIKE ?");
          bind_add_text(binds, pat);
          g_free(pat);
        }
      }
    }

    if (filter->actors) {
      for (guint i = 0; i < filter->actors->len; i++) {
        const gchar *a = (const gchar *)g_ptr_array_index(filter->actors, i);
        if (a && *a) {
          gchar *pat = g_strdup_printf("%%%s%%", a);
          add_condition(sql, &has_where,
                        "EXISTS (SELECT 1 FROM film_actors fa JOIN actors a "
                        "ON fa.actor_id = a.id WHERE fa.film_id = f.id AND "
                        "a.name LIKE ?)");
          bind_add_text(binds, pat);
          g_free(pat);
        }
      }
    }
    if (filter->exclude_actors) {
      for (guint i = 0; i < filter->exclude_actors->len; i++) {
        const gchar *a =
            (const gchar *)g_ptr_array_index(filter->exclude_actors, i);
        if (a && *a) {
          gchar *pat = g_strdup_printf("%%%s%%", a);
          add_condition(sql, &has_where,
                        "NOT EXISTS (SELECT 1 FROM film_actors fa JOIN actors "
                        "a ON fa.actor_id = a.id WHERE fa.film_id = f.id AND "
                        "a.name LIKE ?)");
          bind_add_text(binds, pat);
          g_free(pat);
        }
      }
    }

    if (filter->directors) {
      for (guint i = 0; i < filter->directors->len; i++) {
        const gchar *d = (const gchar *)g_ptr_array_index(filter->directors, i);
        if (d && *d) {
          gchar *pat = g_strdup_printf("%%%s%%", d);
          add_condition(sql, &has_where,
                        "EXISTS (SELECT 1 FROM film_directors fd JOIN "
                        "directors d ON fd.director_id = d.id WHERE "
                        "fd.film_id = f.id AND d.name LIKE ?)");
          bind_add_text(binds, pat);
          g_free(pat);
        }
      }
    }
    if (filter->exclude_directors) {
      for (guint i = 0; i < filter->exclude_directors->len; i++) {
        const gchar *d =
            (const gchar *)g_ptr_array_index(filter->exclude_directors, i);
        if (d && *d) {
          gchar *pat = g_strdup_printf("%%%s%%", d);
          add_condition(sql, &has_where,
                        "NOT EXISTS (SELECT 1 FROM film_directors fd JOIN "
                        "directors d ON fd.director_id = d.id WHERE "
                        "fd.film_id = f.id AND d.name LIKE ?)");
          bind_add_text(binds, pat);
          g_free(pat);
        }
      }
    }

    if (filter->rating_min >= 0.0 || filter->rating_max >= 0.0) {
      add_condition(sql, &has_where, "f.rating > 0");
      if (filter->rating_min >= 0.0) {
        add_condition(sql, &has_where,
                      filter->rating_min_exclusive ? "f.rating > ?"
                                                   : "f.rating >= ?");
        bind_add_double(binds, filter->rating_min);
      }
      if (filter->rating_max >= 0.0) {
        add_condition(sql, &has_where,
                      filter->rating_max_exclusive ? "f.rating < ?"
                                                   : "f.rating <= ?");
        bind_add_double(binds, filter->rating_max);
      }
    }

    if (filter->runtime_min >= 0 || filter->runtime_max >= 0) {
      add_condition(sql, &has_where, "f.runtime_minutes > 0");
      if (filter->runtime_min >= 0) {
        add_condition(sql, &has_where,
                      filter->runtime_min_exclusive
                          ? "f.runtime_minutes > ?"
                          : "f.runtime_minutes >= ?");
        bind_add_int(binds, filter->runtime_min);
      }
      if (filter->runtime_max >= 0) {
        add_condition(sql, &has_where,
                      filter->runtime_max_exclusive
                          ? "f.runtime_minutes < ?"
                          : "f.runtime_minutes <= ?");
        bind_add_int(binds, filter->runtime_max);
      }
    }

    if (filter->media_type_filter >= 0) {
      add_condition(sql, &has_where, "f.media_type = ?");
      bind_add_int(binds, filter->media_type_filter);
    }

    if (filter->status_filter && *filter->status_filter) {
      const gchar *expr = NULL;
      if (g_strcmp0(filter->status_filter, "unmatched") == 0) {
        expr = "f.match_status = 0";
      } else if (g_strcmp0(filter->status_filter, "matched") == 0) {
        expr = "f.match_status IN (1, 2)";
      } else if (g_strcmp0(filter->status_filter, "auto") == 0) {
        expr = "f.match_status = 1";
      } else if (g_strcmp0(filter->status_filter, "manual") == 0) {
        expr = "f.match_status = 2";
      } else if (g_strcmp0(filter->status_filter, "ignored") == 0) {
        expr = "f.match_status = 3";
      }
      if (expr) {
        if (filter->negate_status_filter) {
          gchar *wrapped = g_strdup_printf("NOT (%s)", expr);
          add_condition(sql, &has_where, wrapped);
          g_free(wrapped);
        } else {
          add_condition(sql, &has_where, expr);
        }
      }
    }

    if (filter->include_paths) {
      for (guint i = 0; i < filter->include_paths->len; i++) {
        const gchar *p =
            (const gchar *)g_ptr_array_index(filter->include_paths, i);
        if (p && *p) {
          gchar *pat = g_strdup_printf("%%%s%%", p);
          add_condition(sql, &has_where, "f.file_path LIKE ?");
          bind_add_text(binds, pat);
          g_free(pat);
        }
      }
    }
    if (filter->exclude_paths) {
      for (guint i = 0; i < filter->exclude_paths->len; i++) {
        const gchar *p =
            (const gchar *)g_ptr_array_index(filter->exclude_paths, i);
        if (p && *p) {
          gchar *pat = g_strdup_printf("%%%s%%", p);
          add_condition(sql, &has_where,
                        "COALESCE(f.file_path, '') NOT LIKE ?");
          bind_add_text(binds, pat);
          g_free(pat);
        }
      }
    }

    if (filter->imdb_id_filter && *filter->imdb_id_filter) {
      gchar *lower = g_ascii_strdown(filter->imdb_id_filter, -1);
      add_condition(sql, &has_where, "LOWER(COALESCE(f.imdb_id, '')) = ?");
      bind_add_text(binds, lower);
      g_free(lower);
    }

    if (filter->tmdb_id_filter > 0) {
      add_condition(sql, &has_where, "f.tmdb_id = ?");
      bind_add_int(binds, filter->tmdb_id_filter);
    }
  }

  if (filter && filter->sort_by) {
    if (g_strcmp0(filter->sort_by, "year") == 0) {
      g_string_append(sql, " ORDER BY f.year");
    } else if (g_strcmp0(filter->sort_by, "rating") == 0) {
      g_string_append(sql, " ORDER BY f.rating");
    } else if (g_strcmp0(filter->sort_by, "added") == 0) {
      g_string_append(sql, " ORDER BY f.added_date");
    } else {
      g_string_append(sql, " ORDER BY f.title COLLATE NOCASE");
    }
    g_string_append(sql, (filter->sort_ascending ? " ASC" : " DESC"));
  } else {
    g_string_append(sql, " ORDER BY f.title COLLATE NOCASE ASC");
  }

  if (paged && limit > 0) {
    g_string_append(sql, " LIMIT ? OFFSET ?");
    bind_add_int(binds, limit);
    bind_add_int(binds, offset);
  }

  sqlite3_stmt *stmt = NULL;
  int rc = sqlite3_prepare_v2(db, sql->str, -1, &stmt, NULL);
  g_string_free(sql, TRUE);
  if (rc != SQLITE_OK) {
    g_printerr("Failed to query films: %s\n", sqlite3_errmsg(db));
    g_array_unref(binds);
    return NULL;
  }

  for (guint i = 0; i < binds->len; i++) {
    SqlBind *b = &g_array_index(binds, SqlBind, i);
    int idx = (int)i + 1;
    if (b->kind == SQL_BIND_TEXT) {
      sqlite3_bind_text(stmt, idx, b->text_val, -1, SQLITE_TRANSIENT);
    } else if (b->kind == SQL_BIND_INT) {
      sqlite3_bind_int(stmt, idx, b->int_val);
    } else if (b->kind == SQL_BIND_DOUBLE) {
      sqlite3_bind_double(stmt, idx, b->double_val);
    }
  }

  GList *films = NULL;
  while (sqlite3_step(stmt) == SQLITE_ROW) {
    films = g_list_append(films, film_from_row(stmt));
  }

  sqlite3_finalize(stmt);
  g_array_unref(binds);
  return films;
}

GList *db_films_get_page_db(sqlite3 *db, const FilterState *filter, gint limit,
                            gint offset) {
  return db_films_query_internal(db, filter, TRUE, limit, offset);
}

gint db_films_count_db(sqlite3 *db) {
  const char *sql = "SELECT COUNT(*) FROM films";
  sqlite3_stmt *stmt;
  int count = 0;
  if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
    if (sqlite3_step(stmt) == SQLITE_ROW) {
      count = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
  }
  return count;
}

gint db_films_count_unmatched_db(sqlite3 *db) {
  const char *sql = "SELECT COUNT(*) FROM films WHERE match_status = 0";
  sqlite3_stmt *stmt;
  int count = 0;
  if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
    if (sqlite3_step(stmt) == SQLITE_ROW) {
      count = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
  }
  return count;
}

static FilmFile *film_file_from_row(sqlite3_stmt *stmt) {
  FilmFile *file = g_new0(FilmFile, 1);
  file->id = sqlite3_column_int64(stmt, 0);
  file->film_id = sqlite3_column_int64(stmt, 1);
  file->file_path = g_strdup((const gchar *)sqlite3_column_text(stmt, 2));
  file->label = g_strdup((const gchar *)sqlite3_column_text(stmt, 3));
  file->sort_order = sqlite3_column_int(stmt, 4);
  return file;
}

void film_file_free(FilmFile *file) {
  if (!file)
    return;
  g_free(file->file_path);
  g_free(file->label);
  g_free(file);
}

gboolean db_film_file_attach(ReelApp *app, gint64 film_id,
                             const gchar *file_path, const gchar *label,
                             gint sort_order) {
  const char *sql = "INSERT OR IGNORE INTO film_files (film_id, file_path, "
                    "label, sort_order) VALUES (?, ?, ?, ?)";

  sqlite3_stmt *stmt;
  int rc = sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL);
  if (rc != SQLITE_OK)
    return FALSE;

  sqlite3_bind_int64(stmt, 1, film_id);
  sqlite3_bind_text(stmt, 2, file_path, -1, SQLITE_STATIC);
  sqlite3_bind_text(stmt, 3, label, -1, SQLITE_STATIC);
  sqlite3_bind_int(stmt, 4, sort_order);

  rc = sqlite3_step(stmt);
  sqlite3_finalize(stmt);
  return rc == SQLITE_DONE;
}

gboolean db_film_file_delete(ReelApp *app, gint64 film_file_id) {
  const char *sql = "DELETE FROM film_files WHERE id=?";

  sqlite3_stmt *stmt;
  int rc = sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL);
  if (rc != SQLITE_OK)
    return FALSE;

  sqlite3_bind_int64(stmt, 1, film_file_id);
  rc = sqlite3_step(stmt);
  sqlite3_finalize(stmt);

  return rc == SQLITE_DONE;
}

GList *db_film_files_get(ReelApp *app, gint64 film_id) {
  const char *sql =
      "SELECT id, film_id, file_path, label, sort_order FROM film_files "
      "WHERE film_id = ? ORDER BY sort_order ASC, id ASC";

  sqlite3_stmt *stmt;
  int rc = sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL);
  if (rc != SQLITE_OK)
    return NULL;

  sqlite3_bind_int64(stmt, 1, film_id);

  GList *files = NULL;
  while (sqlite3_step(stmt) == SQLITE_ROW) {
    files = g_list_append(files, film_file_from_row(stmt));
  }

  sqlite3_finalize(stmt);
  return files;
}

gboolean db_is_file_tracked(ReelApp *app, const gchar *file_path) {
  const char *sql =
      "SELECT 1 FROM films WHERE file_path = ? "
      "UNION ALL "
      "SELECT 1 FROM film_files WHERE file_path = ? "
      "UNION ALL "
      "SELECT 1 FROM episodes WHERE file_path = ? "
      "LIMIT 1";

  sqlite3_stmt *stmt;
  int rc = sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL);
  if (rc != SQLITE_OK)
    return FALSE;

  sqlite3_bind_text(stmt, 1, file_path, -1, SQLITE_STATIC);
  sqlite3_bind_text(stmt, 2, file_path, -1, SQLITE_STATIC);
  sqlite3_bind_text(stmt, 3, file_path, -1, SQLITE_STATIC);

  gboolean exists = (sqlite3_step(stmt) == SQLITE_ROW);
  sqlite3_finalize(stmt);
  return exists;
}

Film *db_film_get_by_id(ReelApp *app, gint64 film_id) {
  const char *sql = "SELECT * FROM films WHERE id=?";

  sqlite3_stmt *stmt;
  int rc = sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL);
  if (rc != SQLITE_OK)
    return NULL;

  sqlite3_bind_int64(stmt, 1, film_id);

  Film *film = NULL;
  if (sqlite3_step(stmt) == SQLITE_ROW) {
    film = film_from_row(stmt);
  }

  sqlite3_finalize(stmt);
  return film;
}

Film *db_film_get_by_path(ReelApp *app, const gchar *file_path) {
  const char *sql = "SELECT * FROM films WHERE file_path=?";

  sqlite3_stmt *stmt;
  int rc = sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL);
  if (rc != SQLITE_OK)
    return NULL;

  sqlite3_bind_text(stmt, 1, file_path, -1, SQLITE_STATIC);

  Film *film = NULL;
  if (sqlite3_step(stmt) == SQLITE_ROW) {
    film = film_from_row(stmt);
  }

  sqlite3_finalize(stmt);
  return film;
}

GList *db_films_get_all(ReelApp *app, const FilterState *filter) {
  if (!app || !app->db)
    return NULL;
  return db_films_query_internal(app->db, filter, FALSE, 0, 0);
}

GList *db_films_get_unmatched(ReelApp *app) {
  const char *sql =
      "SELECT * FROM films WHERE match_status = 0 ORDER BY file_path";

  sqlite3_stmt *stmt;
  int rc = sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL);
  if (rc != SQLITE_OK)
    return NULL;

  GList *films = NULL;
  while (sqlite3_step(stmt) == SQLITE_ROW) {
    Film *film = film_from_row(stmt);
    films = g_list_append(films, film);
  }

  sqlite3_finalize(stmt);
  return films;
}

gint db_films_count(ReelApp *app) {
  const char *sql = "SELECT COUNT(*) FROM films";
  sqlite3_stmt *stmt;
  int count = 0;

  if (sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL) == SQLITE_OK) {
    if (sqlite3_step(stmt) == SQLITE_ROW) {
      count = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
  }

  return count;
}

gint db_films_count_unmatched(ReelApp *app) {
  const char *sql = "SELECT COUNT(*) FROM films WHERE match_status = 0";
  sqlite3_stmt *stmt;
  int count = 0;

  if (sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL) == SQLITE_OK) {
    if (sqlite3_step(stmt) == SQLITE_ROW) {
      count = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
  }

  return count;
}

/* Genre operations */

static gint db_get_or_create_genre(ReelApp *app, const gchar *name) {
  /* Try to find existing */
  const char *sql_find = "SELECT id FROM genres WHERE name = ?";
  sqlite3_stmt *stmt;
  gint id = -1;

  if (sqlite3_prepare_v2(app->db, sql_find, -1, &stmt, NULL) == SQLITE_OK) {
    sqlite3_bind_text(stmt, 1, name, -1, SQLITE_STATIC);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
      id = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
  }

  if (id >= 0)
    return id;

  /* Create new */
  const char *sql_insert = "INSERT INTO genres (name) VALUES (?)";
  if (sqlite3_prepare_v2(app->db, sql_insert, -1, &stmt, NULL) == SQLITE_OK) {
    sqlite3_bind_text(stmt, 1, name, -1, SQLITE_STATIC);
    if (sqlite3_step(stmt) == SQLITE_DONE) {
      id = sqlite3_last_insert_rowid(app->db);
    }
    sqlite3_finalize(stmt);
  }

  return id;
}

gboolean db_genre_add_to_film(ReelApp *app, gint64 film_id,
                              const gchar *genre) {
  gint genre_id = db_get_or_create_genre(app, genre);
  if (genre_id < 0)
    return FALSE;

  const char *sql =
      "INSERT OR IGNORE INTO film_genres (film_id, genre_id) VALUES (?, ?)";
  sqlite3_stmt *stmt;

  if (sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL) != SQLITE_OK)
    return FALSE;

  sqlite3_bind_int64(stmt, 1, film_id);
  sqlite3_bind_int(stmt, 2, genre_id);

  int rc = sqlite3_step(stmt);
  sqlite3_finalize(stmt);

  return rc == SQLITE_DONE;
}

GList *db_genres_get_for_film(ReelApp *app, gint64 film_id) {
  const char *sql = "SELECT g.name FROM genres g"
                    " JOIN film_genres fg ON g.id = fg.genre_id"
                    " WHERE fg.film_id = ?"
                    " ORDER BY g.name";

  sqlite3_stmt *stmt;
  GList *genres = NULL;

  if (sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL) == SQLITE_OK) {
    sqlite3_bind_int64(stmt, 1, film_id);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
      genres = g_list_append(
          genres, g_strdup((const gchar *)sqlite3_column_text(stmt, 0)));
    }
    sqlite3_finalize(stmt);
  }

  return genres;
}

static gint genre_name_cmp(gconstpointer a, gconstpointer b) {
  return g_ascii_strcasecmp((const gchar *)a, (const gchar *)b);
}

static void add_canonical_genre(GHashTable *seen, const gchar *raw) {
  if (!raw || !*raw)
    return;

  if (g_ascii_strcasecmp(raw, "Sci-Fi & Fantasy") == 0) {
    g_hash_table_add(seen, g_strdup("Science Fiction"));
    g_hash_table_add(seen, g_strdup("Fantasy"));
  } else if (g_ascii_strcasecmp(raw, "Action & Adventure") == 0) {
    g_hash_table_add(seen, g_strdup("Action"));
    g_hash_table_add(seen, g_strdup("Adventure"));
  } else if (g_ascii_strcasecmp(raw, "War & Politics") == 0) {
    g_hash_table_add(seen, g_strdup("War"));
  } else {
    g_hash_table_add(seen, g_strdup(raw));
  }
}

GList *db_genres_get_all(ReelApp *app) {
  const char *sql = "SELECT DISTINCT g.name FROM genres g"
                    " JOIN film_genres fg ON g.id = fg.genre_id"
                    " ORDER BY g.name";

  sqlite3_stmt *stmt;
  GHashTable *seen =
      g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);

  if (sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL) == SQLITE_OK) {
    while (sqlite3_step(stmt) == SQLITE_ROW) {
      add_canonical_genre(seen, (const gchar *)sqlite3_column_text(stmt, 0));
    }
    sqlite3_finalize(stmt);
  }

  GList *genres = NULL;
  GHashTableIter iter;
  gpointer key;
  g_hash_table_iter_init(&iter, seen);
  while (g_hash_table_iter_next(&iter, &key, NULL)) {
    genres = g_list_prepend(genres, g_strdup((const gchar *)key));
  }
  g_hash_table_destroy(seen);

  return g_list_sort(genres, genre_name_cmp);
}

/* Actor operations */

static gint db_get_or_create_actor(ReelApp *app, const gchar *name,
                                   gint tmdb_id) {
  const char *sql_find = "SELECT id FROM actors WHERE name = ?";
  sqlite3_stmt *stmt;
  gint id = -1;

  if (sqlite3_prepare_v2(app->db, sql_find, -1, &stmt, NULL) == SQLITE_OK) {
    sqlite3_bind_text(stmt, 1, name, -1, SQLITE_STATIC);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
      id = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
  }

  if (id >= 0)
    return id;

  const char *sql_insert = "INSERT INTO actors (name, tmdb_id) VALUES (?, ?)";
  if (sqlite3_prepare_v2(app->db, sql_insert, -1, &stmt, NULL) == SQLITE_OK) {
    sqlite3_bind_text(stmt, 1, name, -1, SQLITE_STATIC);
    sqlite3_bind_int(stmt, 2, tmdb_id);
    if (sqlite3_step(stmt) == SQLITE_DONE) {
      id = sqlite3_last_insert_rowid(app->db);
    }
    sqlite3_finalize(stmt);
  }

  return id;
}

gboolean db_actor_add_to_film(ReelApp *app, gint64 film_id, const gchar *name,
                              const gchar *role, gint cast_order,
                              gint tmdb_id) {
  gint actor_id = db_get_or_create_actor(app, name, tmdb_id);
  if (actor_id < 0)
    return FALSE;

  const char *sql = "INSERT OR REPLACE INTO film_actors (film_id, actor_id, "
                    "role, cast_order) VALUES (?, ?, ?, ?)";
  sqlite3_stmt *stmt;

  if (sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL) != SQLITE_OK)
    return FALSE;

  sqlite3_bind_int64(stmt, 1, film_id);
  sqlite3_bind_int(stmt, 2, actor_id);
  sqlite3_bind_text(stmt, 3, role, -1, SQLITE_STATIC);
  sqlite3_bind_int(stmt, 4, cast_order);

  int rc = sqlite3_step(stmt);
  sqlite3_finalize(stmt);

  return rc == SQLITE_DONE;
}

GList *db_actors_get_for_film(ReelApp *app, gint64 film_id) {
  const char *sql =
      "SELECT a.id, a.name, fa.role, fa.cast_order, a.tmdb_id FROM actors a"
      " JOIN film_actors fa ON a.id = fa.actor_id"
      " WHERE fa.film_id = ?"
      " ORDER BY fa.cast_order";

  sqlite3_stmt *stmt;
  GList *actors = NULL;

  if (sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL) == SQLITE_OK) {
    sqlite3_bind_int64(stmt, 1, film_id);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
      DbCastMember *member = g_new0(DbCastMember, 1);
      member->id = sqlite3_column_int(stmt, 0);
      member->name = g_strdup((const gchar *)sqlite3_column_text(stmt, 1));
      member->role = g_strdup((const gchar *)sqlite3_column_text(stmt, 2));
      member->cast_order = sqlite3_column_int(stmt, 3);
      member->tmdb_id = sqlite3_column_int(stmt, 4);
      actors = g_list_append(actors, member);
    }
    sqlite3_finalize(stmt);
  }

  return actors;
}

GList *db_actors_get_all(ReelApp *app) {
  const char *sql = "SELECT DISTINCT name FROM actors ORDER BY name";

  sqlite3_stmt *stmt;
  GList *actors = NULL;

  if (sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL) == SQLITE_OK) {
    while (sqlite3_step(stmt) == SQLITE_ROW) {
      actors = g_list_append(
          actors, g_strdup((const gchar *)sqlite3_column_text(stmt, 0)));
    }
    sqlite3_finalize(stmt);
  }

  return actors;
}

/* Director operations */

static gint db_get_or_create_director(ReelApp *app, const gchar *name,
                                      gint tmdb_id) {
  const char *sql_find = "SELECT id FROM directors WHERE name = ?";
  sqlite3_stmt *stmt;
  gint id = -1;

  if (sqlite3_prepare_v2(app->db, sql_find, -1, &stmt, NULL) == SQLITE_OK) {
    sqlite3_bind_text(stmt, 1, name, -1, SQLITE_STATIC);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
      id = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
  }

  if (id >= 0)
    return id;

  const char *sql_insert =
      "INSERT INTO directors (name, tmdb_id) VALUES (?, ?)";
  if (sqlite3_prepare_v2(app->db, sql_insert, -1, &stmt, NULL) == SQLITE_OK) {
    sqlite3_bind_text(stmt, 1, name, -1, SQLITE_STATIC);
    sqlite3_bind_int(stmt, 2, tmdb_id);
    if (sqlite3_step(stmt) == SQLITE_DONE) {
      id = sqlite3_last_insert_rowid(app->db);
    }
    sqlite3_finalize(stmt);
  }

  return id;
}

gboolean db_director_add_to_film(ReelApp *app, gint64 film_id,
                                 const gchar *name, gint tmdb_id) {
  gint director_id = db_get_or_create_director(app, name, tmdb_id);
  if (director_id < 0)
    return FALSE;

  const char *sql = "INSERT OR IGNORE INTO film_directors (film_id, "
                    "director_id) VALUES (?, ?)";
  sqlite3_stmt *stmt;

  if (sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL) != SQLITE_OK)
    return FALSE;

  sqlite3_bind_int64(stmt, 1, film_id);
  sqlite3_bind_int(stmt, 2, director_id);

  int rc = sqlite3_step(stmt);
  sqlite3_finalize(stmt);

  return rc == SQLITE_DONE;
}

GList *db_directors_get_for_film(ReelApp *app, gint64 film_id) {
  const char *sql = "SELECT d.id, d.name, d.tmdb_id FROM directors d"
                    " JOIN film_directors fd ON d.id = fd.director_id"
                    " WHERE fd.film_id = ?";

  sqlite3_stmt *stmt;
  GList *directors = NULL;

  if (sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL) == SQLITE_OK) {
    sqlite3_bind_int64(stmt, 1, film_id);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
      DbPerson *person = g_new0(DbPerson, 1);
      person->id = sqlite3_column_int(stmt, 0);
      person->name = g_strdup((const gchar *)sqlite3_column_text(stmt, 1));
      person->tmdb_id = sqlite3_column_int(stmt, 2);
      directors = g_list_append(directors, person);
    }
    sqlite3_finalize(stmt);
  }

  return directors;
}

GList *db_directors_get_all(ReelApp *app) {
  const char *sql = "SELECT DISTINCT name FROM directors ORDER BY name";

  sqlite3_stmt *stmt;
  GList *directors = NULL;

  if (sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL) == SQLITE_OK) {
    while (sqlite3_step(stmt) == SQLITE_ROW) {
      directors = g_list_append(
          directors, g_strdup((const gchar *)sqlite3_column_text(stmt, 0)));
    }
    sqlite3_finalize(stmt);
  }

  return directors;
}

/* Helper cleanup functions */

void db_person_free(DbPerson *person) {
  if (person) {
    g_free(person->name);
    g_free(person);
  }
}

/* Episode operations */

static Episode *episode_from_row(sqlite3_stmt *stmt) {
  Episode *episode = episode_new();

  episode->id = sqlite3_column_int64(stmt, 0);
  episode->season_id = sqlite3_column_int64(stmt, 1);
  episode->episode_number = sqlite3_column_int(stmt, 2);
  episode->title = g_strdup((const gchar *)sqlite3_column_text(stmt, 3));
  episode->file_path = g_strdup((const gchar *)sqlite3_column_text(stmt, 4));
  episode->runtime_minutes = sqlite3_column_int(stmt, 5);
  episode->plot = g_strdup((const gchar *)sqlite3_column_text(stmt, 6));
  episode->tmdb_id = sqlite3_column_int(stmt, 7);
  episode->air_date = g_strdup((const gchar *)sqlite3_column_text(stmt, 8));

  return episode;
}

gboolean db_episode_insert(ReelApp *app, Episode *episode) {
  const char *sql =
      "INSERT INTO episodes (season_id, episode_number, title, file_path, "
      "runtime_minutes, plot, tmdb_id, air_date) "
      "VALUES (?, ?, ?, ?, ?, ?, ?, ?)";

  sqlite3_stmt *stmt;
  int rc = sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL);
  if (rc != SQLITE_OK) {
    g_printerr("Failed to prepare episode insert: %s\n",
               sqlite3_errmsg(app->db));
    return FALSE;
  }

  sqlite3_bind_int64(stmt, 1, episode->season_id);
  sqlite3_bind_int(stmt, 2, episode->episode_number);
  sqlite3_bind_text(stmt, 3, episode->title, -1, SQLITE_STATIC);
  sqlite3_bind_text(stmt, 4, episode->file_path, -1, SQLITE_STATIC);
  sqlite3_bind_int(stmt, 5, episode->runtime_minutes);
  sqlite3_bind_text(stmt, 6, episode->plot, -1, SQLITE_STATIC);
  sqlite3_bind_int(stmt, 7, episode->tmdb_id);
  sqlite3_bind_text(stmt, 8, episode->air_date, -1, SQLITE_STATIC);

  rc = sqlite3_step(stmt);
  if (rc != SQLITE_DONE) {
    g_printerr("Failed to insert episode: %s\n", sqlite3_errmsg(app->db));
    sqlite3_finalize(stmt);
    return FALSE;
  }

  episode->id = sqlite3_last_insert_rowid(app->db);
  sqlite3_finalize(stmt);
  return TRUE;
}

gboolean db_episode_update(ReelApp *app, const Episode *episode) {
  const char *sql =
      "UPDATE episodes SET season_id=?, episode_number=?, title=?, "
      "runtime_minutes=?, plot=?, tmdb_id=?, air_date=? "
      "WHERE id=?";

  sqlite3_stmt *stmt;
  int rc = sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL);
  if (rc != SQLITE_OK) {
    g_printerr("Failed to prepare episode update: %s\n",
               sqlite3_errmsg(app->db));
    return FALSE;
  }

  sqlite3_bind_int64(stmt, 1, episode->season_id);
  sqlite3_bind_int(stmt, 2, episode->episode_number);
  sqlite3_bind_text(stmt, 3, episode->title, -1, SQLITE_STATIC);
  sqlite3_bind_int(stmt, 4, episode->runtime_minutes);
  sqlite3_bind_text(stmt, 5, episode->plot, -1, SQLITE_STATIC);
  sqlite3_bind_int(stmt, 6, episode->tmdb_id);
  sqlite3_bind_text(stmt, 7, episode->air_date, -1, SQLITE_STATIC);
  sqlite3_bind_int64(stmt, 8, episode->id);

  rc = sqlite3_step(stmt);
  sqlite3_finalize(stmt);

  return rc == SQLITE_DONE;
}

GList *db_episodes_get_for_season(ReelApp *app, gint64 season_id) {
  const char *sql =
      "SELECT * FROM episodes WHERE season_id = ? ORDER BY episode_number";

  sqlite3_stmt *stmt;
  int rc = sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL);
  if (rc != SQLITE_OK)
    return NULL;

  sqlite3_bind_int64(stmt, 1, season_id);

  GList *list = NULL;
  while (sqlite3_step(stmt) == SQLITE_ROW) {
    list = g_list_append(list, episode_from_row(stmt));
  }

  sqlite3_finalize(stmt);
  return list;
}

Episode *db_episode_get_by_path(ReelApp *app, const gchar *file_path) {
  const char *sql = "SELECT * FROM episodes WHERE file_path = ?";

  sqlite3_stmt *stmt;
  int rc = sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL);
  if (rc != SQLITE_OK)
    return NULL;

  sqlite3_bind_text(stmt, 1, file_path, -1, SQLITE_STATIC);

  Episode *episode = NULL;
  if (sqlite3_step(stmt) == SQLITE_ROW) {
    episode = episode_from_row(stmt);
  }

  sqlite3_finalize(stmt);
  return episode;
}

gint db_episodes_count_for_season(ReelApp *app, gint64 season_id) {
  const char *sql = "SELECT COUNT(*) FROM episodes WHERE season_id = ?";
  sqlite3_stmt *stmt;
  int count = 0;

  if (sqlite3_prepare_v2(app->db, sql, -1, &stmt, NULL) == SQLITE_OK) {
    sqlite3_bind_int64(stmt, 1, season_id);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
      count = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
  }

  return count;
}

void db_cast_member_free(DbCastMember *member) {
  if (member) {
    g_free(member->name);
    g_free(member->role);
    g_free(member);
  }
}
