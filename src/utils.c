/*
 * ReelGTK - Utility Functions
 */

#include "utils.h"
#include <ctype.h>
#include <string.h>

/* TurboJPEG header location varies by distro. */
#if __has_include(<turbojpeg.h>)
#  include <turbojpeg.h>
#  define REELVAULT_HAVE_TURBOJPEG 1
#elif __has_include(<turbojpeg/turbojpeg.h>)
#  include <turbojpeg/turbojpeg.h>
#  define REELVAULT_HAVE_TURBOJPEG 1
#else
#  define REELVAULT_HAVE_TURBOJPEG 0
#endif

/* Technical release/codec/source tags that unambiguously mark the end of a
 * title (matched strictly at word boundaries). */
static const char *const HARD_STRIP_TAGS[] = {
    "2160p",   "1080p",   "1080i",   "720p",     "576p",     "480p",
    "4k",      "uhd",     "hdr",     "hdr10",    "hdr10plus","dovi",
    "10bit",   "8bit",    "bluray",  "blu-ray",  "bdrip",    "brrip",
    "dvdrip",  "dvdscr",  "hdtv",    "pdtv",     "webrip",   "web-dl",
    "webdl",   "x264",    "x265",    "h264",     "h265",     "hevc",
    "avc",     "xvid",    "divx",    "av1",      "aac",      "ac3",
    "eac3",    "ddp",     "ddp5",    "dd5",      "dts",      "dtshd",
    "dts-hd",  "truehd",  "atmos",   "remux",    "yify",     "yts",
    "rarbg",   "ettv",    "eztv",    "amzn",     "dsnp",     "hmax",
    "atvp",    "tigole",  "qxr",     "sparks",   "geckos",   "cmrg",
    NULL};

/* Edition/release words that could appear in real titles ("A Proper Gentleman",
 * "Climax"); only stripped in parentheses or as trailing tags. */
static const char *const TRAILING_EDITION_TAGS[] = {
    "director's cut", "directors cut", "extended edition", "extended cut",
    "theatrical cut", "theatrical edition", "special edition",
    "ultimate edition", "final cut", "unrated", "extended", "remastered",
    "criterion", "open matte", "dual audio", "proper", "repack", "rerip",
    "imax", "internal", "limited", NULL};

static gchar *regex_remove_all(const gchar *pattern, GRegexCompileFlags flags,
                               gchar *str) {
  if (!str)
    return NULL;
  GRegex *re = g_regex_new(pattern, flags, 0, NULL);
  if (!re)
    return str;
  gchar *out = g_regex_replace_literal(re, str, -1, 0, "", 0, NULL);
  g_regex_unref(re);
  g_free(str);
  return out;
}

static gchar *regex_replace_all(const gchar *pattern, GRegexCompileFlags flags,
                                gchar *str, const gchar *repl) {
  if (!str)
    return NULL;
  GRegex *re = g_regex_new(pattern, flags, 0, NULL);
  if (!re)
    return str;
  gchar *out = g_regex_replace_literal(re, str, -1, 0, repl, 0, NULL);
  g_regex_unref(re);
  g_free(str);
  return out;
}

