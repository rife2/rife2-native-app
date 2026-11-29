/*
 * Copyright 2026 Geert Bevin (gbevin[remove] at uwyn dot com)
 * Licensed under the Apache License, Version 2.0 (the "License")
 */

/* A Linux app of a RIFE2 site: a GTK 4 window with a WebKitGTK web view
   whose requests of the site's scheme are answered by the site in the native
   library beside it, in this process, without a server. The file beside the
   program with its name and .ini says which app it is:

     [app]
     id=com.example.myapp
     name=My App
     version=1.0
     build=1

     [properties]
     name=value

   The properties are told to the site after what the app tells it itself,
   so they can replace those. app-linux of bld-native-app writes the file. */
#include <errno.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>
#include <gtk/gtk.h>
#include <gio/gunixinputstream.h>
#include <webkit/webkit.h>
#include "graal_isolate.h"

int rife2_abi(graal_isolatethread_t* thread);
void rife2_property(graal_isolatethread_t* thread, const char* name, const char* value);
void rife2_handle(graal_isolatethread_t* thread, long long id, const char* url, const char* method, const char* headers,
                  const char* body, int length, void* context,
                  void (*committed)(void* context, int status, const char* headers),
                  void (*content)(void* context, const char* bytes, int length),
                  void (*ended)(void* context, int how, const char* failure));
void rife2_cancel(graal_isolatethread_t* thread, long long id);

// what rife.nativeapp.EntryPoints has these functions as, and the version of rife2NativeApp that this speaks
#define ABI 1
#define PROTOCOL 1

static graal_isolate_t* isolate;
static gchar* scheme;
static gchar* host;
static gchar* origin;
static GThreadPool* requests;
static GThreadPool* cancels;
// what the site numbers requests from, which a cancel of request 0 couldn't be queued with
static gint next_id = 1;
// with RIFE2_NATIVE_APP_LOG set, each request is printed with what the site answered
static gboolean logging;

/* A request goes to the site on a thread of the pool, and the site's answer
   comes back through a pipe, which the web view reads as it's written: the
   status and headers on the main thread once the site committed them. */
typedef struct {
    gint references;
    long long id;
    WebKitURISchemeRequest* request;
    gchar* url;
    gchar* method;
    gchar* headers;
    GBytes* body;
    // what a relative address that the site sends a request to is relative to
    gchar* base;
    int redirects;
    // what the web view shows as a page, rather than what a page loads or asks for
    gboolean page;
    int pipe[2];
    gboolean committed;
    gboolean gone;
    // answered by this program rather than by the site, or asked of the site again elsewhere
    gboolean forward;
    gchar* followed;
    // a page that the site sent out of it, which goes there through the system
    gboolean leaving;
    int status;
    gchar* told;
    gchar* failure;
} Answer;

static gboolean own(const char* uri) {
    gsize length = strlen(origin);
    return uri && strlen(uri) >= length && g_ascii_strncasecmp(uri, origin, length) == 0 && (uri[length] == '\0' || uri[length] == '/');
}

// The address of the page that forwards the web view out of the site, as
// WebKit wrote it, only touched on the main thread. Where it goes is told
// apart by where it's from, since WebKit writes that address its own way.
static gchar* leaving_from;

// WebKit's objects behind a request are only let go of on the main thread
static gboolean destroy(gpointer data) {
    Answer* answer = data;
    if (answer->request) {
        g_object_unref(answer->request);
    }
    if (answer->pipe[0] >= 0) {
        close(answer->pipe[0]);
    }
    g_free(answer->url);
    g_free(answer->method);
    g_free(answer->headers);
    if (answer->body) {
        g_bytes_unref(answer->body);
    }
    g_free(answer->base);
    g_free(answer->followed);
    g_free(answer->told);
    g_free(answer->failure);
    g_free(answer);
    return G_SOURCE_REMOVE;
}

static void release(Answer* answer) {
    if (g_atomic_int_dec_and_test(&answer->references)) {
        g_main_context_invoke(NULL, destroy, answer);
    }
}

