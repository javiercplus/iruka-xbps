#include "theme.h"
#include <gtk/gtk.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace theme {

static const char *kCss =
  "* {\n"
  "  border-radius: 0;\n"
  "}\n"
  "button, entry, combobox, menubar > menuitem, menu item, notebook tab {\n"
  "  border-radius: 0;\n"
  "}\n"
  "notebook > header {\n"
  "  background-color: @theme_bg_color;\n"
  "  border: none;\n"
  "  border-bottom: 1px solid @borders;\n"
  "  padding: 0;\n"
  "  box-shadow: none;\n"
  "}\n"
  "notebook > header > tabs > tab {\n"
  "  padding: 7px 14px;\n"
  "  border: none;\n"
  "  border-bottom: 2px solid transparent;\n"
  "  background: transparent;\n"
  "  box-shadow: none;\n"
  "}\n"
  "notebook > header > tabs > tab label {\n"
  "  color: alpha(@theme_fg_color, 0.55);\n"
  "}\n"
  "notebook > header > tabs > tab:checked {\n"
  "  background: transparent;\n"
  "  border-bottom: 2px solid @theme_selected_bg_color;\n"
  "}\n"
  "notebook > header > tabs > tab:checked label {\n"
  "  color: @theme_fg_color;\n"
  "}\n"
  "notebook > header > tabs > arrow {\n"
  "  border: none;\n"
  "  background: transparent;\n"
  "}\n"
  "notebook scrolledwindow {\n"
  "  border: none;\n"
  "  background: @theme_base_color;\n"
  "}\n";

static GtkCssProvider *s_logProvider = nullptr;

static double colorLuminance(const GdkRGBA &c) {
  return 0.2126 * c.red + 0.7152 * c.green + 0.0722 * c.blue;
}

static std::string rgbaToHex(const GdkRGBA &c) {
  auto toByte = [](double v) -> int {
    int n = static_cast<int>(v * 255.0 + 0.5);
    return std::max(0, std::min(255, n));
  };
  char buf[16];
  std::snprintf(buf, sizeof(buf), "#%02x%02x%02x",
                toByte(c.red), toByte(c.green), toByte(c.blue));
  return buf;
}

void apply() {
  GtkCssProvider *provider = gtk_css_provider_new();
  gtk_css_provider_load_from_data(provider, kCss, -1, nullptr);
  gtk_style_context_add_provider_for_screen(
    gdk_screen_get_default(),
    GTK_STYLE_PROVIDER(provider),
    GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref(provider);
}

void applyLogViewStyle(GtkWidget *view) {
  if (!view) return;

  GtkStyleContext *ctx = gtk_widget_get_style_context(view);
  GdkRGBA winBg{}, base{}, fg{}, border{}, selBg{}, selFg{};

  bool hasWinBg  = gtk_style_context_lookup_color(ctx, "theme_bg_color", &winBg)
                || gtk_style_context_lookup_color(ctx, "theme_bg_color_breeze", &winBg);
  bool hasBase   = gtk_style_context_lookup_color(ctx, "theme_base_color", &base)
                || gtk_style_context_lookup_color(ctx, "theme_base_color_breeze", &base);
  bool hasText   = gtk_style_context_lookup_color(ctx, "theme_text_color", &fg)
                || gtk_style_context_lookup_color(ctx, "theme_text_color_breeze", &fg)
                || gtk_style_context_lookup_color(ctx, "theme_fg_color", &fg)
                || gtk_style_context_lookup_color(ctx, "theme_fg_color_breeze", &fg);
  bool hasBorder = gtk_style_context_lookup_color(ctx, "borders", &border)
                || gtk_style_context_lookup_color(ctx, "borders_breeze", &border);
  bool hasSelBg  = gtk_style_context_lookup_color(ctx, "theme_selected_bg_color", &selBg)
                || gtk_style_context_lookup_color(ctx, "theme_selected_bg_color_breeze", &selBg);
  bool hasSelFg  = gtk_style_context_lookup_color(ctx, "theme_selected_fg_color", &selFg)
                || gtk_style_context_lookup_color(ctx, "theme_selected_fg_color_breeze", &selFg);

  bool darkTheme = hasWinBg ? (colorLuminance(winBg) < 0.5)
                            : (hasBase ? (colorLuminance(base) < 0.5) : false);

  bool goodContrast = hasBase && hasText &&
                      base.alpha > 0.8 && fg.alpha > 0.8 &&
                      std::abs(colorLuminance(base) - colorLuminance(fg)) >= 0.35;

  std::string bgHex;
  std::string fgHex;
  if (goodContrast) {
    bgHex = rgbaToHex(base);
    fgHex = rgbaToHex(fg);
  } else if (darkTheme) {
    bgHex = "#1b1e20";
    fgHex = "#eff0f1";
  } else {
    bgHex = "#ffffff";
    fgHex = "#232629";
  }

  std::string borderHex = (hasBorder && border.alpha > 0.3)
      ? rgbaToHex(border)
      : (darkTheme ? "#4d5257" : "#bcc1c6");
  std::string selBgHex = (hasSelBg && selBg.alpha > 0.5) ? rgbaToHex(selBg) : "#3daee9";
  std::string selFgHex = (hasSelFg && selFg.alpha > 0.5) ? rgbaToHex(selFg) : "#ffffff";

  std::string css =
      "scrolledwindow.iruka-log-scroll {\n"
      "  border: 1px solid " + borderHex + ";\n"
      "  background-color: " + bgHex + ";\n"
      "}\n"
      "textview.iruka-log-view {\n"
      "  background-color: " + bgHex + ";\n"
      "  color: " + fgHex + ";\n"
      "  caret-color: " + fgHex + ";\n"
      "}\n"
      "textview.iruka-log-view text {\n"
      "  background-color: " + bgHex + ";\n"
      "  color: " + fgHex + ";\n"
      "}\n"
      "textview.iruka-log-view text selection {\n"
      "  background-color: " + selBgHex + ";\n"
      "  color: " + selFgHex + ";\n"
      "}\n";

  GdkScreen *screen = gdk_screen_get_default();
  if (s_logProvider) {
    gtk_style_context_remove_provider_for_screen(screen, GTK_STYLE_PROVIDER(s_logProvider));
    g_object_unref(s_logProvider);
    s_logProvider = nullptr;
  }

  s_logProvider = gtk_css_provider_new();
  gtk_css_provider_load_from_data(s_logProvider, css.c_str(), -1, nullptr);
  gtk_style_context_add_provider_for_screen(
    screen,
    GTK_STYLE_PROVIDER(s_logProvider),
    GTK_STYLE_PROVIDER_PRIORITY_USER);
}

}