gchar *utils_normalize_title(const gchar *raw) {
  if (!raw)
    return NULL;

  gchar *result = g_strdup(raw);

  /* Strip embedded IDs and bracketed release junk like {imdb-tt...}, [YTS.MX] */
  result = regex_remove_all("\\{[^\\}]*\\}", 0, result);
  result = regex_remove_all("\\[[^\\]]*\\]", 0, result);

  /* Strip parenthesized edition/tech tags */
  result = regex_remove_all(
      "\\(\\s*(?:extended(?:\\s+(?:cut|edition))?|unrated|"
      "director'?s\\s+cut|theatrical(?:\\s+(?:cut|edition))?|"
      "remastered|criterion|imax|special\\s+edition|final\\s+cut|"
      "1080p|720p|2160p|4k|uhd|hdr10?|bluray|web-?dl|webrip|"
      "dubbed|subbed|dual\\s+audio)\\s*\\)",
      G_REGEX_CASELESS, result);

  /* Replace dots and underscores with spaces */
  for (gchar *p = result; *p; p++) {
    if (*p == '.' || *p == '_') {
      *p = ' ';
    }
  }

  /* Build word-boundary regex for hard technical tags */
  GString *hard_pat = g_string_new("(?<![\\p{L}\\p{N}])(?:");
  for (int i = 0; HARD_STRIP_TAGS[i] != NULL; i++) {
    if (i > 0)
      g_string_append_c(hard_pat, '|');
    gchar *esc = g_regex_escape_string(HARD_STRIP_TAGS[i], -1);
    g_string_append(hard_pat, esc);
    g_free(esc);
  }
  g_string_append(hard_pat, ")(?![\\p{L}\\p{N}])");

  GRegex *re_hard = g_regex_new(hard_pat->str, G_REGEX_CASELESS, 0, NULL);
  g_string_free(hard_pat, TRUE);
  if (re_hard) {
    GMatchInfo *mi = NULL;
    if (g_regex_match(re_hard, result, 0, &mi)) {
      gint start_pos = 0, end_pos = 0;
      g_match_info_fetch_pos(mi, 0, &start_pos, &end_pos);
      if (start_pos > 0) {
        result[start_pos] = '\0';
      }
    }
    if (mi)
      g_match_info_free(mi);
    g_regex_unref(re_hard);
  }

  /* Strip trailing edition tags */
  GString *ed_pat = g_string_new("(?:\\s+-\\s*|\\s+)(?:");
  for (int i = 0; TRAILING_EDITION_TAGS[i] != NULL; i++) {
    if (i > 0)
      g_string_append_c(ed_pat, '|');
    gchar *esc = g_regex_escape_string(TRAILING_EDITION_TAGS[i], -1);
    g_string_append(ed_pat, esc);
    g_free(esc);
  }
  g_string_append(ed_pat, ")\\s*$");

  GRegex *re_ed = g_regex_new(ed_pat->str, G_REGEX_CASELESS, 0, NULL);
  g_string_free(ed_pat, TRUE);
  if (re_ed) {
    while (TRUE) {
      GMatchInfo *mi = NULL;
      gboolean matched = g_regex_match(re_ed, result, 0, &mi);
      gint start_pos = 0, end_pos = 0;
      if (matched)
        g_match_info_fetch_pos(mi, 0, &start_pos, &end_pos);
      if (mi)
        g_match_info_free(mi);
      if (!matched || start_pos <= 0)
        break;
      result[start_pos] = '\0';
    }
    g_regex_unref(re_ed);
  }

  /* Strip trailing CD/Disc markers */
  GRegex *re_disc = g_regex_new("(?:\\s*-\\s*|\\s+)(?:cd|disc|disk)\\s*\\d+\\s*$",
                                G_REGEX_CASELESS, 0, NULL);
  if (re_disc) {
    GMatchInfo *mi = NULL;
    if (g_regex_match(re_disc, result, 0, &mi)) {
      gint start_pos = 0, end_pos = 0;
      g_match_info_fetch_pos(mi, 0, &start_pos, &end_pos);
      if (start_pos > 0) {
        result[start_pos] = '\0';
      }
    }
    if (mi)
      g_match_info_free(mi);
    g_regex_unref(re_disc);
  }

  result = regex_replace_all("\\s{2,}", 0, result, " ");
  g_strstrip(result);

  gsize len = strlen(result);
  while (len > 0 && (result[len - 1] == '-' || result[len - 1] == ' ' ||
                     result[len - 1] == '(' || result[len - 1] == '[')) {
    result[--len] = '\0';
  }
  g_strstrip(result);

  /* Capitalize first letter of each word */
  gboolean cap_next = TRUE;
  for (gchar *p = result; *p; p++) {
    if (cap_next && *p >= 'a' && *p <= 'z') {
      *p = *p - 'a' + 'A';
    }
    cap_next = (*p == ' ');
  }

  return result;
}