static void respond(Answer* answer) {
    WebKitURISchemeRequest* request = answer->request;
    if (!answer->committed) {
        GError* error = g_error_new(G_IO_ERROR, G_IO_ERROR_FAILED, "%s", answer->failure ? answer->failure : "The site didn't answer");
        webkit_uri_scheme_request_finish_error(request, error);
        g_error_free(error);
        return;
    }
    GInputStream* stream = g_unix_input_stream_new(answer->pipe[0], TRUE);
    answer->pipe[0] = -1;
    WebKitURISchemeResponse* response = webkit_uri_scheme_response_new(stream, -1);
    webkit_uri_scheme_response_set_status(response, answer->status, NULL);
    SoupMessageHeaders* headers = soup_message_headers_new(SOUP_MESSAGE_HEADERS_RESPONSE);
    gchar** lines = g_strsplit(answer->told ? answer->told : "", "\n", -1);
    for (gchar** line = lines; *line; line++) {
        gchar* colon = strchr(*line, ':');
        if (!colon || colon == *line) {
            continue;
        }
        gchar* name = g_strstrip(g_strndup(*line, colon - *line));
        gchar* value = g_strstrip(g_strdup(colon + 1));
        // whole, since WebKit takes the charset from it too
        if (g_ascii_strcasecmp(name, "Content-Type") == 0 && *value) {
            webkit_uri_scheme_response_set_content_type(response, value);
        }
        soup_message_headers_append(headers, name, value);
        g_free(name);
        g_free(value);
    }
    g_strfreev(lines);
    webkit_uri_scheme_response_set_http_headers(response, headers);
    if (answer->leaving) {
        g_free(leaving_from);
        leaving_from = g_strdup(webkit_uri_scheme_request_get_uri(request));
    }
    webkit_uri_scheme_request_finish_with_response(request, response);
    g_object_unref(response);
    g_object_unref(stream);
}

static gboolean answered(gpointer data) {
    Answer* answer = data;
    respond(answer);
    release(answer);
    return G_SOURCE_REMOVE;
}

static void write_all(Answer* answer, const char* bytes, int length) {
    while (length > 0 && !answer->gone) {
        ssize_t written = write(answer->pipe[1], bytes, length);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            // the web view stopped reading, so the site stops writing, from another thread than this one that it called
            answer->gone = TRUE;
            g_thread_pool_push(cancels, GSIZE_TO_POINTER((gsize) answer->id), NULL);
            return;
        }
        bytes += written;
        length -= written;
    }
}

static void commit(Answer* answer, int status, const char* headers) {
    answer->status = status;
    answer->told = g_strdup(headers);
    answer->committed = TRUE;
    g_atomic_int_inc(&answer->references);
    g_main_context_invoke(NULL, answered, answer);
}

// what an address of a redirect is, as a browser reads it: without tabs and line breaks, and without spaces and control characters around it
static gchar* location_of(Answer* answer, const char* headers, gboolean* said_one) {
    gchar* location = NULL;
    *said_one = FALSE;
    gchar** lines = g_strsplit(headers ? headers : "", "\n", -1);
    for (gchar** line = lines; *line && !location; line++) {
        if (g_ascii_strncasecmp(*line, "Location:", 9) == 0) {
            *said_one = TRUE;
            GString* cleaned = g_string_new("");
            for (const char* c = *line + 9; *c; c++) {
                if (*c != '\t' && *c != '\r' && *c != '\n') {
                    g_string_append_c(cleaned, *c);
                }
            }
            gchar* trimmed = g_strdup(cleaned->str);
            g_string_free(cleaned, TRUE);
            const char* from = trimmed;
            while (*from && (unsigned char) *from <= 0x20) from++;
            gsize length = strlen(from);
            while (length > 0 && (unsigned char) from[length - 1] <= 0x20) length--;
            gchar* said = g_strndup(from, length);
            location = g_uri_resolve_relative(answer->base, said, G_URI_FLAGS_NONE, NULL);
            g_free(said);
            g_free(trimmed);
        }
    }
    g_strfreev(lines);
    return location;
}

// a string as a script reads it, also inside the script element of a page
static void quoted(GString* out, const char* text) {
    g_string_append_c(out, '"');
    for (const unsigned char* c = (const unsigned char*) text; *c; c++) {
        if (*c == '"' || *c == '\\') {
            g_string_append_printf(out, "\\%c", *c);
        } else if (*c < 0x20 || *c == '<' || *c == '>' || *c == '&') {
            g_string_append_printf(out, "\\u%04x", *c);
        } else if (c[0] == 0xe2 && c[1] == 0x80 && (c[2] == 0xa8 || c[2] == 0xa9)) {
            g_string_append_printf(out, "\\u%04x", c[2] == 0xa8 ? 0x2028 : 0x2029);
            c += 2;
        } else {
            g_string_append_c(out, *c);
        }
    }
    g_string_append_c(out, '"');
}

