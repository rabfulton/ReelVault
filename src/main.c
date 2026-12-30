/*
 * ReelGTK - Film Collection Browser
 * Main entry point
 */

#include "app.h"
#include "config.h"
#include "db.h"
#include "window.h"
#include <gtk/gtk.h>
#include <locale.h>

static void on_activate(GtkApplication *gtk_app, gpointer user_data) {
  ReelApp *app = (ReelApp *)user_data;

  /* Initialize paths */
  if (!reel_app_init_paths(app)) {
    g_printerr("Failed to initialize application paths\n");
    return;
  }

  /* Load configuration */
  if (!config_load(app)) {
    g_print("No configuration found, will prompt for setup\n");
  }

  /* Initialize database */
  if (!db_init(app)) {
    GtkWidget *dialog = gtk_message_dialog_new(
        NULL, GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_OK,
        "Failed to initialize database at:\n%s", app->db_path);
    gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
    return;
  }

  /* Create and show main window */
  window_create(app);
  gtk_widget_show_all(app->window);

  /* Check if first run (no API key) */
  if (app->tmdb_api_key == NULL || strlen(app->tmdb_api_key) == 0) {
    /* TODO: Show first-run setup dialog */
    g_print("First run detected - setup required\n");
  }
}

static void on_shutdown(GtkApplication *gtk_app, gpointer user_data) {
  ReelApp *app = (ReelApp *)user_data;

  /* Close database */
  db_close(app);

  /* Save configuration */
  config_save(app);
}

int main(int argc, char *argv[]) {
  setlocale(LC_ALL, "");
  g_set_prgname("reelvault");
  g_set_application_name(APP_NAME);

  /* Create application state */
  ReelApp *app = reel_app_new();
  if (app == NULL) {
    g_printerr("Failed to create application\n");
    return 1;
  }

  /* Create GTK application */
  app->app = gtk_application_new(APP_ID, G_APPLICATION_DEFAULT_FLAGS);
  g_signal_connect(app->app, "activate", G_CALLBACK(on_activate), app);
  g_signal_connect(app->app, "shutdown", G_CALLBACK(on_shutdown), app);

  /* Run application */
  int status = g_application_run(G_APPLICATION(app->app), argc, argv);

  /* Cleanup */
  g_object_unref(app->app);
  reel_app_free(app);

  return status;
}

/* Application state management */

ReelApp *reel_app_new(void) {
  ReelApp *app = g_new0(ReelApp, 1);
  filter_state_init(&app->filter);
  app->tmdb_language = g_strdup(TMDB_DEFAULT_LANGUAGE);
  app->player_command = g_strdup("xdg-open");
  return app;
}

void reel_app_free(ReelApp *app) {
  if (app == NULL)
    return;

  filter_state_clear(&app->filter);

  g_free(app->db_path);
  g_free(app->config_path);
  g_free(app->cache_path);
  g_free(app->poster_cache_path);
  g_free(app->tmdb_api_key);
  g_free(app->tmdb_language);
  g_free(app->player_command);
  g_free(app->gtk_theme_name);
  g_free(app->system_gtk_theme_name);

  if (app->library_paths) {
    g_strfreev(app->library_paths);
  }

  /* Free film list */
  g_list_free_full(app->films, (GDestroyNotify)film_free);

  if (app->thread_pool) {
    g_thread_pool_free(app->thread_pool, TRUE, FALSE);
  }
  if (app->ui_queue) {
    g_async_queue_unref(app->ui_queue);
  }

  g_free(app);
}

