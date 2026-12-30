// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
namespace files {
Line progress_report(const Channel &job) {
    Line out;
    auto removed = __atomic_load_n(&job.removed, __ATOMIC_ACQUIRE);
    if (removed) return out.number(removed).add(tr(" removed"));
    out.add(summary(__atomic_load_n(&job.bytes, __ATOMIC_RELAXED)));
    if (__atomic_load_n(&job.known, __ATOMIC_ACQUIRE))
        out.add(" / ").add(summary(__atomic_load_n(&job.total_bytes, __ATOMIC_RELAXED)));
    else
        out.add(tr(" so far"));
    return out;
}
Text<32768> failure_report(Op op, const Outcome &r, unsigned planned) {
    Text<32768> out;
    out.add(tr(describe(r.error)))
        .add("  [")
        .number(U64(-r.error))
        .add("]\n")
        .add(tr("Action    "))
        .add(tr(verbs[unsigned(op)]))
        .add("\n")
        .number(r.completed)
        .add(tr(" completed"))
        .add(" / ")
        .number(planned);
    if (r.skipped) out.add(", ").number(r.skipped).add(tr(" skipped"));
    if (r.removed) out.add("\n").number(r.removed).add(tr(" removed"));
    if (r.published)
        out.add(tr("\nDestination published. Check both locations before retrying."));
    else if (r.uncertain)
        out.add(tr("\nInspect the source and destination."));
    if (r.portable_failure && r.error != -ENOLINK)
        out.add(tr("\nPortable device transfer failed. Check whether it disconnected."));
    if (r.metadata_failure)
        out.add(tr("\nCannot preserve source metadata. Check timestamps, permissions, owner, ACLs "
                   "and attributes."));
    if (r.error == -EINVAL || r.error == -ENAMETOOLONG || r.error == -EILSEQ)
        out.add(tr("\nCheck the destination's name length, characters and path restrictions."));
    if (r.error == -EOPNOTSUPP && !r.metadata_failure)
        out.add(tr("\nThe required operation is unavailable. Files will not substitute an unsafe "
                   "overwrite."));
    auto path = [&](View title, View p) {
        if (p.empty()) return;
        auto display = printable_path(p);
        out.add("\n").add(tr(title)).add(display);
    };
    path("Source    ", r.source);
    path("Target    ", r.target);
    path("Retained at    ", r.retained);
    path("Retained at    ", r.additional);
    // Control-heavy paths can exceed the display buffer. Keep the recovery
    // paths readable first. Machine-readable bytes also remain in the journal.
    if (!out.good) {
        out.assign(tr(describe(r.error)));
        path("Retained at    ", r.retained);
        path("Retained at    ", r.additional);
    }
    return out;
}
} // namespace files