static gboolean same_document(const char* location, const char* page) {
    const char* fragment = strchr(location, '#');
    if (!fragment) {
        return FALSE;
    }
    const char* other = strchr(page, '#');
    gsize length = other ? (gsize) (other - page) : strlen(page);
    return (gsize) (fragment - location) == length && strncmp(location, page, length) == 0;
}

static void committed(void* context, int status, const char* headers) {
    Answer* answer = context;
    if (logging) {
        g_printerr("%s %s: %d\n", answer->method, answer->url, status);
    }
    // A web view can't be answered with a redirect. A page is sent on by a
    // page of one line, so that its address is the one of what it shows:
    // followed here, the address would stay and the relative links of the
    // page would be wrong. Anything else, a file or what a script asks for,
    // is followed here.
    gboolean said_one = FALSE;
    gchar* location = status >= 300 && status <= 399 ? location_of(answer, headers, &said_one) : NULL;
    if (said_one && !location) {
        // a location that isn't an address
        answer->forward = TRUE;
        commit(answer, 502, "");
        return;
    }
    if (location) {
        gchar* scheme_of = g_uri_parse_scheme(location);
        gboolean web = scheme_of && (g_ascii_strcasecmp(scheme_of, "http") == 0 || g_ascii_strcasecmp(scheme_of, "https") == 0);
        g_free(scheme_of);
        // a browser refuses to be sent to a script or to data, which would run as the site
        if (!own(location) && !web) {
            answer->forward = TRUE;
            commit(answer, 502, "");
        } else if (answer->page) {
            // A page sent elsewhere goes there through the web view, which
            // leaves the app for it. One sent to itself with a fragment takes
            // that address and loads again, since going there would load
            // nothing; a page that was posted to is asked for again, not
            // posted to, as after any redirect.
            GString* forward = g_string_new("<!DOCTYPE html><script>");
            if (same_document(location, answer->url)) {
                g_string_append(forward, "history.replaceState(null, '', ");
                quoted(forward, location);
                g_string_append(forward, "); location.reload()");
            } else {
                g_string_append(forward, "location.replace(");
                quoted(forward, location);
                g_string_append(forward, ")");
            }
            g_string_append(forward, "</script>");
            answer->forward = TRUE;
            answer->leaving = !own(location);
            commit(answer, 200, "Content-Type: text/html; charset=UTF-8\n");
            write_all(answer, forward->str, (int) forward->len);
            g_string_free(forward, TRUE);
        } else if (own(location) && answer->redirects < 5) {
            answer->followed = location;
            return;
        }
        if (answer->forward) {
            g_free(location);
            return;
        }
        g_free(location);
    }
    commit(answer, status, headers);
}

static void content(void* context, const char* bytes, int length) {
    Answer* answer = context;
    if (!answer->forward && !answer->followed) {
        write_all(answer, bytes, length);
    }
}

// a redirect is followed with a GET, which has no body that these would describe
static gchar* without_body(const char* headers) {
    GString* kept = g_string_new("");
    gchar** lines = g_strsplit(headers, "\n", -1);
    for (gchar** line = lines; *line; line++) {
        if (**line && g_ascii_strncasecmp(*line, "Content-Type:", 13) != 0 && g_ascii_strncasecmp(*line, "Content-Length:", 15) != 0) {
            g_string_append_printf(kept, "%s\n", *line);
        }
    }
    g_strfreev(lines);
    return g_string_free(kept, FALSE);
}

static Answer* answer_for(WebKitURISchemeRequest* request, const char* url, const char* method, gchar* headers, GBytes* body) {
    Answer* answer = g_new0(Answer, 1);
    answer->references = 1;
    answer->id = g_atomic_int_add(&next_id, 1);
    answer->request = g_object_ref(request);
    answer->url = g_strdup(url);
    answer->method = g_strdup(method);
    answer->headers = headers;
    answer->body = body;
    answer->base = g_strdup(url);
    if (pipe(answer->pipe) != 0) {
        answer->pipe[0] = answer->pipe[1] = -1;
        answer->failure = g_strdup(g_strerror(errno));
    }
    return answer;
}

