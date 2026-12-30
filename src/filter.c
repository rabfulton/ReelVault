/*
 * ReelGTK - Filter Bar
 * Filter and sort controls for the film grid
 */

#include "filter.h"
#include "db.h"
#include "window.h"
#include <stdlib.h>
#include <string.h>

/* Widget references stored on filter bar */
typedef struct {
  GtkWidget *genre_combo;
  GtkWidget *year_combo;
  GtkWidget *search_entry;
  GtkWidget *sort_combo;
  GtkWidget *sort_order_btn;
} FilterWidgets;

static void on_filter_changed(GtkWidget *widget, gpointer user_data);
static void on_search_changed(GtkSearchEntry *entry, gpointer user_data);
static void on_sort_order_clicked(GtkButton *button, gpointer user_data);
static void on_scan_clicked(GtkButton *button, gpointer user_data);
static void on_settings_clicked(GtkButton *button, gpointer user_data);
static void parse_search_text(ReelApp *app, const gchar *text);
static void update_filter_state(ReelApp *app);

GtkWidget *filter_bar_create(ReelApp *app) {
  /* Use a 3-column grid so the search entry can be accurately centered. */
  GtkWidget *bar = gtk_grid_new();
  gtk_widget_set_hexpand(bar, TRUE);
  gtk_widget_set_halign(bar, GTK_ALIGN_FILL);
  gtk_widget_set_margin_start(bar, 12);
  gtk_widget_set_margin_end(bar, 12);
  gtk_widget_set_margin_top(bar, 8);
  gtk_widget_set_margin_bottom(bar, 8);
  gtk_grid_set_column_spacing(GTK_GRID(bar), 12);
  gtk_grid_set_row_spacing(GTK_GRID(bar), 0);

  GtkStyleContext *ctx = gtk_widget_get_style_context(bar);
  gtk_style_context_add_class(ctx, "filter-bar");

  FilterWidgets *widgets = g_new0(FilterWidgets, 1);
  g_object_set_data_full(G_OBJECT(bar), "widgets", widgets, g_free);
  g_object_set_data(G_OBJECT(bar), "app", app);

  /* Layout: left controls, centered search, right controls */
  GtkWidget *left = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_widget_set_halign(left, GTK_ALIGN_START);
  gtk_grid_attach(GTK_GRID(bar), left, 0, 0, 1, 1);

  GtkWidget *right = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_widget_set_halign(right, GTK_ALIGN_END);
  gtk_grid_attach(GTK_GRID(bar), right, 2, 0, 1, 1);

  /* Keep left/right regions equal width so the center column is truly centered. */
  GtkSizeGroup *side_group = gtk_size_group_new(GTK_SIZE_GROUP_HORIZONTAL);
  gtk_size_group_add_widget(side_group, left);
  gtk_size_group_add_widget(side_group, right);
  g_object_unref(side_group);

  /* Keep right-column controls flush-right while preserving equal side widths. */
  GtkWidget *right_spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
  gtk_box_pack_start(GTK_BOX(right), right_spacer, TRUE, TRUE, 0);

  /* Centered search entry */
  GtkWidget *search_entry = gtk_search_entry_new();
  gtk_entry_set_placeholder_text(GTK_ENTRY(search_entry), "Search films...");
  gtk_widget_set_tooltip_text(
      search_entry,
      "Search by title, or combine key:value tokens (prefix with - to exclude):\n"
      "  year:1999, 1990-1999, >=2015, 90s | decade:80s\n"
      "  actor:/cast:Name | director:Name | genre:sci-fi\n"
      "  rating:>=8, 7-8.5 | runtime:<2h, 90-120\n"
      "  type:movie|tv | status:unmatched|matched|manual | is:tv\n"
      "  plot:keyword | path:4k | imdb:tt... | tmdb:603");
  gtk_widget_set_size_request(search_entry, 420, -1);
  gtk_widget_set_halign(search_entry, GTK_ALIGN_CENTER);
  gtk_widget_set_hexpand(search_entry, TRUE);
  g_signal_connect(search_entry, "search-changed",
                   G_CALLBACK(on_search_changed), app);
  gtk_grid_attach(GTK_GRID(bar), search_entry, 1, 0, 1, 1);
  widgets->search_entry = search_entry;

  /* Genre filter */
  GtkWidget *genre_combo = gtk_combo_box_text_new();
  gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(genre_combo), "", "All Genres");
  gtk_combo_box_set_active(GTK_COMBO_BOX(genre_combo), 0);
  g_signal_connect(genre_combo, "changed", G_CALLBACK(on_filter_changed), app);
  gtk_box_pack_start(GTK_BOX(left), genre_combo, FALSE, FALSE, 0);
  widgets->genre_combo = genre_combo;

  /* Year filter */
  GtkWidget *year_combo = gtk_combo_box_text_new();
  gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(year_combo), "", "All Years");
  gtk_combo_box_set_active(GTK_COMBO_BOX(year_combo), 0);

  /* Add decade options */
  gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(year_combo), "2020s", "2020s");
  gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(year_combo), "2010s", "2010s");
  gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(year_combo), "2000s", "2000s");
  gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(year_combo), "1990s", "1990s");
  gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(year_combo), "1980s", "1980s");
  gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(year_combo), "older",
                            "Before 1980");

  g_signal_connect(year_combo, "changed", G_CALLBACK(on_filter_changed), app);
  gtk_box_pack_start(GTK_BOX(left), year_combo, FALSE, FALSE, 0);
  widgets->year_combo = year_combo;

  /* Sort controls */
  GtkWidget *sort_label = gtk_label_new("Sort:");
  gtk_box_pack_start(GTK_BOX(right), sort_label, FALSE, FALSE, 0);

  GtkWidget *sort_combo = gtk_combo_box_text_new();
  gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(sort_combo), "title", "Title");
  gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(sort_combo), "year", "Year");
  gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(sort_combo), "rating", "Rating");
  gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(sort_combo), "added",
                            "Date Added");
  gtk_combo_box_set_active(GTK_COMBO_BOX(sort_combo), 0);
  g_signal_connect(sort_combo, "changed", G_CALLBACK(on_filter_changed), app);
  gtk_box_pack_start(GTK_BOX(right), sort_combo, FALSE, FALSE, 0);
  widgets->sort_combo = sort_combo;

  /* Sort order button */
  GtkWidget *sort_order_btn = gtk_button_new_from_icon_name(
      "view-sort-ascending-symbolic", GTK_ICON_SIZE_BUTTON);
  gtk_widget_set_tooltip_text(sort_order_btn, "Toggle sort order");
  g_signal_connect(sort_order_btn, "clicked", G_CALLBACK(on_sort_order_clicked),
                   app);
  gtk_box_pack_start(GTK_BOX(right), sort_order_btn, FALSE, FALSE, 0);
  widgets->sort_order_btn = sort_order_btn;

  /* Scan + Settings (moved from title bar) */
  GtkWidget *scan_btn = gtk_button_new_from_icon_name("view-refresh-symbolic",
                                                      GTK_ICON_SIZE_BUTTON);
  gtk_widget_set_tooltip_text(scan_btn, "Scan Library");
  g_signal_connect(scan_btn, "clicked", G_CALLBACK(on_scan_clicked), app);
  gtk_box_pack_start(GTK_BOX(right), scan_btn, FALSE, FALSE, 0);

  GtkWidget *settings_btn = gtk_button_new_from_icon_name(
      "emblem-system-symbolic", GTK_ICON_SIZE_BUTTON);
  gtk_widget_set_tooltip_text(settings_btn, "Settings");
  g_signal_connect(settings_btn, "clicked", G_CALLBACK(on_settings_clicked),
                   app);
  gtk_box_pack_start(GTK_BOX(right), settings_btn, FALSE, FALSE, 0);

  return bar;
}

