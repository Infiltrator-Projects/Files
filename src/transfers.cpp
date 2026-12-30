// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
namespace files {
using namespace os;
void Browser::enqueue() {
    if (!clipboard.count || (exchange.enabled && !exchange.owned)) {
        notice("Copy or cut items here before adding a transfer.");
        return;
    }
    if (waiting == 8) {
        notice("The transfer queue is full.");
        return;
    }
    const auto &l = list();
    if (l.loading || l.error || !l.catalogue || l.location.view() != path() ||
        !folder(l.catalogue->directory_id)) {
        notice("Destination unavailable.");
        return;
    }
    auto dest = l.catalogue->directory_id;
    if (clipboard.op == Op::Move) {
        auto overlaps = [&](const Request &job) {
            if (job.op != Op::Move) return false;
            for (unsigned i = 0; i < job.count; i++)
                for (unsigned j = 0; j < clipboard.count; j++)
                    if (same(job.items[i].id, clipboard.items[j].id)) return true;
            return false;
        };
        if ((!inspecting && overlaps(work))) {
            notice("Already moving those items.");
            return;
        }
        for (unsigned i = 0; i < waiting; ++i)
            if (overlaps(pending_job(i))) {
                notice("Already queued.");
                return;
            }
    }
    auto &slot = queue[(first_job + waiting) % 8];
    if (!slot.get(sizeof(Request))) {
        notice("Insufficient memory for a transfer.");
        return;
    }
    auto &job = *::new (slot.p) Request(clipboard);
    job.destination.assign(path());
    job.bound = true;
    job.directory = dest;
    ++waiting;
    notice("Queued transfer. Ctrl+Shift+P shows pending transfers.");
}
void Browser::operation_list() {
    Text<32768> text;
    auto entry = [&](const Request &job, bool active) {
        text.add(active ? tr("Active     ") : tr("Waiting    "))
            .add(active && inspecting ? tr("Inspection") : tr(verbs[unsigned(job.op)]))
            .add("    ")
            .number(job.count)
            .add(tr(" item(s)\n    "))
            .add(part(job.items[0].path, 0, 1300));
        if (!job.destination.empty() && !(active && inspecting))
            text.add(tr("\n    To   ")).add(part(job.destination, 0, 1300));
        text.add("\n\n");
    };
    if (worker) entry(work, true);
    for (unsigned i = 0; i < waiting; ++i) entry(pending_job(i), false);
    if (text.empty()) text.add(tr("No pending transfers."));
    show(Dialog::Queue, "Transfers    /    Delete removes the last waiting job", text);
}
void Browser::advance_queue() {
    if (!running || !waiting || worker || dialog != Dialog::None) return;
    work = pending_job(0);
    queue[first_job].release();
    first_job = (first_job + 1) % 8;
    --waiting;
    start();
}
void Browser::retry_transfer() {
    if (dialog != Dialog::Retry || worker || !channel) return;
    auto &result = channel->result;
    if (result.uncertain || !result.retained.empty() || result.next >= work.count ||
        (work.op != Op::Copy && work.op != Op::Move) || work.conflict == Conflict::Merge)
        return;
    if (result.next) {
        work.count -= result.next;
        for (unsigned j = 0; j < work.count; j++) work.items[j] = work.items[j + result.next];
    }
    work.conflict = Conflict::Ask;
    work.confirmed.conflicts = 0;
    start();
}
} // namespace files