// called once for every request, after rife2_handle returned for an event stream
static void ended(void* context, int how, const char* failure) {
    Answer* answer = context;
    if (failure) {
        g_printerr("The site failed to answer %s: %s\n", answer->url, failure);
        answer->failure = g_strdup(failure);
    }
    close(answer->pipe[1]);
    if (answer->followed && !failure) {
        Answer* next = answer_for(answer->request, answer->followed, "GET", without_body(answer->headers), NULL);
        next->redirects = answer->redirects + 1;
        next->page = answer->page;
        release(answer);
        if (next->failure) {
            g_main_context_invoke(NULL, answered, next);
        } else {
            g_thread_pool_push(requests, next, NULL);
        }
        return;
    }
    if (!answer->committed) {
        g_main_context_invoke(NULL, answered, answer);
    } else {
        release(answer);
    }
}

static void ask(gpointer data, gpointer unused) {
    Answer* answer = data;
    graal_isolatethread_t* thread = NULL;
    if (graal_attach_thread(isolate, &thread) != 0) {
        ended(answer, 0, "The site's Java couldn't take another thread");
        return;
    }
    gsize length = 0;
    const char* body = answer->body ? g_bytes_get_data(answer->body, &length) : NULL;
    rife2_handle(thread, answer->id, answer->url, answer->method, answer->headers, body, (int) length, answer, committed, content, ended);
    graal_detach_thread(thread);
}

static void cancel(gpointer data, gpointer unused) {
    graal_isolatethread_t* thread = NULL;
    if (graal_attach_thread(isolate, &thread) == 0) {
        rife2_cancel(thread, (long long) GPOINTER_TO_SIZE(data));
        graal_detach_thread(thread);
    }
}

static GBytes* read_body(WebKitURISchemeRequest* request) {
    GInputStream* stream = webkit_uri_scheme_request_get_http_body(request);
    if (!stream) {
        return NULL;
    }
    GOutputStream* memory = g_memory_output_stream_new_resizable();
    g_output_stream_splice(memory, stream, G_OUTPUT_STREAM_SPLICE_CLOSE_SOURCE | G_OUTPUT_STREAM_SPLICE_CLOSE_TARGET, NULL, NULL);
    GBytes* body = g_memory_output_stream_steal_as_bytes(G_MEMORY_OUTPUT_STREAM(memory));
    g_object_unref(memory);
    g_object_unref(stream);
    return body;
}

static void requested(WebKitURISchemeRequest* request, gpointer unused) {
    GString* headers = g_string_new("");
    const char* accept = NULL;
    SoupMessageHeaders* sent = webkit_uri_scheme_request_get_http_headers(request);
    if (sent) {
        SoupMessageHeadersIter iter;
        const char *name, *value;
        soup_message_headers_iter_init(&iter, sent);
        while (soup_message_headers_iter_next(&iter, &name, &value)) {
            // a line break would tell the site another header
            gchar* line = g_strdup_printf("%s: %s", name, value);
            g_strdelimit(line, "\r\n", ' ');
            g_string_append_printf(headers, "%s\n", line);
            g_free(line);
        }
        accept = soup_message_headers_get_one(sent, "Accept");
    }
    Answer* answer = answer_for(request, webkit_uri_scheme_request_get_uri(request), webkit_uri_scheme_request_get_http_method(request),
                                g_string_free(headers, FALSE), read_body(request));
    // what a script asks for doesn't ask as a browser does for a page
    answer->page = accept && g_str_has_prefix(accept, "text/html,application/xhtml+xml");
    if (answer->failure) {
        respond(answer);
        release(answer);
        return;
    }
    g_thread_pool_push(requests, answer, NULL);
}

// the schemes of the addresses that a link takes out of the app to the system, the others go nowhere
static gboolean leaves(const char* uri) {
    const char* leaving[] = {"http", "https", "mailto", "tel", "sms", NULL};
    gchar* scheme_of = g_uri_parse_scheme(uri);
    gboolean leaves = FALSE;
    for (int i = 0; scheme_of && leaving[i]; i++) {
        leaves = leaves || g_ascii_strcasecmp(scheme_of, leaving[i]) == 0;
    }
    g_free(scheme_of);
    return leaves;
}