void filter_bar_refresh(ReelApp *app) {
  if (!app->filter_bar)
    return;

  FilterWidgets *widgets =
      g_object_get_data(G_OBJECT(app->filter_bar), "widgets");
  if (!widgets)
    return;

  const gchar *prev_genre_id =
      gtk_combo_box_get_active_id(GTK_COMBO_BOX(widgets->genre_combo));
  gchar *prev_genre_id_copy = g_strdup(prev_genre_id ? prev_genre_id : "");

  /* Block signals while updating */
  g_signal_handlers_block_matched(widgets->genre_combo, G_SIGNAL_MATCH_FUNC, 0,
                                  0, NULL, G_CALLBACK(on_filter_changed), NULL);

  /* Clear and repopulate genre combo */
  gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(widgets->genre_combo));
  gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(widgets->genre_combo), "",
                            "All Genres");

  GList *genres = db_genres_get_all(app);
  for (GList *l = genres; l != NULL; l = l->next) {
    gchar *genre = (gchar *)l->data;
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(widgets->genre_combo), genre,
                              genre);
  }
  g_list_free_full(genres, g_free);

  if (prev_genre_id_copy && *prev_genre_id_copy) {
    if (!gtk_combo_box_set_active_id(GTK_COMBO_BOX(widgets->genre_combo),
                                     prev_genre_id_copy)) {
      gtk_combo_box_set_active(GTK_COMBO_BOX(widgets->genre_combo), 0);
    }
  } else {
    gtk_combo_box_set_active(GTK_COMBO_BOX(widgets->genre_combo), 0);
  }

  /* Unblock signals */
  g_signal_handlers_unblock_matched(widgets->genre_combo, G_SIGNAL_MATCH_FUNC,
                                    0, 0, NULL, G_CALLBACK(on_filter_changed),
                                    NULL);

  /* Keep filter state consistent with the refreshed widget state. */
  update_filter_state(app);
  g_free(prev_genre_id_copy);
}

