#include <gtk/gtk.h>
#include "main_window.h"
#include "constants.h"
#include "settings.h"
#include "utils.h"
#include "theme.h"
#include "i18n.h"
#include "privileged_daemon.h"
#include <clocale>
#include <iostream>
#include <cstdlib>
#include <csignal>
#include <cstring>
#include <unistd.h>
#include <climits>
#include <vector>

static void init_i18n() {
    setlocale(LC_ALL, "");

    const std::string &lang = Settings::instance().uiLanguage();
    if (!lang.empty()) {
        setenv("LANGUAGE", lang.c_str(), 1);
    }

    bindtextdomain(IRUKA_TEXTDOMAIN, utils::resolveLocaledir().c_str());
    bind_textdomain_codeset(IRUKA_TEXTDOMAIN, "UTF-8");
    textdomain(IRUKA_TEXTDOMAIN);
}

int main(int argc, char *argv[]) {
  signal(SIGPIPE, SIG_IGN);

  Settings::instance().load();

  init_i18n();

  if (!utils::hasBinary(XBPS_QUERY_BIN)) {
    std::cerr << _("Error: xbps-query not found at ") << XBPS_QUERY_BIN << std::endl;
    return 1;
  }
  // Let GTK pick the correct backend (Wayland or X11). Forcing DISPLAY to a
  // guessed :0 breaks native Wayland sessions with "cannot open display".
  gtk_init(&argc, &argv);

  theme::apply();

  if (!utils::hasBinary(PKEXEC_BIN)) {
    std::cerr << _("Error: pkexec not found. Root privileges are required.") << std::endl;
    GtkWidget *dialog = gtk_message_dialog_new(
        nullptr, GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE,
        "%s", _("pkexec was not found. Root privileges are required to run Iruka-xbps."));
    gtk_window_set_title(GTK_WINDOW(dialog), _("Authentication Error"));
    gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
    return 1;
  }

  for (;;) {
    PrivilegedDaemon::StartStatus st = PrivilegedDaemon::instance().startWithStatus();
    if (st == PrivilegedDaemon::StartStatus::Ok) {
      break;
    }
    if (st == PrivilegedDaemon::StartStatus::Cancelled) {
      return 1;
    }

    GtkWidget *dialog = gtk_message_dialog_new(
        nullptr, GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_NONE,
        "%s", _("Root authentication failed. Please try again."));
    gtk_window_set_title(GTK_WINDOW(dialog), _("Authentication Error"));
    gtk_dialog_add_button(GTK_DIALOG(dialog), _("Quit"), GTK_RESPONSE_CANCEL);
    gtk_dialog_add_button(GTK_DIALOG(dialog), _("Retry"), GTK_RESPONSE_ACCEPT);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
    gint response = gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);

    if (response != GTK_RESPONSE_ACCEPT) {
      return 1;
    }
  }

  MainWindow *win = new MainWindow();
  win->show();

  gtk_main();

  Settings::instance().save();
  delete win;
  return 0;
}