static gboolean decide(WebKitWebView* view, WebKitPolicyDecision* decision, WebKitPolicyDecisionType type, gpointer unused) {
    if (type == WEBKIT_POLICY_DECISION_TYPE_RESPONSE) {
        WebKitResponsePolicyDecision* response = WEBKIT_RESPONSE_POLICY_DECISION(decision);
        SoupMessageHeaders* headers = webkit_uri_response_get_http_headers(webkit_response_policy_decision_get_response(response));
        const char* disposition = headers ? soup_message_headers_get_one(headers, "Content-Disposition") : NULL;
        // what the site answers as a file to save is saved, not shown
        if ((disposition && g_ascii_strncasecmp(disposition, "attachment", 10) == 0) || !webkit_response_policy_decision_is_mime_type_supported(response)) {
            webkit_policy_decision_download(decision);
            return TRUE;
        }
        return FALSE;
    }
    WebKitNavigationAction* action = webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(decision));
    const char* uri = webkit_uri_request_get_uri(webkit_navigation_action_get_request(action));
    // a page that the site sent out of it leaves the app, as one that someone chose to
    const char* shown = webkit_web_view_get_uri(view);
    gboolean sent = leaving_from && uri && !own(uri) && shown && g_str_equal(shown, leaving_from);
    if (sent) {
        g_clear_pointer(&leaving_from, g_free);
    }
    if (own(uri)) {
        // a link of the site that opens a new window shows its page here, there's one window
        if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
            webkit_web_view_load_uri(view, uri);
            webkit_policy_decision_ignore(decision);
            return TRUE;
        }
        return FALSE;
    }
    gchar* scheme_of = g_uri_parse_scheme(uri);
    gboolean inside = scheme_of && (g_str_equal(scheme_of, "about") || g_str_equal(scheme_of, "blob") || g_str_equal(scheme_of, "data"));
    g_free(scheme_of);
    // WebKitGTK doesn't say which frame loads, so only what someone chose to open leaves the site,
    // and what a frame inside a page loads by itself stays there
    if (inside || (!sent && !webkit_navigation_action_is_user_gesture(action))) {
        return FALSE;
    }
    if (leaves(uri)) {
        GtkUriLauncher* launcher = gtk_uri_launcher_new(uri);
        gtk_uri_launcher_launch(launcher, GTK_WINDOW(gtk_widget_get_root(GTK_WIDGET(view))), NULL, NULL, NULL);
        g_object_unref(launcher);
    }
    webkit_policy_decision_ignore(decision);
    return TRUE;
}

static void saved(GObject* dialog, GAsyncResult* result, gpointer data) {
    WebKitDownload* download = data;
    GFile* file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(dialog), result, NULL);
    if (file) {
        gchar* path = g_file_get_path(file);
        webkit_download_set_allow_overwrite(download, TRUE);
        webkit_download_set_destination(download, path);
        g_free(path);
        g_object_unref(file);
    } else {
        webkit_download_cancel(download);
    }
    g_object_unref(download);
}

static gboolean destination(WebKitDownload* download, gchar* suggested, gpointer window) {
    GtkFileDialog* dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_initial_name(dialog, suggested && *suggested ? suggested : "download");
    const char* downloads = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    if (downloads) {
        GFile* folder = g_file_new_for_path(downloads);
        gtk_file_dialog_set_initial_folder(dialog, folder);
        g_object_unref(folder);
    }
    gtk_file_dialog_save(dialog, GTK_WINDOW(window), NULL, saved, g_object_ref(download));
    g_object_unref(dialog);
    return TRUE;
}

static void downloading(WebKitNetworkSession* session, WebKitDownload* download, gpointer window) {
    g_signal_connect(download, "decide-destination", G_CALLBACK(destination), window);
}

static void print_page(WebKitWebView* view) {
    WebKitPrintOperation* operation = webkit_print_operation_new(view);
    webkit_print_operation_run_dialog(operation, GTK_WINDOW(gtk_widget_get_root(GTK_WIDGET(view))));
    g_object_unref(operation);
}