void filter_bar_reset(ReelApp *app) {
  if (!app->filter_bar)
    return;

  FilterWidgets *widgets =
      g_object_get_data(G_OBJECT(app->filter_bar), "widgets");
  if (!widgets)
    return;

  /* Reset all controls */
  gtk_combo_box_set_active(GTK_COMBO_BOX(widgets->genre_combo), 0);
  gtk_combo_box_set_active(GTK_COMBO_BOX(widgets->year_combo), 0);
  gtk_combo_box_set_active(GTK_COMBO_BOX(widgets->sort_combo), 0);
  gtk_entry_set_text(GTK_ENTRY(widgets->search_entry), "");

  /* Clear filter state */
  filter_state_clear(&app->filter);
  filter_state_init(&app->filter);

  window_refresh_films(app);
}

void filter_bar_focus_search(ReelApp *app) {
  if (!app || !app->filter_bar)
    return;

  FilterWidgets *widgets =
      g_object_get_data(G_OBJECT(app->filter_bar), "widgets");
  if (!widgets || !widgets->search_entry)
    return;

  gtk_widget_grab_focus(widgets->search_entry);
  gtk_editable_select_region(GTK_EDITABLE(widgets->search_entry), 0, -1);
}

static void update_filter_state(ReelApp *app) {
  FilterWidgets *widgets =
      g_object_get_data(G_OBJECT(app->filter_bar), "widgets");
  if (!widgets)
    return;

  /* Clear current filter */
  g_free(app->filter.genre);
  g_free(app->filter.sort_by);

  /* Genre */
  gchar *genre_id = gtk_combo_box_text_get_active_text(
      GTK_COMBO_BOX_TEXT(widgets->genre_combo));
  if (genre_id && strlen(genre_id) > 0 &&
      g_strcmp0(genre_id, "All Genres") != 0) {
    app->filter.genre = genre_id;
  } else {
    app->filter.genre = NULL;
    g_free(genre_id);
  }

  /* Year range */
  const gchar *year_id =
      gtk_combo_box_get_active_id(GTK_COMBO_BOX(widgets->year_combo));
  app->filter.year_from = 0;
  app->filter.year_to = 0;

  if (year_id) {
    if (g_strcmp0(year_id, "2020s") == 0) {
      app->filter.year_from = 2020;
      app->filter.year_to = 2029;
    } else if (g_strcmp0(year_id, "2010s") == 0) {
      app->filter.year_from = 2010;
      app->filter.year_to = 2019;
    } else if (g_strcmp0(year_id, "2000s") == 0) {
      app->filter.year_from = 2000;
      app->filter.year_to = 2009;
    } else if (g_strcmp0(year_id, "1990s") == 0) {
      app->filter.year_from = 1990;
      app->filter.year_to = 1999;
    } else if (g_strcmp0(year_id, "1980s") == 0) {
      app->filter.year_from = 1980;
      app->filter.year_to = 1989;
    } else if (g_strcmp0(year_id, "older") == 0) {
      app->filter.year_to = 1979;
    }
  }

  /* Sort */
  const gchar *sort_id =
      gtk_combo_box_get_active_id(GTK_COMBO_BOX(widgets->sort_combo));
  app->filter.sort_by = g_strdup(sort_id ? sort_id : "title");
}

static void on_filter_changed(GtkWidget *widget, gpointer user_data) {
  (void)widget;
  ReelApp *app = (ReelApp *)user_data;
  update_filter_state(app);
  FilterWidgets *widgets =
      g_object_get_data(G_OBJECT(app->filter_bar), "widgets");
  if (widgets && widgets->search_entry) {
    parse_search_text(
        app, gtk_entry_get_text(GTK_ENTRY(widgets->search_entry)));
  }
  window_refresh_films(app);
}

static void on_search_changed(GtkSearchEntry *entry, gpointer user_data) {
  ReelApp *app = (ReelApp *)user_data;
  update_filter_state(app);
  parse_search_text(app, gtk_entry_get_text(GTK_ENTRY(entry)));
  window_refresh_films(app);
}

static void add_str_token(GPtrArray **arr, const gchar *val) {
  if (!arr || !val || !*val)
    return;
  if (!*arr) {
    *arr = g_ptr_array_new_with_free_func(g_free);
  }
  g_ptr_array_add(*arr, g_strdup(val));
}