gchar *utils_clean_tmdb_query(const gchar *query) {
  if (!query || !*query)
    return NULL;

  const gchar *input = query;
  gchar *basename = NULL;
  if (strchr(query, '/') != NULL) {
    basename = g_path_get_basename(query);
    input = basename;
  }

  gchar *no_ext = g_strdup(input);
  gchar *dot = strrchr(no_ext, '.');
  if (dot) {
    const char *ext = dot + 1;
    if (g_ascii_strcasecmp(ext, "mkv") == 0 ||
        g_ascii_strcasecmp(ext, "mp4") == 0 ||
        g_ascii_strcasecmp(ext, "avi") == 0 ||
        g_ascii_strcasecmp(ext, "mov") == 0 ||
        g_ascii_strcasecmp(ext, "m4v") == 0 ||
        g_ascii_strcasecmp(ext, "wmv") == 0 ||
        g_ascii_strcasecmp(ext, "flv") == 0 ||
        g_ascii_strcasecmp(ext, "webm") == 0) {
      *dot = '\0';
    }
  }

  gchar *normalized = utils_normalize_title(no_ext);
  g_free(no_ext);
  g_free(basename);
  if (!normalized)
    return NULL;

  /* Strip season/episode ranges & markers (S01-S12, S01E01, Season 1-12,
   * Complete Series) and TV year ranges (1988-2020) */
  normalized = regex_remove_all(
      "\\bS\\s*\\d{1,2}\\s*(?:-|to)\\s*S?\\s*\\d{1,2}\\b", G_REGEX_CASELESS,
      normalized);
  normalized = regex_remove_all(
      "\\bS\\s*\\d{1,2}\\s*E\\s*\\d{1,2}(?:\\s*-\\s*E?\\d{1,2})?\\b",
      G_REGEX_CASELESS, normalized);
  normalized = regex_remove_all("\\bS\\s*\\d{1,2}\\b", G_REGEX_CASELESS,
                                normalized);
  normalized = regex_remove_all(
      "\\b(?:Seasons?|Series)\\s*\\d+(?:\\s*(?:-|to)\\s*\\d+)?\\b",
      G_REGEX_CASELESS, normalized);
  normalized = regex_remove_all(
      "\\bComplete(?:\\s+(?:Series|Collection|Box\\s*Set))?\\b",
      G_REGEX_CASELESS, normalized);
  normalized = regex_remove_all(
      "[\\(\\[]?\\b(?:18[89]\\d|19\\d\\d|20\\d\\d)\\s*-\\s*"
      "(?:(?:18[89]\\d|19\\d\\d|20\\d\\d)|present|ongoing)?\\b[\\)\\]]?",
      G_REGEX_CASELESS, normalized);
  normalized = regex_replace_all("\\s+-\\s+", 0, normalized, " ");
  normalized = regex_replace_all("\\s{2,}", 0, normalized, " ");
  g_strstrip(normalized);
  normalized = regex_remove_all("(?:\\s*-\\s*)+$", 0, normalized);
  g_strstrip(normalized);

  return normalized;
}

gchar *utils_normalize_for_compare(const gchar *text) {
  if (!text || !*text)
    return g_strdup("");

  gchar *nfd = g_utf8_normalize(text, -1, G_NORMALIZE_NFD);
  if (!nfd)
    return g_strdup("");

  GString *out = g_string_new("");
  gboolean last_space = TRUE;

  for (const gchar *p = nfd; *p; p = g_utf8_next_char(p)) {
    gunichar ch = g_utf8_get_char(p);
    if (g_unichar_ismark(ch))
      continue;
    if (ch == '\'' || ch == 0x2019)
      continue;
    if (ch == '&') {
      if (!last_space)
        g_string_append_c(out, ' ');
      g_string_append(out, "and ");
      last_space = TRUE;
      continue;
    }
    gunichar low = g_unichar_tolower(ch);
    if (g_unichar_isalnum(low)) {
      g_string_append_unichar(out, low);
      last_space = FALSE;
    } else if (!last_space) {
      g_string_append_c(out, ' ');
      last_space = TRUE;
    }
  }
  g_free(nfd);

  gchar *res = g_string_free(out, FALSE);
  g_strstrip(res);
  return res;
}