// what a page of the site asks of the app through the "rife2" message handler; a page from elsewhere is ignored
static void message(WebKitUserContentManager* manager, JSCValue* said, gpointer data) {
    WebKitWebView* view = data;
    if (!own(webkit_web_view_get_uri(view)) || !jsc_value_is_object(said)) {
        return;
    }
    JSCValue* action = jsc_value_object_get_property(said, "action");
    gchar* name = jsc_value_is_string(action) ? jsc_value_to_string(action) : NULL;
    if (name && g_str_equal(name, "print")) {
        print_page(view);
    } else if (name && !g_str_equal(name, "tell")) {
        g_printerr("A page asked for %s, which this version of rife2-native-app doesn't know\n", name);
    }
    g_free(name);
    g_object_unref(action);
}

static void print_action(GSimpleAction* action, GVariant* parameter, gpointer view) {
    print_page(WEBKIT_WEB_VIEW(view));
}

static void quit_action(GSimpleAction* action, GVariant* parameter, gpointer app) {
    g_application_quit(G_APPLICATION(app));
}

static void activate(GtkApplication* app, gpointer data) {
    GKeyFile* ini = data;
    GList* windows = gtk_application_get_windows(app);
    if (windows) {
        gtk_window_present(GTK_WINDOW(windows->data));
        return;
    }
    gchar* name = g_key_file_get_string(ini, "app", "name", NULL);
    gchar* id = g_key_file_get_string(ini, "app", "id", NULL);

    WebKitWebContext* context = webkit_web_context_get_default();
    webkit_web_context_register_uri_scheme(context, scheme, requested, NULL, NULL);
    WebKitSecurityManager* security = webkit_web_context_get_security_manager(context);
    webkit_security_manager_register_uri_scheme_as_secure(security, scheme);
    webkit_security_manager_register_uri_scheme_as_cors_enabled(security, scheme);

    WebKitUserContentManager* manager = webkit_user_content_manager_new();
    gchar* told = g_strdup_printf("window.rife2NativeAppHost = {\"protocol\": %d, \"heard\": [], \"zooms\": false};", PROTOCOL);
    WebKitUserScript* script = webkit_user_script_new(told, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, NULL, NULL);
    webkit_user_content_manager_add_script(manager, script);
    webkit_user_script_unref(script);
    g_free(told);
    webkit_user_content_manager_register_script_message_handler(manager, "rife2", NULL);

    GtkWidget* view = g_object_new(WEBKIT_TYPE_WEB_VIEW, "web-context", context, "user-content-manager", manager, NULL);
    g_signal_connect(manager, "script-message-received::rife2", G_CALLBACK(message), view);
    g_signal_connect(view, "decide-policy", G_CALLBACK(decide), NULL);
    g_object_unref(manager);

    GtkWidget* window = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(window), name ? name : "");
    if (id) {
        gtk_window_set_icon_name(GTK_WINDOW(window), id);
    }
    gint width = g_key_file_get_integer(ini, "app", "width", NULL);
    gint height = g_key_file_get_integer(ini, "app", "height", NULL);
    gtk_window_set_default_size(GTK_WINDOW(window), width > 0 ? width : 1200, height > 0 ? height : 860);
    gtk_window_set_child(GTK_WINDOW(window), view);
    g_signal_connect(webkit_web_view_get_network_session(WEBKIT_WEB_VIEW(view)), "download-started", G_CALLBACK(downloading), window);

    GSimpleAction* print = g_simple_action_new("print", NULL);
    g_signal_connect(print, "activate", G_CALLBACK(print_action), view);
    g_action_map_add_action(G_ACTION_MAP(window), G_ACTION(print));
    g_object_unref(print);
    const char* print_keys[] = {"<Control>p", NULL};
    gtk_application_set_accels_for_action(app, "win.print", print_keys);

    gchar* start = g_key_file_get_string(ini, "app", "start", NULL);
    const char* override = g_getenv("RIFE2_NATIVE_APP_START");
    if (override && override[0] != '/') {
        g_printerr("RIFE2_NATIVE_APP_START is a path of the site that starts with /, not %s\n", override);
        override = NULL;
    }
    gchar* url = g_strconcat(origin, override ? override : start ? start : "/", NULL);
    webkit_web_view_load_uri(WEBKIT_WEB_VIEW(view), url);
    g_free(url);
    g_free(start);
    g_free(name);
    g_free(id);
    gtk_window_present(GTK_WINDOW(window));
}

static void tell(graal_isolatethread_t* thread, GHashTable* told, const char* name, const char* value) {
    if (value) {
        g_hash_table_replace(told, g_strdup(name), g_strdup(value));
    }
}