static gboolean parse_decade_value(const gchar *raw, gint *out_from,
                                   gint *out_to) {
  if (!raw || !*raw)
    return FALSE;
  gchar *s = g_ascii_strdown(raw, -1);
  g_strstrip(s);
  gsize len = strlen(s);
  if (len > 0 && s[len - 1] == 's') {
    s[--len] = '\0';
  }
  char *endptr = NULL;
  long val = strtol(s, &endptr, 10);
  gboolean ok = (endptr && *endptr == '\0' && len > 0);
  g_free(s);
  if (!ok)
    return FALSE;

  if (len == 2 && val >= 0 && val <= 99) {
    gint base = (val <= 29) ? (2000 + ((gint)val / 10) * 10)
                            : (1900 + ((gint)val / 10) * 10);
    *out_from = base;
    *out_to = base + 9;
    return TRUE;
  }
  if (len == 4 && val >= 1880 && val <= 2099) {
    gint base = ((gint)val / 10) * 10;
    *out_from = base;
    *out_to = base + 9;
    return TRUE;
  }
  return FALSE;
}

static gboolean parse_year_spec(const gchar *raw, gint *out_from,
                                gint *out_to) {
  *out_from = 0;
  *out_to = 0;
  if (!raw || !*raw)
    return FALSE;

  gchar *s = g_ascii_strdown(raw, -1);
  g_strstrip(s);
  gsize len = strlen(s);
  if (len == 0) {
    g_free(s);
    return FALSE;
  }

  if (s[len - 1] == 's') {
    gboolean ok = parse_decade_value(s, out_from, out_to);
    g_free(s);
    return ok;
  }

  GRegex *re_cmp = g_regex_new("^(>=|<=|>|<)(\\d{4})$", 0, 0, NULL);
  GMatchInfo *mi = NULL;
  if (g_regex_match(re_cmp, s, 0, &mi)) {
    gchar *op = g_match_info_fetch(mi, 1);
    gchar *ys = g_match_info_fetch(mi, 2);
    gint y = atoi(ys);
    if (g_strcmp0(op, ">=") == 0)
      *out_from = y;
    else if (g_strcmp0(op, ">") == 0)
      *out_from = y + 1;
    else if (g_strcmp0(op, "<=") == 0)
      *out_to = y;
    else if (g_strcmp0(op, "<") == 0)
      *out_to = y - 1;
    g_free(op);
    g_free(ys);
    g_match_info_free(mi);
    g_regex_unref(re_cmp);
    g_free(s);
    return TRUE;
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_cmp);

  GRegex *re_range =
      g_regex_new("^(\\d{4})?(?:-|\\.\\.)(\\d{4})?$", 0, 0, NULL);
  mi = NULL;
  if (g_regex_match(re_range, s, 0, &mi)) {
    gchar *y1 = g_match_info_fetch(mi, 1);
    gchar *y2 = g_match_info_fetch(mi, 2);
    gboolean any = (y1 && *y1) || (y2 && *y2);
    if (any) {
      if (y1 && *y1)
        *out_from = atoi(y1);
      if (y2 && *y2)
        *out_to = atoi(y2);
      if (*out_from > 0 && *out_to > 0 && *out_from > *out_to) {
        gint tmp = *out_from;
        *out_from = *out_to;
        *out_to = tmp;
      }
    }
    g_free(y1);
    g_free(y2);
    g_match_info_free(mi);
    g_regex_unref(re_range);
    g_free(s);
    return any;
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_range);

  GRegex *re_exact = g_regex_new("^(\\d{4})$", 0, 0, NULL);
  mi = NULL;
  if (g_regex_match(re_exact, s, 0, &mi)) {
    gint y = atoi(s);
    *out_from = y;
    *out_to = y;
    g_match_info_free(mi);
    g_regex_unref(re_exact);
    g_free(s);
    return TRUE;
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_exact);
  g_free(s);
  return FALSE;
}