gboolean reel_app_init_paths(ReelApp *app) {
  const gchar *config_home = g_get_user_config_dir();
  const gchar *cache_home = g_get_user_cache_dir();

  /* Config directory (with backward-compat fallback for previous app name) */
  gchar *config_dir = g_build_filename(config_home, CONFIG_DIR_NAME, NULL);
  gchar *old_config_dir = g_build_filename(config_home, "reelgtk", NULL);

  gchar *candidate_config = g_build_filename(config_dir, CONFIG_FILENAME, NULL);
  gchar *candidate_db = g_build_filename(config_dir, DB_FILENAME, NULL);
  gchar *old_config = g_build_filename(old_config_dir, CONFIG_FILENAME, NULL);
  gchar *old_db = g_build_filename(old_config_dir, DB_FILENAME, NULL);

  gboolean have_new = g_file_test(candidate_db, G_FILE_TEST_EXISTS) ||
                      g_file_test(candidate_config, G_FILE_TEST_EXISTS);
  gboolean have_old =
      g_file_test(old_db, G_FILE_TEST_EXISTS) ||
      g_file_test(old_config, G_FILE_TEST_EXISTS);

  const gchar *use_dir = config_dir;
  if (!have_new && have_old) {
    use_dir = old_config_dir;
  } else {
    if (g_mkdir_with_parents(config_dir, 0755) != 0) {
      g_printerr("Failed to create config directory: %s\n", config_dir);
      g_free(config_dir);
      g_free(old_config_dir);
      g_free(candidate_config);
      g_free(candidate_db);
      g_free(old_config);
      g_free(old_db);
      return FALSE;
    }
  }

  app->config_path = g_build_filename(use_dir, CONFIG_FILENAME, NULL);
  app->db_path = g_build_filename(use_dir, DB_FILENAME, NULL);

  g_free(candidate_config);
  g_free(candidate_db);
  g_free(old_config);
  g_free(old_db);
  g_free(config_dir);
  g_free(old_config_dir);

  /* Cache directory */
  gchar *cache_dir = g_build_filename(cache_home, CACHE_DIR_NAME, NULL);
  gchar *old_cache_dir = g_build_filename(cache_home, "reelgtk", NULL);

  const gchar *use_cache_dir = cache_dir;
  if (!g_file_test(cache_dir, G_FILE_TEST_IS_DIR) &&
      g_file_test(old_cache_dir, G_FILE_TEST_IS_DIR)) {
    use_cache_dir = old_cache_dir;
  } else {
    if (g_mkdir_with_parents(cache_dir, 0755) != 0) {
      g_printerr("Failed to create cache directory: %s\n", cache_dir);
      g_free(cache_dir);
      g_free(old_cache_dir);
      return FALSE;
    }
  }

  app->cache_path = g_strdup(use_cache_dir);
  if (g_mkdir_with_parents(app->cache_path, 0755) != 0) {
    g_printerr("Failed to create cache directory: %s\n", app->cache_path);
    g_free(cache_dir);
    g_free(old_cache_dir);
    return FALSE;
  }
  g_free(cache_dir);
  g_free(old_cache_dir);

  /* Poster cache directory */
  app->poster_cache_path = g_build_filename(app->cache_path, "posters", NULL);
  if (g_mkdir_with_parents(app->poster_cache_path, 0755) != 0) {
    g_printerr("Failed to create poster cache: %s\n", app->poster_cache_path);
    return FALSE;
  }

  return TRUE;
}

/* Film memory management */

Film *film_new(void) { return g_new0(Film, 1); }

void film_free(Film *film) {
  if (film == NULL)
    return;

  g_free(film->file_path);
  g_free(film->title);
  g_free(film->plot);
  g_free(film->poster_path);
  g_free(film->imdb_id);

  if (film->poster_pixbuf) {
    g_object_unref(film->poster_pixbuf);
  }

  g_free(film);
}

Film *film_copy(const Film *film) {
  if (film == NULL)
    return NULL;

  Film *copy = film_new();
  copy->id = film->id;
  copy->file_path = g_strdup(film->file_path);
  copy->title = g_strdup(film->title);
  copy->year = film->year;
  copy->runtime_minutes = film->runtime_minutes;
  copy->plot = g_strdup(film->plot);
  copy->poster_path = g_strdup(film->poster_path);
  copy->tmdb_id = film->tmdb_id;
  copy->imdb_id = g_strdup(film->imdb_id);
  copy->rating = film->rating;
  copy->added_date = film->added_date;
  copy->match_status = film->match_status;
  copy->media_type = film->media_type;
  copy->season_number = film->season_number;

  if (film->poster_pixbuf) {
    copy->poster_pixbuf = g_object_ref(film->poster_pixbuf);
  }

  return copy;
}

Episode *episode_new(void) { return g_new0(Episode, 1); }

void episode_free(Episode *episode) {
  if (episode == NULL)
    return;

  g_free(episode->title);
  g_free(episode->file_path);
  g_free(episode->plot);
  g_free(episode->air_date);

  g_free(episode);
}

/* Filter state */

static GPtrArray *ptr_array_clone_strings(const GPtrArray *src) {
  if (!src || src->len == 0)
    return NULL;
  GPtrArray *dst = g_ptr_array_new_with_free_func(g_free);
  for (guint i = 0; i < src->len; i++) {
    const gchar *s = (const gchar *)g_ptr_array_index(src, i);
    if (s)
      g_ptr_array_add(dst, g_strdup(s));
  }
  return dst;
}

static void ptr_array_clear_ptr(GPtrArray **arr) {
  if (arr && *arr) {
    g_ptr_array_unref(*arr);
    *arr = NULL;
  }
}

