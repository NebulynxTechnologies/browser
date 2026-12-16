#include <gtk/gtk.h>
#include <webkit2/webkit2.h>
#include "adblock.h"
#include "browser_state.h"

#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

struct LinuxTab {
    GtkWidget* container = nullptr;
    WebKitWebView* webView = nullptr;
    GtkWidget* tabLabel = nullptr;
    std::string currentUrl;
};

struct LinuxBrowserApp {
    GtkWidget* window = nullptr;
    GtkWidget* notebook = nullptr;
    GtkWidget* entry = nullptr;
    GtkWidget* backBtn = nullptr;
    GtkWidget* fwdBtn = nullptr;
    GtkWidget* reloadBtn = nullptr;
    WebKitWebContext* webContext = nullptr;
    WebKitUserContentManager* contentMgr = nullptr;
    std::vector<std::unique_ptr<LinuxTab>> tabs;
    bool incognito = false;
    lynxion::AdblockEngine adblock;
    lynxion::BrowserSettings settings;
};

static std::string crashHtml() {
    return "<!doctype html><html><body style='margin:0;height:100vh;display:flex;align-items:center;padding:0 11vw;background:#18181b;color:#fff;font-family:Outfit,sans-serif;'>"
           "<div><h1 style='font-size:30px;font-weight:500;margin-bottom:12px;'>oops! it seems like your tab has crashed.</h1>"
           "<p style='color:#a1a1aa;margin-bottom:24px;'>Error Code: WEBKIT_PROCESS_TERMINATED</p>"
           "<button onclick='location.reload()' style='border:none;border-radius:999px;padding:9px 24px;font-size:15px;font-weight:500;background:#fff;color:#18181b;cursor:pointer;'>Reload</button>"
           "</div></body></html>";
}

static std::string offlineHtml() {
    return "<!doctype html><html><body style='margin:0;height:100vh;display:flex;align-items:center;padding:0 11vw;background:#18181b;color:#fff;font-family:Outfit,sans-serif;'>"
           "<div><h1 style='font-size:30px;font-weight:500;margin-bottom:12px;'>not connected to the internet.</h1>"
           "<p style='color:#a1a1aa;margin-bottom:24px;'>Please reconnect to the internet to browse the world wide web.</p>"
           "<button onclick='location.reload()' style='border:none;border-radius:999px;padding:9px 24px;font-size:15px;font-weight:500;background:#fff;color:#18181b;cursor:pointer;'>Reload</button>"
           "</div></body></html>";
}

static void syncEntry(LinuxBrowserApp* app) {
    int page = gtk_notebook_get_current_page(GTK_NOTEBOOK(app->notebook));
    if (page < 0 || static_cast<size_t>(page) >= app->tabs.size()) return;
    const gchar* uri = webkit_web_view_get_uri(app->tabs[page]->webView);
    gtk_entry_set_text(GTK_ENTRY(app->entry), uri ? uri : "");
}

static void onTitleChanged(WebKitWebView* view, GParamSpec*, LinuxTab* tab) {
    const gchar* title = webkit_web_view_get_title(view);
    if (title && *title && tab->tabLabel) {
        std::string shortTitle = title;
        if (shortTitle.size() > 22) shortTitle = shortTitle.substr(0, 19) + "...";
        gtk_label_set_text(GTK_LABEL(tab->tabLabel), shortTitle.c_str());
    }
}

static void onLoadChanged(WebKitWebView* view, WebKitLoadEvent ev, LinuxBrowserApp* app) {
    if (ev == WEBKIT_LOAD_COMMITTED || ev == WEBKIT_LOAD_FINISHED) syncEntry(app);
}

static gboolean onLoadFailed(WebKitWebView* view, WebKitLoadEvent, gchar*, GError* err, LinuxBrowserApp*) {
    if (err && err->domain == WEBKIT_NETWORK_ERROR) {
        webkit_web_view_load_html(view, offlineHtml().c_str(), "lynxion://offline");
        return TRUE;
    }
    return FALSE;
}