static gboolean parse_rating_spec(const gchar *raw, gboolean negated,
                                  FilterState *filter) {
  if (!raw || !*raw)
    return FALSE;

  GRegex *re_range = g_regex_new(
      "^(\\d+(?:\\.\\d+)?)(?:-|\\.\\.)(\\d+(?:\\.\\d+)?)$", 0, 0, NULL);
  GMatchInfo *mi = NULL;
  if (g_regex_match(re_range, raw, 0, &mi)) {
    gchar *s1 = g_match_info_fetch(mi, 1);
    gchar *s2 = g_match_info_fetch(mi, 2);
    gdouble lo = g_ascii_strtod(s1, NULL);
    gdouble hi = g_ascii_strtod(s2, NULL);
    if (lo > hi) {
      gdouble tmp = lo;
      lo = hi;
      hi = tmp;
    }
    if (!negated) {
      filter->rating_min = lo;
      filter->rating_min_exclusive = FALSE;
      filter->rating_max = hi;
      filter->rating_max_exclusive = FALSE;
    }
    g_free(s1);
    g_free(s2);
    g_match_info_free(mi);
    g_regex_unref(re_range);
    return TRUE;
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_range);

  GRegex *re_cmp =
      g_regex_new("^(>=|<=|>|<)(\\d+(?:\\.\\d+)?)$", 0, 0, NULL);
  mi = NULL;
  if (g_regex_match(re_cmp, raw, 0, &mi)) {
    gchar *op = g_match_info_fetch(mi, 1);
    gchar *vs = g_match_info_fetch(mi, 2);
    gdouble v = g_ascii_strtod(vs, NULL);
    if (!negated) {
      if (g_strcmp0(op, ">=") == 0) {
        filter->rating_min = v;
        filter->rating_min_exclusive = FALSE;
      } else if (g_strcmp0(op, ">") == 0) {
        filter->rating_min = v;
        filter->rating_min_exclusive = TRUE;
      } else if (g_strcmp0(op, "<=") == 0) {
        filter->rating_max = v;
        filter->rating_max_exclusive = FALSE;
      } else if (g_strcmp0(op, "<") == 0) {
        filter->rating_max = v;
        filter->rating_max_exclusive = TRUE;
      }
    } else {
      if (g_strcmp0(op, ">=") == 0) {
        filter->rating_max = v;
        filter->rating_max_exclusive = TRUE;
      } else if (g_strcmp0(op, ">") == 0) {
        filter->rating_max = v;
        filter->rating_max_exclusive = FALSE;
      } else if (g_strcmp0(op, "<=") == 0) {
        filter->rating_min = v;
        filter->rating_min_exclusive = TRUE;
      } else if (g_strcmp0(op, "<") == 0) {
        filter->rating_min = v;
        filter->rating_min_exclusive = FALSE;
      }
    }
    g_free(op);
    g_free(vs);
    g_match_info_free(mi);
    g_regex_unref(re_cmp);
    return TRUE;
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_cmp);

  GRegex *re_bare = g_regex_new("^(\\d+(?:\\.\\d+)?)\\+?$", 0, 0, NULL);
  mi = NULL;
  if (g_regex_match(re_bare, raw, 0, &mi)) {
    gchar *vs = g_match_info_fetch(mi, 1);
    gdouble v = g_ascii_strtod(vs, NULL);
    if (!negated) {
      filter->rating_min = v;
      filter->rating_min_exclusive = FALSE;
    } else {
      filter->rating_max = v;
      filter->rating_max_exclusive = TRUE;
    }
    g_free(vs);
    g_match_info_free(mi);
    g_regex_unref(re_bare);
    return TRUE;
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_bare);
  return FALSE;
}

static gint parse_duration_minutes(const gchar *raw) {
  if (!raw || !*raw)
    return -1;

  gchar *s = g_ascii_strdown(raw, -1);
  g_strstrip(s);

  GRegex *re_hm =
      g_regex_new("^(\\d+(?:\\.\\d+)?)h(?:(\\d+)m?)?$", 0, 0, NULL);
  GMatchInfo *mi = NULL;
  if (g_regex_match(re_hm, s, 0, &mi)) {
    gchar *hs = g_match_info_fetch(mi, 1);
    gchar *ms = g_match_info_fetch(mi, 2);
    gdouble hours = g_ascii_strtod(hs, NULL);
    gint extra = (ms && *ms) ? atoi(ms) : 0;
    g_free(hs);
    g_free(ms);
    g_match_info_free(mi);
    g_regex_unref(re_hm);
    g_free(s);
    return (gint)(hours * 60.0 + 0.5) + extra;
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_hm);

  GRegex *re_min = g_regex_new("^(\\d+)(?:m|min)?$", 0, 0, NULL);
  mi = NULL;
  if (g_regex_match(re_min, s, 0, &mi)) {
    gchar *ms = g_match_info_fetch(mi, 1);
    gint mins = atoi(ms);
    g_free(ms);
    g_match_info_free(mi);
    g_regex_unref(re_min);
    g_free(s);
    return mins;
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_min);
  g_free(s);
  return -1;
}