static gboolean start_site(GKeyFile* ini) {
    graal_isolatethread_t* thread = NULL;
    if (graal_create_isolate(NULL, &isolate, &thread) != 0) {
        g_printerr("The site's Java couldn't start\n");
        return FALSE;
    }
    int abi = rife2_abi(thread);
    if (abi != ABI) {
        g_printerr("The native library has the functions of another version of RIFE2: %d\n", abi);
        return FALSE;
    }
    gchar* id = g_key_file_get_string(ini, "app", "id", NULL);
    gchar* data = g_build_filename(g_get_user_data_dir(), id ? id : g_get_prgname(), NULL);
    g_mkdir_with_parents(data, 0700);
    GHashTable* told = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    tell(thread, told, "rife.nativeapp.platform", "linux");
    tell(thread, told, "rife.nativeapp.scheme", scheme);
    tell(thread, told, "rife.nativeapp.host", host);
    tell(thread, told, "rife.nativeapp.data", data);
    tell(thread, told, "rife.nativeapp.temp", g_get_tmp_dir());
    gchar* version = g_key_file_get_string(ini, "app", "version", NULL);
    gchar* build = g_key_file_get_string(ini, "app", "build", NULL);
    tell(thread, told, "rife.nativeapp.version", version);
    tell(thread, told, "rife.nativeapp.buildNumber", build);
    gchar** names = g_key_file_get_keys(ini, "properties", NULL, NULL);
    for (gchar** name = names; name && *name; name++) {
        gchar* value = g_key_file_get_string(ini, "properties", *name, NULL);
        tell(thread, told, *name, value);
        g_free(value);
    }
    g_strfreev(names);
    GHashTableIter iter;
    gpointer name, value;
    g_hash_table_iter_init(&iter, told);
    while (g_hash_table_iter_next(&iter, &name, &value)) {
        rife2_property(thread, name, value);
    }
    g_hash_table_unref(told);
    g_free(version);
    g_free(build);
    g_free(data);
    g_free(id);
    return TRUE;
}

int main(int argc, char** argv) {
    // a pipe that the web view closed fails its write instead of ending the app
    signal(SIGPIPE, SIG_IGN);
    logging = g_getenv("RIFE2_NATIVE_APP_LOG") != NULL;
    gchar* program = g_file_read_link("/proc/self/exe", NULL);
    gchar* ini_path = g_strconcat(program ? program : argv[0], ".ini", NULL);
    GKeyFile* ini = g_key_file_new();
    GError* error = NULL;
    if (!g_key_file_load_from_file(ini, ini_path, G_KEY_FILE_NONE, &error)) {
        g_printerr("The app has no %s: %s\n", ini_path, error->message);
        return 1;
    }
    g_free(ini_path);
    g_free(program);
    scheme = g_key_file_get_string(ini, "app", "scheme", NULL);
    if (!scheme) scheme = g_strdup("app");
    host = g_key_file_get_string(ini, "app", "host", NULL);
    if (!host) host = g_strdup("site");
    origin = g_strconcat(scheme, "://", host, NULL);
    if (!start_site(ini)) {
        return 1;
    }
    requests = g_thread_pool_new(ask, NULL, 8, FALSE, NULL);
    cancels = g_thread_pool_new(cancel, NULL, 1, FALSE, NULL);

    gchar* id = g_key_file_get_string(ini, "app", "id", NULL);
    GtkApplication* app = gtk_application_new(id, G_APPLICATION_DEFAULT_FLAGS);
    g_free(id);
    GSimpleAction* quit = g_simple_action_new("quit", NULL);
    g_signal_connect(quit, "activate", G_CALLBACK(quit_action), app);
    g_action_map_add_action(G_ACTION_MAP(app), G_ACTION(quit));
    g_object_unref(quit);
    const char* quit_keys[] = {"<Control>q", NULL};
    gtk_application_set_accels_for_action(app, "app.quit", quit_keys);
    g_signal_connect(app, "activate", G_CALLBACK(activate), ini);
    int status = g_application_run(G_APPLICATION(app), argc, argv);
    // what the site's threads still hand to the main thread while the app ends waits there, rather than running on theirs
    g_main_context_acquire(NULL);
    g_object_unref(app);
    g_key_file_free(ini);
    return status;
}