static gboolean onProcessTerminated(WebKitWebView* view, WebKitWebProcessTerminationReason, LinuxBrowserApp*) {
    webkit_web_view_load_html(view, crashHtml().c_str(), "lynxion://crash");
    return TRUE;
}

static void addNewTab(LinuxBrowserApp* app, const std::string& url) {
    auto tab = std::make_unique<LinuxTab>();
    WebKitSettings* ws = webkit_settings_new();
    webkit_settings_set_enable_webgl(ws, TRUE);
    webkit_settings_set_enable_media_stream(ws, TRUE);
    webkit_settings_set_enable_mediasource(ws, TRUE);
    webkit_settings_set_enable_smooth_scrolling(ws, TRUE);
    webkit_settings_set_enable_developer_extras(ws, TRUE);

    GtkWidget* viewWidget = webkit_web_view_new_with_user_content_manager(app->contentMgr);
    tab->webView = WEBKIT_WEB_VIEW(viewWidget);
    webkit_web_view_set_settings(tab->webView, ws);
    g_object_unref(ws);

    tab->tabLabel = gtk_label_new("New Tab");
    g_signal_connect(tab->webView, "notify::title", G_CALLBACK(onTitleChanged), tab.get());
    g_signal_connect(tab->webView, "load-changed", G_CALLBACK(onLoadChanged), app);
    g_signal_connect(tab->webView, "load-failed", G_CALLBACK(onLoadFailed), app);
    g_signal_connect(tab->webView, "web-process-terminated", G_CALLBACK(onProcessTerminated), app);

    int idx = gtk_notebook_append_page(GTK_NOTEBOOK(app->notebook), viewWidget, tab->tabLabel);
    gtk_widget_show_all(viewWidget);
    gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook), idx);

    std::string target = url.empty() ? "https://duckduckgo.com" : url;
    webkit_web_view_load_uri(tab->webView, target.c_str());
    app->tabs.push_back(std::move(tab));
    syncEntry(app);
}

static void onEntryActivate(GtkEntry* entry, LinuxBrowserApp* app) {
    const gchar* raw = gtk_entry_get_text(entry);
    if (!raw || !*raw) return;
    std::string s = raw;
    if (s.find("://") == std::string::npos) {
        if (s.find('.') != std::string::npos) s = "https://" + s;
        else s = "https://duckduckgo.com/?q=" + s;
    }
    int page = gtk_notebook_get_current_page(GTK_NOTEBOOK(app->notebook));
    if (page >= 0 && static_cast<size_t>(page) < app->tabs.size()) {
        webkit_web_view_load_uri(app->tabs[page]->webView, s.c_str());
    }
}

static void onBackClicked(GtkWidget*, LinuxBrowserApp* app) {
    int p = gtk_notebook_get_current_page(GTK_NOTEBOOK(app->notebook));
    if (p >= 0 && static_cast<size_t>(p) < app->tabs.size()) webkit_web_view_go_back(app->tabs[p]->webView);
}
static void onFwdClicked(GtkWidget*, LinuxBrowserApp* app) {
    int p = gtk_notebook_get_current_page(GTK_NOTEBOOK(app->notebook));
    if (p >= 0 && static_cast<size_t>(p) < app->tabs.size()) webkit_web_view_go_forward(app->tabs[p]->webView);
}
static void onReloadClicked(GtkWidget*, LinuxBrowserApp* app) {
    int p = gtk_notebook_get_current_page(GTK_NOTEBOOK(app->notebook));
    if (p >= 0 && static_cast<size_t>(p) < app->tabs.size()) webkit_web_view_reload(app->tabs[p]->webView);
}
static void onNewTabClicked(GtkWidget*, LinuxBrowserApp* app) { addNewTab(app, ""); }

} // namespace