static gboolean parse_runtime_spec(const gchar *raw, gboolean negated,
                                   FilterState *filter) {
  if (!raw || !*raw)
    return FALSE;

  GRegex *re_range =
      g_regex_new("^([^-\\.]+)(?:-|\\.\\.)([^-\\.]+)$", 0, 0, NULL);
  GMatchInfo *mi = NULL;
  if (g_regex_match(re_range, raw, 0, &mi)) {
    gchar *s1 = g_match_info_fetch(mi, 1);
    gchar *s2 = g_match_info_fetch(mi, 2);
    gint lo = parse_duration_minutes(s1);
    gint hi = parse_duration_minutes(s2);
    g_free(s1);
    g_free(s2);
    g_match_info_free(mi);
    g_regex_unref(re_range);
    if (lo >= 0 && hi >= 0) {
      if (lo > hi) {
        gint tmp = lo;
        lo = hi;
        hi = tmp;
      }
      if (!negated) {
        filter->runtime_min = lo;
        filter->runtime_min_exclusive = FALSE;
        filter->runtime_max = hi;
        filter->runtime_max_exclusive = FALSE;
      }
      return TRUE;
    }
    return FALSE;
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_range);

  GRegex *re_cmp = g_regex_new("^(>=|<=|>|<)(.+)$", 0, 0, NULL);
  mi = NULL;
  if (g_regex_match(re_cmp, raw, 0, &mi)) {
    gchar *op = g_match_info_fetch(mi, 1);
    gchar *vs = g_match_info_fetch(mi, 2);
    gint mins = parse_duration_minutes(vs);
    g_free(vs);
    g_match_info_free(mi);
    g_regex_unref(re_cmp);
    if (mins < 0) {
      g_free(op);
      return FALSE;
    }
    if (!negated) {
      if (g_strcmp0(op, ">=") == 0) {
        filter->runtime_min = mins;
        filter->runtime_min_exclusive = FALSE;
      } else if (g_strcmp0(op, ">") == 0) {
        filter->runtime_min = mins;
        filter->runtime_min_exclusive = TRUE;
      } else if (g_strcmp0(op, "<=") == 0) {
        filter->runtime_max = mins;
        filter->runtime_max_exclusive = FALSE;
      } else if (g_strcmp0(op, "<") == 0) {
        filter->runtime_max = mins;
        filter->runtime_max_exclusive = TRUE;
      }
    } else {
      if (g_strcmp0(op, ">=") == 0) {
        filter->runtime_max = mins;
        filter->runtime_max_exclusive = TRUE;
      } else if (g_strcmp0(op, ">") == 0) {
        filter->runtime_max = mins;
        filter->runtime_max_exclusive = FALSE;
      } else if (g_strcmp0(op, "<=") == 0) {
        filter->runtime_min = mins;
        filter->runtime_min_exclusive = TRUE;
      } else if (g_strcmp0(op, "<") == 0) {
        filter->runtime_min = mins;
        filter->runtime_min_exclusive = FALSE;
      }
    }
    g_free(op);
    return TRUE;
  }
  if (mi)
    g_match_info_free(mi);
  g_regex_unref(re_cmp);

  gsize len = strlen(raw);
  if (len > 1 && raw[len - 1] == '+') {
    gchar *sub = g_strndup(raw, len - 1);
    gint mins = parse_duration_minutes(sub);
    g_free(sub);
    if (mins >= 0) {
      if (!negated) {
        filter->runtime_min = mins;
        filter->runtime_min_exclusive = FALSE;
      } else {
        filter->runtime_max = mins;
        filter->runtime_max_exclusive = TRUE;
      }
      return TRUE;
    }
  }

  gint mins = parse_duration_minutes(raw);
  if (mins >= 0 && !negated) {
    filter->runtime_min = mins;
    filter->runtime_min_exclusive = FALSE;
    filter->runtime_max = mins;
    filter->runtime_max_exclusive = FALSE;
    return TRUE;
  }
  return FALSE;
}

static const gchar *normalize_genre_alias(const gchar *raw) {
  if (g_ascii_strcasecmp(raw, "sci-fi") == 0 ||
      g_ascii_strcasecmp(raw, "scifi") == 0 ||
      g_ascii_strcasecmp(raw, "sf") == 0) {
    return "Science Fiction";
  }
  if (g_ascii_strcasecmp(raw, "doc") == 0 ||
      g_ascii_strcasecmp(raw, "docs") == 0) {
    return "Documentary";
  }
  return raw;
}