void filter_state_init(FilterState *filter) {
  memset(filter, 0, sizeof(FilterState));
  filter->rating_min = -1.0;
  filter->rating_max = -1.0;
  filter->runtime_min = -1;
  filter->runtime_max = -1;
  filter->media_type_filter = -1;
  filter->sort_by = g_strdup("title");
  filter->sort_ascending = TRUE;
}

void filter_state_reset_search_fields(FilterState *filter) {
  if (!filter)
    return;

  ptr_array_clear_ptr(&filter->include_genres);
  ptr_array_clear_ptr(&filter->exclude_genres);
  filter->exclude_year_from = 0;
  filter->exclude_year_to = 0;
  ptr_array_clear_ptr(&filter->actors);
  ptr_array_clear_ptr(&filter->exclude_actors);
  ptr_array_clear_ptr(&filter->directors);
  ptr_array_clear_ptr(&filter->exclude_directors);
  g_clear_pointer(&filter->search_text, g_free);
  ptr_array_clear_ptr(&filter->exclude_titles);
  g_clear_pointer(&filter->plot_text, g_free);
  ptr_array_clear_ptr(&filter->exclude_plots);
  filter->rating_min = -1.0;
  filter->rating_min_exclusive = FALSE;
  filter->rating_max = -1.0;
  filter->rating_max_exclusive = FALSE;
  filter->runtime_min = -1;
  filter->runtime_min_exclusive = FALSE;
  filter->runtime_max = -1;
  filter->runtime_max_exclusive = FALSE;
  filter->media_type_filter = -1;
  g_clear_pointer(&filter->status_filter, g_free);
  filter->negate_status_filter = FALSE;
  ptr_array_clear_ptr(&filter->include_paths);
  ptr_array_clear_ptr(&filter->exclude_paths);
  g_clear_pointer(&filter->imdb_id_filter, g_free);
  filter->tmdb_id_filter = 0;
}

void filter_state_clear(FilterState *filter) {
  if (!filter)
    return;
  filter_state_reset_search_fields(filter);
  g_clear_pointer(&filter->genre, g_free);
  g_clear_pointer(&filter->sort_by, g_free);
  filter->year_from = 0;
  filter->year_to = 0;
}

void filter_state_copy(FilterState *dst, const FilterState *src) {
  memset(dst, 0, sizeof(FilterState));
  dst->rating_min = -1.0;
  dst->rating_max = -1.0;
  dst->runtime_min = -1;
  dst->runtime_max = -1;
  dst->media_type_filter = -1;
  if (!src)
    return;

  dst->genre = g_strdup(src->genre);
  dst->include_genres = ptr_array_clone_strings(src->include_genres);
  dst->exclude_genres = ptr_array_clone_strings(src->exclude_genres);
  dst->year_from = src->year_from;
  dst->year_to = src->year_to;
  dst->exclude_year_from = src->exclude_year_from;
  dst->exclude_year_to = src->exclude_year_to;
  dst->actors = ptr_array_clone_strings(src->actors);
  dst->exclude_actors = ptr_array_clone_strings(src->exclude_actors);
  dst->directors = ptr_array_clone_strings(src->directors);
  dst->exclude_directors = ptr_array_clone_strings(src->exclude_directors);
  dst->search_text = g_strdup(src->search_text);
  dst->exclude_titles = ptr_array_clone_strings(src->exclude_titles);
  dst->plot_text = g_strdup(src->plot_text);
  dst->exclude_plots = ptr_array_clone_strings(src->exclude_plots);
  dst->rating_min = src->rating_min;
  dst->rating_min_exclusive = src->rating_min_exclusive;
  dst->rating_max = src->rating_max;
  dst->rating_max_exclusive = src->rating_max_exclusive;
  dst->runtime_min = src->runtime_min;
  dst->runtime_min_exclusive = src->runtime_min_exclusive;
  dst->runtime_max = src->runtime_max;
  dst->runtime_max_exclusive = src->runtime_max_exclusive;
  dst->media_type_filter = src->media_type_filter;
  dst->status_filter = g_strdup(src->status_filter);
  dst->negate_status_filter = src->negate_status_filter;
  dst->include_paths = ptr_array_clone_strings(src->include_paths);
  dst->exclude_paths = ptr_array_clone_strings(src->exclude_paths);
  dst->imdb_id_filter = g_strdup(src->imdb_id_filter);
  dst->tmdb_id_filter = src->tmdb_id_filter;
  dst->sort_by = g_strdup(src->sort_by);
  dst->sort_ascending = src->sort_ascending;
}
