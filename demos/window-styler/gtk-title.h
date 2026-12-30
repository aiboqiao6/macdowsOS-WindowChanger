// Include after <gtk/gtk.h>. Generate gtk-title-css.h with gtk_title_css.py.
// Call on the GTK UI thread, after constructing the window's title controls.
#pragma once
#include <gtk/gtk.h>


#define WC_GTK_KEY "windowchanger-gtk-header-v1"
typedef struct {
    GResource *assets;
    GtkCssProvider *provider;
#if GTK_MAJOR_VERSION == 3
    GdkScreen *display;
#else
    GdkDisplay *display;
#endif
    unsigned users;
} WcGtkTheme;
typedef struct {
    WcGtkTheme *theme;
    char *original, *left, *right;
    gulong focus, direction;
} WcGtkTitle;

static inline GtkWidget *wc_gtk_header(GtkWindow *window) {
    GtkWidget *bar = gtk_window_get_titlebar(window);
#if GTK_MAJOR_VERSION == 4
    // GTK 4 does not return its built-in bar from get_titlebar().
    if (!bar)
        for (GtkWidget *w = gtk_widget_get_first_child(GTK_WIDGET(window)); w; w = gtk_widget_get_next_sibling(w))
            if (GTK_IS_HEADER_BAR(w) && gtk_widget_has_css_class(w, "default-decoration") &&
                w != gtk_window_get_child(window)) return w;
#endif
    return bar && GTK_IS_HEADER_BAR(bar) ? bar : NULL;
}

static inline void wc_gtk_class(GtkWidget *bar, const char *name, gboolean set) {
#if GTK_MAJOR_VERSION == 3
    GtkStyleContext *ctx = gtk_widget_get_style_context(bar);
    if (set) gtk_style_context_add_class(ctx, name);
    else gtk_style_context_remove_class(ctx, name);
#else
    if (set) gtk_widget_add_css_class(bar, name);
    else gtk_widget_remove_css_class(bar, name);
#endif
}

static inline void wc_gtk_focus(GtkWindow *window, GParamSpec *spec, GtkWidget *bar) {
    (void)spec;
    wc_gtk_class(bar, "wc-dim", !gtk_window_is_active(window));
}

static inline void wc_gtk_release(gpointer value) {
    WcGtkTitle *title = (WcGtkTitle *)value;
    WcGtkTheme *state = title->theme;
    g_free(title->left);
    g_free(title->right);
    g_free(title->original);
    g_free(title);
    if (--state->users) return;
    g_object_set_data(G_OBJECT(state->display), WC_GTK_KEY, NULL);
#if GTK_MAJOR_VERSION == 3
    gtk_style_context_remove_provider_for_screen(state->display, GTK_STYLE_PROVIDER(state->provider));
#else
    gtk_style_context_remove_provider_for_display(state->display, GTK_STYLE_PROVIDER(state->provider));
#endif
    g_object_unref(state->display);
    g_object_unref(state->provider);
    g_resources_unregister(state->assets);
    g_resource_unref(state->assets);
    g_free(state);
}

static inline void wc_gtk_place(GtkWidget *bar, GtkTextDirection previous, WcGtkTitle *state) {
    GtkHeaderBar *header = GTK_HEADER_BAR(bar);
    const char *now = gtk_header_bar_get_decoration_layout(header);
    if (previous != GTK_TEXT_DIR_NONE && g_strcmp0(now, state->left) && g_strcmp0(now, state->right)) return;
    gtk_header_bar_set_decoration_layout(header, gtk_widget_get_direction(bar) == GTK_TEXT_DIR_RTL
        ? state->right : state->left);
}