static gboolean apply_media_type_value(const gchar *raw, gboolean negated,
                                       FilterState *filter) {
  if (g_ascii_strcasecmp(raw, "movie") == 0 ||
      g_ascii_strcasecmp(raw, "movies") == 0 ||
      g_ascii_strcasecmp(raw, "film") == 0 ||
      g_ascii_strcasecmp(raw, "films") == 0) {
    filter->media_type_filter = negated ? MEDIA_TV_SEASON : MEDIA_FILM;
    return TRUE;
  }
  if (g_ascii_strcasecmp(raw, "tv") == 0 ||
      g_ascii_strcasecmp(raw, "series") == 0 ||
      g_ascii_strcasecmp(raw, "show") == 0 ||
      g_ascii_strcasecmp(raw, "shows") == 0 ||
      g_ascii_strcasecmp(raw, "season") == 0 ||
      g_ascii_strcasecmp(raw, "seasons") == 0) {
    filter->media_type_filter = negated ? MEDIA_FILM : MEDIA_TV_SEASON;
    return TRUE;
  }
  return FALSE;
}

static gboolean apply_status_value(const gchar *raw, gboolean negated,
                                   FilterState *filter) {
  if (g_ascii_strcasecmp(raw, "unmatched") == 0 ||
      g_ascii_strcasecmp(raw, "matched") == 0 ||
      g_ascii_strcasecmp(raw, "auto") == 0 ||
      g_ascii_strcasecmp(raw, "manual") == 0 ||
      g_ascii_strcasecmp(raw, "ignored") == 0) {
    g_free(filter->status_filter);
    filter->status_filter = g_ascii_strdown(raw, -1);
    filter->negate_status_filter = negated;
    return TRUE;
  }
  return FALSE;
}

static gboolean is_known_search_key(const gchar *key) {
  static const char *const KEYS[] = {
      "actor",  "cast",    "director", "dir",    "plot",    "overview",
      "title",  "genre",   "year",     "y",      "decade",  "rating",
      "rate",   "runtime", "length",   "type",   "media",   "status",
      "is",     "path",    "file",     "imdb",   "tmdb",    NULL};
  for (int i = 0; KEYS[i] != NULL; i++) {
    if (g_ascii_strcasecmp(key, KEYS[i]) == 0)
      return TRUE;
  }
  return FALSE;
}

