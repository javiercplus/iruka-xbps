
#include "main_window_private.h"
#include "constants.h"
#include "i18n.h"
#include "privileged_daemon.h"
#include <string>
#include <vector>
#include <thread>
#include <sstream>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <fcntl.h>

static bool confirmPkexecPrivileges(GtkWindow *parent) {
    GtkWidget *dialog = gtk_message_dialog_new(parent, GTK_DIALOG_MODAL,
        GTK_MESSAGE_WARNING, GTK_BUTTONS_NONE,
        "%s", _("This operation requires pkexec permissions.\n\n"
                "Press OK to authenticate. The privileged helper will be restarted."));
    gtk_dialog_add_button(GTK_DIALOG(dialog), _("Cancel"), GTK_RESPONSE_CANCEL);
    gtk_dialog_add_button(GTK_DIALOG(dialog), _("OK"), GTK_RESPONSE_ACCEPT);
    gint response = gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);

    if (response != GTK_RESPONSE_ACCEPT) return false;

    PrivilegedDaemon::instance().stop();
    return PrivilegedDaemon::instance().start();
}

void MainWindow::runCommandQueue() {
    if (m_commandQueue.empty() || m_transactionRunning) return;

    m_cancelRequested.store(false);
    m_activeChild.store(0);
    gtk_button_set_label(GTK_BUTTON(m_progressButton), _("Cancel"));

    setTransactionRunning(true);

    m_progressCarriageReturn = false;
    gtk_text_buffer_set_text(m_progressBuffer, "", -1);
    gtk_widget_show_all(m_progressDialog);
    gtk_window_present(GTK_WINDOW(m_progressDialog));

    startNextCommand();
}

void MainWindow::startNextCommand() {
    if (m_cancelRequested.load() || m_commandQueue.empty()) {
        finishRun();
        return;
    }

    ExecStep step = m_commandQueue.front();
    m_commandQueue.erase(m_commandQueue.begin());

    char headerBuf[512];
    std::snprintf(headerBuf, sizeof(headerBuf), _("=== %s ===\n\n"), step.label.c_str());
    appendProgressOutput(headerBuf);

    gtk_label_set_text(GTK_LABEL(m_progressLabel), step.label.c_str());
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(m_progressBar), 0.0);

    execWithPrivileges(step.args);
}

void MainWindow::finishRun() {
    setTransactionRunning(false);
    gtk_button_set_label(GTK_BUTTON(m_progressButton), _("OK"));
    loadPackageList();
}

void MainWindow::setTransactionRunning(bool running) {
    m_transactionRunning = running;
    gtk_widget_set_sensitive(m_btnApply,   !running);
    gtk_widget_set_sensitive(m_btnUpgrade, !running);
    gtk_widget_set_sensitive(m_btnRefresh, !running);

    if (running) {
        m_progressTimerId = g_timeout_add(120, cb_progress_pulse, this);
    } else {
        if (m_progressTimerId) {
            g_source_remove(m_progressTimerId);
            m_progressTimerId = 0;
        }
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(m_progressBar), 1.0);
    }
}

void MainWindow::onCancelProgress() {
    if (m_cancelRequested.load()) return;
    m_cancelRequested.store(true);
    PrivilegedDaemon::instance().cancel();
}

static std::string shellQuote(const std::string &arg) {
    std::string out = "'";
    for (char c : arg) {
        if (c == '\'') out += "'\\''";
        else out.push_back(c);
    }
    out += "'";
    return out;
}

void MainWindow::execWithPrivileges(const std::vector<std::string> &args,
                                    bool retried) {
    std::string cmd;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) cmd += ' ';
        cmd += shellQuote(args[i]);
    }

    auto *result = new ExecResult();
    result->win = this;
    result->args = args;
    result->retried = retried;

    std::thread([result, cmd]() {
        MainWindow *win = result->win;

        auto sink = [win](const std::string &text) {
            auto *chunk = new ProgressChunk();
            chunk->win  = win;
            chunk->text = text;
            g_idle_add(progress_chunk_cb, chunk);
        };

        int code = PrivilegedDaemon::instance().run(cmd, sink);
        if (code == -1) {
            result->authFailed = true;
        }

        g_idle_add(exec_done_cb, result);
    }).detach();
}