static gint levenshtein_distance(const gchar *a, const gchar *b) {
  glong n = g_utf8_strlen(a, -1);
  glong m = g_utf8_strlen(b, -1);
  if (n == 0)
    return (gint)m;
  if (m == 0)
    return (gint)n;

  gunichar *ua = g_utf8_to_ucs4_fast(a, -1, NULL);
  gunichar *ub = g_utf8_to_ucs4_fast(b, -1, NULL);
  gint *prev = g_new(gint, m + 1);
  gint *curr = g_new(gint, m + 1);

  for (glong j = 0; j <= m; j++)
    prev[j] = (gint)j;

  for (glong i = 1; i <= n; i++) {
    curr[0] = (gint)i;
    for (glong j = 1; j <= m; j++) {
      gint cost = (ua[i - 1] == ub[j - 1]) ? 0 : 1;
      gint del = prev[j] + 1;
      gint ins = curr[j - 1] + 1;
      gint sub = prev[j - 1] + cost;
      gint best = del < ins ? del : ins;
      curr[j] = best < sub ? best : sub;
    }
    gint *tmp = prev;
    prev = curr;
    curr = tmp;
  }

  gint dist = prev[m];
  g_free(prev);
  g_free(curr);
  g_free(ua);
  g_free(ub);
  return dist;
}

static gdouble raw_string_similarity(const gchar *na, const gchar *nb) {
  if (!na || !*na || !nb || !*nb)
    return 0.0;
  if (g_strcmp0(na, nb) == 0)
    return 1.0;

  glong la = g_utf8_strlen(na, -1);
  glong lb = g_utf8_strlen(nb, -1);
  glong max_len = (la > lb) ? la : lb;
  gdouble edit_sim = 1.0 - ((gdouble)levenshtein_distance(na, nb) / max_len);

  gchar **ta = g_strsplit(na, " ", -1);
  gchar **tb = g_strsplit(nb, " ", -1);
  GHashTable *set_a =
      g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
  GHashTable *set_b =
      g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);

  for (gchar **p = ta; p && *p; p++) {
    if (**p)
      g_hash_table_add(set_a, g_strdup(*p));
  }
  for (gchar **p = tb; p && *p; p++) {
    if (**p)
      g_hash_table_add(set_b, g_strdup(*p));
  }

  guint inter = 0;
  GHashTableIter iter;
  gpointer key;
  g_hash_table_iter_init(&iter, set_a);
  while (g_hash_table_iter_next(&iter, &key, NULL)) {
    if (g_hash_table_contains(set_b, key))
      inter++;
  }
  guint uni = g_hash_table_size(set_a) + g_hash_table_size(set_b) - inter;
  gdouble jaccard = (uni > 0) ? ((gdouble)inter / (gdouble)uni) : 0.0;

  g_hash_table_destroy(set_a);
  g_hash_table_destroy(set_b);
  g_strfreev(ta);
  g_strfreev(tb);

  return 0.65 * edit_sim + 0.35 * jaccard;
}

static const gchar *strip_leading_article(const gchar *s) {
  if (g_str_has_prefix(s, "the ") && strlen(s) > 4)
    return s + 4;
  if (g_str_has_prefix(s, "a ") && strlen(s) > 2)
    return s + 2;
  if (g_str_has_prefix(s, "an ") && strlen(s) > 3)
    return s + 3;
  return s;
}

gdouble utils_title_similarity(const gchar *a, const gchar *b) {
  gchar *na = utils_normalize_for_compare(a);
  gchar *nb = utils_normalize_for_compare(b);
  if (!na || !*na || !nb || !*nb) {
    g_free(na);
    g_free(nb);
    return 0.0;
  }

  gdouble best = raw_string_similarity(na, nb);
  const gchar *sa = strip_leading_article(na);
  const gchar *sb = strip_leading_article(nb);
  if (sa != na || sb != nb) {
    gdouble alt = raw_string_similarity(sa, sb) * 0.98;
    if (alt > best)
      best = alt;
  }

  g_free(na);
  g_free(nb);
  return best;
}

gchar *utils_format_runtime(gint minutes) {
  if (minutes <= 0)
    return g_strdup("Unknown");

  gint hours = minutes / 60;
  gint mins = minutes % 60;

  if (hours > 0) {
    return g_strdup_printf("%dh %dm", hours, mins);
  } else {
    return g_strdup_printf("%dm", mins);
  }
}