static void parse_search_text(ReelApp *app, const gchar *text) {
  if (!app)
    return;

  filter_state_reset_search_fields(&app->filter);

  if (!text || !*text)
    return;

  gint argc = 0;
  gchar **argv = NULL;
  if (!g_shell_parse_argv(text, &argc, &argv, NULL) || argc <= 0) {
    app->filter.search_text = g_strdup(text);
    return;
  }

  GString *title = g_string_new("");
  GString *plot = g_string_new("");

  for (gint i = 0; i < argc; i++) {
    const gchar *raw_tok = argv[i];
    if (!raw_tok || !*raw_tok)
      continue;

    gboolean negated = FALSE;
    const gchar *tok = raw_tok;
    if (tok[0] == '-' && tok[1] != '\0') {
      negated = TRUE;
      tok = raw_tok + 1;
    }

    const gchar *colon = strchr(tok, ':');
    gchar *key = NULL;
    const gchar *value = NULL;
    if (colon && colon > tok) {
      gchar *candidate = g_strndup(tok, (gsize)(colon - tok));
      if (is_known_search_key(candidate)) {
        key = g_ascii_strdown(candidate, -1);
        value = colon + 1;
        if (*value == '\0' && (i + 1) < argc) {
          value = argv[++i];
        }
      }
      g_free(candidate);
    }

    gboolean handled = FALSE;
    if (key && value && *value) {
      if (g_strcmp0(key, "actor") == 0 || g_strcmp0(key, "cast") == 0) {
        add_str_token(negated ? &app->filter.exclude_actors : &app->filter.actors,
                      value);
        handled = TRUE;
      } else if (g_strcmp0(key, "director") == 0 ||
                 g_strcmp0(key, "dir") == 0) {
        add_str_token(
            negated ? &app->filter.exclude_directors : &app->filter.directors,
            value);
        handled = TRUE;
      } else if (g_strcmp0(key, "plot") == 0 ||
                 g_strcmp0(key, "overview") == 0) {
        if (negated) {
          add_str_token(&app->filter.exclude_plots, value);
        } else {
          if (plot->len > 0)
            g_string_append_c(plot, ' ');
          g_string_append(plot, value);
        }
        handled = TRUE;
      } else if (g_strcmp0(key, "title") == 0) {
        if (negated) {
          add_str_token(&app->filter.exclude_titles, value);
        } else {
          if (title->len > 0)
            g_string_append_c(title, ' ');
          g_string_append(title, value);
        }
        handled = TRUE;
      } else if (g_strcmp0(key, "genre") == 0) {
        const gchar *g = normalize_genre_alias(value);
        add_str_token(negated ? &app->filter.exclude_genres
                              : &app->filter.include_genres,
                      g);
        handled = TRUE;
      } else if (g_strcmp0(key, "year") == 0 || g_strcmp0(key, "y") == 0 ||
                 g_strcmp0(key, "decade") == 0) {
        gint y_from = 0, y_to = 0;
        gboolean ok = (g_strcmp0(key, "decade") == 0)
                          ? parse_decade_value(value, &y_from, &y_to)
                          : parse_year_spec(value, &y_from, &y_to);
        if (ok) {
          if (negated) {
            app->filter.exclude_year_from = y_from;
            app->filter.exclude_year_to = y_to;
          } else {
            if (y_from > 0) {
              app->filter.year_from = (app->filter.year_from > 0)
                                          ? MAX(app->filter.year_from, y_from)
                                          : y_from;
            }
            if (y_to > 0) {
              app->filter.year_to = (app->filter.year_to > 0)
                                        ? MIN(app->filter.year_to, y_to)
                                        : y_to;
            }
          }
          handled = TRUE;
        }
      } else if (g_strcmp0(key, "rating") == 0 ||
                 g_strcmp0(key, "rate") == 0) {
        handled = parse_rating_spec(value, negated, &app->filter);
      } else if (g_strcmp0(key, "runtime") == 0 ||
                 g_strcmp0(key, "length") == 0) {
        handled = parse_runtime_spec(value, negated, &app->filter);
      } else if (g_strcmp0(key, "type") == 0 || g_strcmp0(key, "media") == 0) {
        handled = apply_media_type_value(value, negated, &app->filter);
      } else if (g_strcmp0(key, "status") == 0) {
        handled = apply_status_value(value, negated, &app->filter);
      } else if (g_strcmp0(key, "is") == 0) {
        handled = apply_status_value(value, negated, &app->filter) ||
                  apply_media_type_value(value, negated, &app->filter);
      } else if (g_strcmp0(key, "path") == 0 || g_strcmp0(key, "file") == 0) {
        add_str_token(negated ? &app->filter.exclude_paths
                              : &app->filter.include_paths,
                      value);
        handled = TRUE;
      } else if (g_strcmp0(key, "imdb") == 0) {
        GRegex *re = g_regex_new("(tt\\d{6,10})", G_REGEX_CASELESS, 0, NULL);
        GMatchInfo *mi = NULL;
        if (g_regex_match(re, value, 0, &mi)) {
          gchar *id = g_match_info_fetch(mi, 1);
          g_free(app->filter.imdb_id_filter);
          app->filter.imdb_id_filter = g_ascii_strdown(id, -1);
          g_free(id);
          handled = TRUE;
        }
        if (mi)
          g_match_info_free(mi);
        g_regex_unref(re);
      } else if (g_strcmp0(key, "tmdb") == 0) {
        gint id = atoi(value);
        if (id > 0) {
          app->filter.tmdb_id_filter = id;
          handled = TRUE;
        }
      }
    }

    g_free(key);

    if (!handled) {
      if (title->len > 0)
        g_string_append_c(title, ' ');
      g_string_append(title, raw_tok);
    }
  }

  if (title->len > 0)
    app->filter.search_text = g_strdup(title->str);
  if (plot->len > 0)
    app->filter.plot_text = g_strdup(plot->str);

  g_string_free(title, TRUE);
  g_string_free(plot, TRUE);
  g_strfreev(argv);
}

static void on_sort_order_clicked(GtkButton *button, gpointer user_data) {
  ReelApp *app = (ReelApp *)user_data;

  app->filter.sort_ascending = !app->filter.sort_ascending;

  /* Update icon */
  GtkWidget *image = gtk_button_get_image(button);
  if (image) {
    gtk_image_set_from_icon_name(GTK_IMAGE(image),
                                 app->filter.sort_ascending
                                     ? "view-sort-ascending-symbolic"
                                     : "view-sort-descending-symbolic",
                                 GTK_ICON_SIZE_BUTTON);
  }

  window_refresh_films(app);
}

static void on_scan_clicked(GtkButton *button, gpointer user_data) {
  (void)button;
  ReelApp *app = (ReelApp *)user_data;
  if (!app)
    return;

  if (app->library_paths == NULL || app->library_paths_count == 0) {
    GtkWidget *dialog =
        gtk_message_dialog_new(GTK_WINDOW(app->window), GTK_DIALOG_MODAL,
                               GTK_MESSAGE_INFO, GTK_BUTTONS_OK,
                               "No library paths configured.\nGo to Settings "
                               "to add your film directories.");
    gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
    return;
  }

  window_scan_library(app);
}

static void on_settings_clicked(GtkButton *button, gpointer user_data) {
  (void)button;
  ReelApp *app = (ReelApp *)user_data;
  window_show_settings(app);
}