int main(int argc, char** argv) {
    gtk_init(&argc, &argv);

    LinuxBrowserApp app;
    std::string startUrl;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--incognito") == 0) app.incognito = true;
        else if (std::strcmp(argv[i], "--transparent-ui") == 0) app.settings.linuxTransparency = true;
        else if (argv[i][0] != '-') startUrl = argv[i];
    }

    app.adblock.rebuild(app.settings);
    app.webContext = app.incognito
        ? webkit_web_context_new_ephemeral()
        : webkit_web_context_get_default();
    app.contentMgr = webkit_user_content_manager_new();
    std::string script = app.adblock.buildDocumentStartScript(app.settings, "");
    if (!script.empty()) {
        WebKitUserScript* us = webkit_user_script_new(
            script.c_str(), WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
            WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
        webkit_user_content_manager_add_script(app.contentMgr, us);
        webkit_user_script_unref(us);
    }

    app.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    if (app.settings.linuxTransparency) {
        GdkScreen* screen = gtk_widget_get_screen(app.window);
        if (GdkVisual* rgba = gdk_screen_get_rgba_visual(screen)) {
            gtk_widget_set_visual(app.window, rgba);
            gtk_widget_set_app_paintable(app.window, TRUE);
        }
        GtkCssProvider* css = gtk_css_provider_new();
        gtk_css_provider_load_from_data(
            css,
            "window { background-color: rgba(24, 25, 29, 0.72); } "
            "box, notebook header { background-color: rgba(30, 31, 36, 0.58); }",
            -1, nullptr);
        gtk_style_context_add_provider_for_screen(
            screen, GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        g_object_unref(css);
    }
    gtk_window_set_title(GTK_WINDOW(app.window), app.incognito ? "Lynxion (Incognito)" : "Lynxion v0.2.0");
    gtk_window_set_default_size(GTK_WINDOW(app.window), 1280, 820);
    // Use normal Linux icon (assets/icon.png installed as lynxion.png)
    gtk_window_set_icon_name(GTK_WINDOW(app.window), "lynxion");
    gtk_window_set_icon_from_file(GTK_WINDOW(app.window), "assets/icon.png", nullptr);

    GtkWidget* vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(app.window), vbox);

    GtkWidget* toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(toolbar), 6);
    app.backBtn = gtk_button_new_with_label("<");
    app.fwdBtn = gtk_button_new_with_label(">");
    app.reloadBtn = gtk_button_new_with_label("Reload");
    app.entry = gtk_entry_new();
    GtkWidget* plusBtn = gtk_button_new_with_label("+ Tab");

    gtk_box_pack_start(GTK_BOX(toolbar), app.backBtn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(toolbar), app.fwdBtn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(toolbar), app.reloadBtn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(toolbar), app.entry, TRUE, TRUE, 4);
    gtk_box_pack_start(GTK_BOX(toolbar), plusBtn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), toolbar, FALSE, FALSE, 0);

    app.notebook = gtk_notebook_new();
    gtk_notebook_set_scrollable(GTK_NOTEBOOK(app.notebook), TRUE);
    gtk_box_pack_start(GTK_BOX(vbox), app.notebook, TRUE, TRUE, 0);

    g_signal_connect(app.window, "destroy", G_CALLBACK(gtk_main_quit), nullptr);
    g_signal_connect(app.backBtn, "clicked", G_CALLBACK(onBackClicked), &app);
    g_signal_connect(app.fwdBtn, "clicked", G_CALLBACK(onFwdClicked), &app);
    g_signal_connect(app.reloadBtn, "clicked", G_CALLBACK(onReloadClicked), &app);
    g_signal_connect(plusBtn, "clicked", G_CALLBACK(onNewTabClicked), &app);
    g_signal_connect(app.entry, "activate", G_CALLBACK(onEntryActivate), &app);

    addNewTab(&app, startUrl);
    gtk_widget_show_all(app.window);
    gtk_main();
    return 0;
}