static GdkPixbuf *pixbuf_scale_fit(GdkPixbuf *pixbuf, gint width, gint height,
                                   gboolean preserve_aspect) {
  if (!pixbuf || width <= 0 || height <= 0)
    return NULL;

  gint ow = gdk_pixbuf_get_width(pixbuf);
  gint oh = gdk_pixbuf_get_height(pixbuf);
  if (ow <= 0 || oh <= 0)
    return NULL;

  gint tw = width;
  gint th = height;
  if (preserve_aspect) {
    gdouble sx = (gdouble)width / (gdouble)ow;
    gdouble sy = (gdouble)height / (gdouble)oh;
    gdouble s = (sx < sy) ? sx : sy;
    if (s <= 0.0)
      return NULL;
    tw = (gint)(ow * s + 0.5);
    th = (gint)(oh * s + 0.5);
    if (tw < 1)
      tw = 1;
    if (th < 1)
      th = 1;
  }

  if (tw == ow && th == oh)
    return g_object_ref(pixbuf);

  return gdk_pixbuf_scale_simple(pixbuf, tw, th, GDK_INTERP_BILINEAR);
}

static void utils_pixbuf_free_pixels(guchar *pixels, gpointer user_data) {
  (void)user_data;
  g_free(pixels);
}

static gboolean utils_path_is_jpeg(const gchar *path) {
  if (!path)
    return FALSE;
  return g_str_has_suffix(path, ".jpg") || g_str_has_suffix(path, ".JPG") ||
         g_str_has_suffix(path, ".jpeg") || g_str_has_suffix(path, ".JPEG");
}

static GdkPixbuf *utils_pixbuf_new_from_jpeg_turbo(const gchar *path,
                                                   GError **error) {
#if !REELVAULT_HAVE_TURBOJPEG
  (void)path;
  (void)error;
  return NULL;
#else
  if (!path)
    return NULL;

  guchar *jpeg_buf = NULL;
  gsize jpeg_len = 0;
  if (!g_file_get_contents(path, (gchar **)&jpeg_buf, &jpeg_len, error)) {
    return NULL;
  }

  tjhandle handle = tjInitDecompress();
  if (!handle) {
    g_free(jpeg_buf);
    g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_FAILED,
                "turbojpeg init failed");
    return NULL;
  }

  int width = 0, height = 0, subsamp = 0, cs = 0;
  if (tjDecompressHeader3(handle, jpeg_buf, (unsigned long)jpeg_len, &width,
                          &height, &subsamp, &cs) != 0) {
    const char *msg = tjGetErrorStr2(handle);
    tjDestroy(handle);
    g_free(jpeg_buf);
    g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_FAILED,
                "turbojpeg header failed: %s", msg ? msg : "unknown");
    return NULL;
  }

  if (width <= 0 || height <= 0) {
    tjDestroy(handle);
    g_free(jpeg_buf);
    g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_FAILED,
                "turbojpeg invalid dimensions");
    return NULL;
  }

  gsize stride = (gsize)width * 3;
  gsize buf_sz = (gsize)height * stride;
  guchar *rgb = g_malloc(buf_sz);

  if (tjDecompress2(handle, jpeg_buf, (unsigned long)jpeg_len, rgb, width,
                    (int)stride, height, TJPF_RGB, TJFLAG_ACCURATEDCT) != 0) {
    const char *msg = tjGetErrorStr2(handle);
    tjDestroy(handle);
    g_free(jpeg_buf);
    g_free(rgb);
    g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_FAILED,
                "turbojpeg decompress failed: %s", msg ? msg : "unknown");
    return NULL;
  }

  tjDestroy(handle);
  g_free(jpeg_buf);

  return gdk_pixbuf_new_from_data(rgb, GDK_COLORSPACE_RGB, FALSE, 8, width,
                                 height, (int)stride, utils_pixbuf_free_pixels,
                                 NULL);
#endif
}

GdkPixbuf *utils_pixbuf_new_from_file_at_scale_safe(const gchar *path, gint width,
                                                    gint height,
                                                    gboolean preserve_aspect,
                                                    GError **error) {
  if (!path)
    return NULL;

  /* Work around rare JPEG decode issues by using libjpeg-turbo when possible. */
  GdkPixbuf *full = NULL;
  if (utils_path_is_jpeg(path)) {
    GError *tj_err = NULL;
    full = utils_pixbuf_new_from_jpeg_turbo(path, &tj_err);
    if (!full && tj_err) {
      g_error_free(tj_err);
    }
  }

  if (!full) {
    full = gdk_pixbuf_new_from_file(path, error);
  }
  if (!full)
    return NULL;

  if (width <= 0 || height <= 0)
    return full;

  GdkPixbuf *scaled = pixbuf_scale_fit(full, width, height, preserve_aspect);
  g_object_unref(full);
  return scaled;
}