void MainWindow::scrollProgressToEnd() {
    if (!m_progressView || !m_progressBuffer || !m_progressEndMark) return;

    GtkTextIter endIter;
    gtk_text_buffer_get_end_iter(m_progressBuffer, &endIter);
    gtk_text_buffer_move_mark(m_progressBuffer, m_progressEndMark, &endIter);
    gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(m_progressView), m_progressEndMark);
}

void MainWindow::appendProgressOutput(const std::string &text) {
    if (!m_progressBuffer || text.empty()) return;

    gchar *valid = g_utf8_make_valid(text.data(), static_cast<gssize>(text.size()));
    std::string clean;
    clean.reserve(text.size());

    for (size_t i = 0; valid[i] != '\0'; ) {
        unsigned char c = static_cast<unsigned char>(valid[i]);
        if (c == 0x1B) {
            ++i;
            if (valid[i] == '[') {
                ++i;
                while (valid[i] != '\0') {
                    unsigned char ch = static_cast<unsigned char>(valid[i++]);
                    if (ch >= 0x40 && ch <= 0x7E) break;
                }
            } else if (valid[i] == ']') {
                ++i;
                while (valid[i] != '\0') {
                    if (valid[i] == '\x07') { ++i; break; }
                    if (valid[i] == 0x1B && valid[i + 1] == '\\') { i += 2; break; }
                    ++i;
                }
            } else if (valid[i] != '\0') {
                ++i;
            }
            continue;
        }
        if (c < 0x20 && c != '\n' && c != '\r' && c != '\t') {
            ++i;
            continue;
        }
        clean.push_back(valid[i++]);
    }
    g_free(valid);

    auto flushSegment = [this](const std::string &seg) {
        if (seg.empty()) return;
        GtkTextIter endIter;
        gtk_text_buffer_get_end_iter(m_progressBuffer, &endIter);
        gtk_text_buffer_insert(m_progressBuffer, &endIter, seg.data(), static_cast<gint>(seg.size()));
    };

    auto eraseCurrentLine = [this]() {
        GtkTextIter endIter;
        gtk_text_buffer_get_end_iter(m_progressBuffer, &endIter);
        GtkTextIter lineStart = endIter;
        gtk_text_iter_set_line_offset(&lineStart, 0);
        if (!gtk_text_iter_equal(&lineStart, &endIter)) {
            gtk_text_buffer_delete(m_progressBuffer, &lineStart, &endIter);
        }
    };

    std::string segment;
    for (size_t i = 0; i < clean.size(); ++i) {
        char ch = clean[i];
        if (m_progressCarriageReturn) {
            m_progressCarriageReturn = false;
            if (ch == '\n') {
                segment.push_back('\n');
                continue;
            }
            flushSegment(segment);
            segment.clear();
            eraseCurrentLine();
        }
        if (ch == '\r') {
            flushSegment(segment);
            segment.clear();
            m_progressCarriageReturn = true;
            continue;
        }
        segment.push_back(ch);
    }
    flushSegment(segment);

    scrollProgressToEnd();
    if (m_progressView) gtk_widget_queue_draw(m_progressView);
}

void MainWindow::applyExecResult(const std::vector<std::string> &args,
                                 bool authFailed, bool retried) {
    if (authFailed) {
        // The helper was not available (pkexec cancelled or failed). Ask the
        // user once to authenticate again and retry the same command.
        if (!retried && confirmPkexecPrivileges(GTK_WINDOW(m_window))) {
            execWithPrivileges(args, true);
            return;
        }

        m_commandQueue.clear();
        appendProgressOutput(_("Error: privileged helper is not available.\n"));
        finishRun();
        return;
    }

    startNextCommand();
}
