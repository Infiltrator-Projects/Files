// SPDX-License-Identifier: GPL-3.0-or-later
#include "transfer_progress_view.hpp"
#include "shared/desktop.hpp"
#include <infiltratr/format.h>
#include <algorithm>
#include <string>

namespace infiltrator::files {
namespace {
std::string capacity(std::uintmax_t bytes)
{
    char buffer[64]{};
    const char *formatted = infiltratr_format_disk_capacity(bytes, buffer, sizeof buffer);
    return formatted != nullptr ? formatted : "—";
}
}
TransferProgressView::TransferProgressView(GtkWindow *window, DirectoryMutationGuard &lifetime,
                                           GtkWidget *status, const char *description)
    : lifetime_(lifetime), status_(status)
{
    if (window == nullptr) return;
    GtkWidget *header = gtk_window_get_titlebar(window);
    if (!GTK_IS_HEADER_BAR(header)) return;
    void *bar = nullptr, *stop = nullptr;
    const desk::Gadget controls[] = {
        {.kind=desk::Kind::Gauge, .hint=description, .width=170, .result=&bar},
        {.kind=desk::Kind::IconButton, .text="process-stop-symbolic",
         .hint="Cancel at the next safe boundary", .result=&stop}
    };
    box_ = desk::create({.kind=desk::Kind::Row, .spacing=6,
        .children=controls, .count=std::size(controls)});
    bar_ = GTK_WIDGET(bar);
    cancel_ = GTK_WIDGET(stop);
    gtk_widget_set_visible(box_, FALSE);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(header), box_);
    g_signal_connect(cancel_, "clicked", G_CALLBACK(cancel), this);
}
TransferProgressView::~TransferProgressView() { finish(); }

void TransferProgressView::start(std::shared_ptr<TransferControl> control)
{
    finish();
    if (!lifetime_.alive() || control == nullptr || box_ == nullptr) return;
    control_ = std::move(control);
    gtk_widget_set_visible(box_, TRUE);
    gtk_widget_set_sensitive(cancel_, TRUE);
    refresh();
    timer_ = g_timeout_add(100, tick, this);
}
void TransferProgressView::finish()
{
    if (timer_ != 0U) { g_source_remove(timer_); timer_ = 0U; }
    control_.reset();
    if (lifetime_.alive() && box_ != nullptr) gtk_widget_set_visible(box_, FALSE);
}
gboolean TransferProgressView::tick(gpointer data)
{
    auto *self = static_cast<TransferProgressView *>(data);
    if (!self->lifetime_.alive() || self->control_ == nullptr) {
        self->timer_ = 0U;
        return G_SOURCE_REMOVE;
    }
    self->refresh();
    return G_SOURCE_CONTINUE;
}
void TransferProgressView::cancel(GtkButton *, gpointer data)
{
    auto *self = static_cast<TransferProgressView *>(data);
    if (!self->lifetime_.alive() || self->control_ == nullptr) return;
    self->control_->request_cancel();
    gtk_widget_set_sensitive(self->cancel_, FALSE);
    if (self->status_ != nullptr)
        gtk_label_set_text(GTK_LABEL(self->status_), "Cancellation requested; stopping at the next safe boundary…");
    self->refresh();
}
void TransferProgressView::refresh()
{
    if (!lifetime_.alive() || control_ == nullptr || bar_ == nullptr) return;
    const TransferProgress p = control_->progress();
    const auto presentation = desk::gauge({p.bytes_done, p.bytes_total, p.items_done,
                                           p.items_total, control_->cancelled()});
    if (presentation.pulse) gtk_progress_bar_pulse(GTK_PROGRESS_BAR(bar_));
    else gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(bar_), presentation.fraction);
    std::string text;
    switch (presentation.phase) {
    case gadtools::Gauge::Preparing: text = "Preparing…"; break;
    case gadtools::Gauge::Finishing: text = "Finishing…"; break;
    case gadtools::Gauge::Cancelling: text = "Cancelling…"; break;
    case gadtools::Gauge::Bytes:
        text = capacity(p.bytes_done) + " / " + capacity(p.bytes_total);
        break;
    case gadtools::Gauge::Items:
        text = std::to_string(p.items_done) + " / " + std::to_string(p.items_total) + " items";
        break;
    }
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(bar_), text.c_str());
}
} // namespace infiltrator::files