// One provider per display, removed with the last participating header.
static inline WcGtkTheme *wc_gtk_theme(GtkWidget *bar) {
#if GTK_MAJOR_VERSION == 3
    GdkScreen *display = gtk_widget_get_screen(bar);
#else
    GdkDisplay *display = gtk_widget_get_display(bar);
#endif
    WcGtkTheme *state = (WcGtkTheme *)g_object_get_data(G_OBJECT(display), WC_GTK_KEY);
    if (state) {
        ++state->users;
        return state;
    }
    static const guint8 data[] = {
#include "gtk-title-css.h"
    };
    GBytes *bytes = g_bytes_new(data, sizeof(data));
    GResource *assets = g_resource_new_from_data(bytes, NULL);
    g_bytes_unref(bytes);
    if (!assets) return NULL;
    g_resources_register(assets);
#if GTK_MAJOR_VERSION == 3
    // GTK 3 may have been deployed without its optional PNG loader.
    GdkPixbuf *probe = gdk_pixbuf_new_from_resource("/org/macdows/title/v1/light0.png", NULL);
    if (!probe) {
        g_resources_unregister(assets);
        g_resource_unref(assets);
        return NULL;
    }
    g_object_unref(probe);
#endif
    state = g_new0(WcGtkTheme, 1);
    state->assets = assets;
    state->users = 1;
    state->display = display;
    g_object_ref(display);
    state->provider = gtk_css_provider_new();
#if GTK_MAJOR_VERSION == 3
    gtk_css_provider_load_from_resource(state->provider, "/org/macdows/title/v1/gtk3.css");
    gtk_style_context_add_provider_for_screen(state->display, GTK_STYLE_PROVIDER(state->provider),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
#else
    gtk_css_provider_load_from_resource(state->provider, "/org/macdows/title/v1/gtk4.css");
    gtk_style_context_add_provider_for_display(state->display, GTK_STYLE_PROVIDER(state->provider),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
#endif
    g_object_set_data(G_OBJECT(display), WC_GTK_KEY, state);
    return state;
}

static inline gboolean wc_gtk_attach(GtkWindow *window) {
    GtkWidget *bar = wc_gtk_header(window);
    if (!bar) return FALSE;
    if (g_object_get_data(G_OBJECT(bar), WC_GTK_KEY)) return TRUE;
    GtkHeaderBar *header = GTK_HEADER_BAR(bar);
#if GTK_MAJOR_VERSION == 3
    if (!gtk_header_bar_get_show_close_button(header)) return FALSE;
#else
    if (!gtk_header_bar_get_show_title_buttons(header)) return FALSE;
#endif
    // Retain only existing actions. GTK itself controls availability, icon
    // replacement on maximize, close vetoes and transient window policy.
    const char *prior = gtk_header_bar_get_decoration_layout(header);
    char *layout = g_strdup(prior);
    if (!layout) g_object_get(gtk_widget_get_settings(bar), "gtk-decoration-layout", &layout, NULL);
    if (!layout) return FALSE;
    char **parts = g_strsplit_set(layout, ":,", -1);
    g_free(layout);
    const char *order[] = {"close", "minimize", "maximize", "menu", "icon"};
    for (char **p = parts; *p; ++p) {
        if (!**p) continue;
        guint i = 0;
        while (i < G_N_ELEMENTS(order) && g_strcmp0(*p, order[i])) ++i;
        if (i == G_N_ELEMENTS(order)) {
            g_strfreev(parts);
            return FALSE;
        }
    }
    GString *row = g_string_new(NULL);
    GString *reverse = g_string_new(NULL);
    for (guint i = 0; i < G_N_ELEMENTS(order); ++i) {
        if (i == 3 && !row->len) break;
        if (g_strv_contains((const gchar *const *)parts, order[i])) {
            if (row->len) {
                g_string_append_c(row, ',');
                g_string_prepend_c(reverse, ',');
            }
            g_string_prepend(reverse, order[i]);
            g_string_append(row, order[i]);
        }
    }
    g_strfreev(parts);
    if (!row->len) {
        g_string_free(row, TRUE);
        g_string_free(reverse, TRUE);
        return FALSE;
    }
    g_string_prepend_c(reverse, ':');
    g_string_append_c(row, ':');
    WcGtkTheme *theme = wc_gtk_theme(bar);
    if (!theme) {
        g_string_free(row, TRUE);
        g_string_free(reverse, TRUE);
        return FALSE;
    }
    WcGtkTitle *state = g_new0(WcGtkTitle, 1);
    state->theme = theme;
    state->left = g_string_free(row, FALSE);
    state->right = g_string_free(reverse, FALSE);
    state->original = g_strdup(prior);
    g_object_set_data_full(G_OBJECT(bar), WC_GTK_KEY, state, wc_gtk_release);
    state->focus = g_signal_connect_object(window, "notify::is-active", G_CALLBACK(wc_gtk_focus), bar, (GConnectFlags)0);
    wc_gtk_focus(window, NULL, bar);
    wc_gtk_class(bar, "wc-lights", TRUE);
    state->direction = g_signal_connect(bar, "direction-changed", G_CALLBACK(wc_gtk_place), state);
    wc_gtk_place(bar, GTK_TEXT_DIR_NONE, state);
    return TRUE;
}

static inline void wc_gtk_detach(GtkWindow *window) {
    GtkWidget *bar = wc_gtk_header(window);
    if (!bar) return;
    WcGtkTitle *state = (WcGtkTitle *)g_object_get_data(G_OBJECT(bar), WC_GTK_KEY);
    if (!state) return;
    g_signal_handler_disconnect(window, state->focus);
    g_signal_handler_disconnect(bar, state->direction);
    wc_gtk_class(bar, "wc-lights", FALSE);
    wc_gtk_class(bar, "wc-dim", FALSE);
    const char *now = gtk_header_bar_get_decoration_layout(GTK_HEADER_BAR(bar));
    if (!g_strcmp0(now, state->left) || !g_strcmp0(now, state->right))
        gtk_header_bar_set_decoration_layout(GTK_HEADER_BAR(bar), state->original);
    g_object_set_data(G_OBJECT(bar), WC_GTK_KEY, NULL);
}
