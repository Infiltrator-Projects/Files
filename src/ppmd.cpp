// SPDX-License-Identifier: GPL-3.0-or-later
// Adaptive prediction by partial matching. 7z uses Shkarin's variant H with
// the 7z interval coder. ZIP method 98 uses variant I and carryless intervals.
// Model constants and state transitions follow the public-domain descriptions
// in Dmitry Shkarin's PPMd and Igor Pavlov's LZMA SDK.
#include "compressed.hpp"
#include <new>
namespace files {
namespace {
constexpr U32 history = 1u << 31;
struct Prediction {
    Byte value, weight;
    U16 lower, upper;
    U32 link() const { return lower | (U32(upper) << 16); }
    void link(U32 ref) {
        lower = U16(ref);
        upper = U16(ref >> 16);
    }
};
// A binary context holds its only symbol inline. A larger alphabet uses the
// same six bytes for a cumulative frequency and a reference to a symbol run.
struct Context {
    Byte last, tags;
    Prediction slot;
    U32 parent;
    unsigned count() const { return unsigned(last) + 1; }
    unsigned total() const { return slot.value + 256u * slot.weight; }
    void total(unsigned n) {
        slot.value = Byte(n);
        slot.weight = Byte(n >> 8);
    }
};
struct FreeRun {
    U32 marker, span, next;
};
static_assert(sizeof(Context) == 12 && sizeof(FreeRun) == 12 && sizeof(Prediction) == 6);

// Memory pressure is observable in the encoded probabilities. Match the
// model's 12-byte allocation granularity and restart points independently
// of the C++ heap. Zero is null, the high bit denotes a history position.
struct Pool {
    os::Map space;
    U32 units{}, bottom{}, lo{}, hi{}, written{}, delay{}, available[129]{};
    bool zip{};
    Byte *address(U32 index) const { return space.p + space.size - 12u * (units + 1 - index); }
    Context &context(U32 index) const { return *reinterpret_cast<Context *>(address(index)); }
    Prediction *run(U32 index) const { return reinterpret_cast<Prediction *>(address(index)); }
    Prediction *states(Context &c) const { return c.last ? run(c.slot.link()) : &c.slot; }
    FreeRun &hole(U32 index) const { return *reinterpret_cast<FreeRun *>(address(index)); }
    static unsigned bucket(unsigned n) {
        if (n <= 4) return n;
        unsigned step = n <= 12 ? 2 : n <= 24 ? 3 : 4;
        return ((n + step - 1) / step) * step;
    }
    void reset() {
        units = space.size / 12;
        bottom = units + 1 - U32(space.size / 96) * 7;
        lo = bottom + 128;
        hi = units;
        delay = written = 0;
        for (auto &head : available) head = 0;
        auto &root = *::new (address(units)) Context{};
        root.last = 255;
        root.total(257);
        root.slot.link(bottom);
        auto *list = ::new (address(bottom)) Prediction[256];
        for (unsigned i = 0; i < 256; ++i) list[i] = {Byte(i), 1, 0, 0};
    }
    U32 pop(unsigned n) {
        U32 id = available[n];
        available[n] = hole(id).next;
        hole(id).marker = 0;
        return id;
    }
    void put(U32 id, unsigned n) {
        ::new (address(id)) FreeRun{~0u, n, available[n]};
        available[n] = id;
    }
    void recycle(U32 id, unsigned n) {
        while (n > 128) {
            put(id, 128);
            id += 128;
            n -= 128;
        }
        unsigned major = n;
        while (bucket(major) != major) --major;
        if (n != major) put(id + major, n - major);
        put(id, major);
    }
    void merge() {
        delay = zip ? 8192 : 255;
        U32 first = 0, *tail = &first;
        for (auto &head : available) {
            while (head) {
                U32 i = head;
                auto &h = hole(i);
                head = h.next;
                if (zip) {
                    *tail = i;
                    tail = &h.next;
                    h.next = 0;
                } else {
                    h.next = first;
                    first = i;
                }
            }
        }
        for (U32 i = first; i; i = hole(i).next) {
            auto &span = hole(i).span;
            if (!span) continue;
            while (i + span <= units && !(i + span >= lo && i + span < hi)) {
                U32 marker;
                __builtin_memcpy(&marker, address(i + span), sizeof marker);
                if (marker != ~0u) break;
                auto &next = hole(i + span);
                if (!next.span || (!zip && span + next.span >= 65536)) break;
                span += next.span;
                next.span = 0;
            }
        }
        // Remove every absorbed link before splitting a merged run. A
        // split may reuse the very location that held a later link.
        for (U32 *link = &first; *link;) {
            auto &h = hole(*link);
            if (!h.span)
                *link = h.next;
            else
                link = &h.next;
        }
        while (first) {
            auto h = hole(first);
            if (h.span) recycle(first, h.span);
            first = h.next;
        }
    }
    U32 allocate(unsigned n, bool node = false) {
        if (node && lo < hi) return --hi;
        if (available[n]) return pop(n);
        if (hi - lo >= n) {
            lo += n;
            return lo - n;
        }
        if (!delay) merge();
        for (unsigned k = n; k <= 128; ++k) {
            if (!available[k]) continue;
            auto result = pop(k);
            if (k != n) recycle(result + n, k - n);
            return result;
        }
        --delay;
        if (bottom <= n || address(bottom - n) <= space.p + written) return 0;
        bottom -= n;
        return bottom;
    }
    bool resize(Context &c, unsigned oldCount, unsigned count) {
        unsigned old = bucket((oldCount + 1) / 2), want = bucket((count + 1) / 2);
        if (old == want) return true;
        auto prior = c.slot.link();
        if (want < old && !available[want]) {
            recycle(prior + want, old - want);
            return true;
        }
        auto next = allocate(want);
        if (!next) return false;
        auto list = ::new (address(next)) Prediction[want * 2];
        __builtin_memcpy(list, run(prior), min(oldCount, count) * sizeof(Prediction));
        put(prior, old);
        c.slot.link(next);
        return true;
    }
};
struct Interval {
    const Byte *src, *end;
    bool zip;
    U32 width = ~0u, base{}, value{};
    bool begin() {
        if (end - src < 4 || (!zip && (*src++ || end - src < 4))) return false;
        for (unsigned i = 0; i < 4; ++i) value = (value << 8) | *src++;
        return value < width;
    }
    bool select(U32 from, U32 span) {
        if (value < from || value - from >= span) return false;
        value -= from;
        base += from;
        width = span;
        while (true) {
            if (zip) {
                if ((base ^ (base + width)) >= (1u << 24)) {
                    if (width >= 32768) break;
                    width = (-base) & 32767;
                }
            } else if (width >= (1u << 24))
                break;
            if (!width || src == end) return false;
            width <<= 8;
            base <<= 8;
            value = (value << 8) | *src++;
        }
        return true;
    }
};
struct Estimate {
    U16 sum;
    Byte shift, count;
    unsigned escape() {
        unsigned pending = sum >> shift;
        sum -= pending;
        return pending ? pending : 1;
    }
    void success() {
        if (shift < 7 && !--count) {
            sum *= 2;
            count = Byte(3u << shift);
            ++shift;
        }
    }
};
struct Predictor : Pool {
    unsigned order{}, missing{}, previous{}, initialEscape{};
    U32 streak{}, initialStreak{};
    U32 current{};
    Byte lastValue{}, groups[261]{};
    U16 binary[128][64]{};
    Estimate escape[25][32]{};
    bool broken{};
    void initialize(unsigned depth) {
        order = depth;
        initialStreak = 0u - 1 - min(12u, order);
        unsigned k = 0;
        for (unsigned row = 0; k < 261; ++row) {
            unsigned repeat = row > (zip ? 4u : 2u) ? row - (zip ? 4 : 2) : 1u;
            while (repeat-- && k < 261) groups[k++] = Byte(row);
        }
        restart();
    }
    void restart() {
        reset();
        current = units;
        missing = order;
        streak = initialStreak;
        previous = lastValue = 0;
        constexpr unsigned seed[]{0x3cdd, 0x1f3f, 0x59bf, 0x48f3, 0x64a1, 0x5abc, 0x6632, 0x6051};
        unsigned end = 0;
        for (unsigned row = 0; row < (zip ? 25u : 128u); ++row) {
            if (zip)
                while (end < 260 && groups[end] == row) ++end;
            else
                end = row + 1;
            for (unsigned k = 0; k < 64; ++k) binary[row][k] = U16(16384 - seed[k % 8] / (end + 1));
        }
        end = 3;
        for (unsigned row = 0; row < (zip ? 24u : 25u); ++row) {
            if (zip)
                while (end < 260 && groups[end] == row + 3) ++end;
            unsigned average = zip ? 2 * (end - 3) + 5 : 5 * row + 10;
            for (auto &e : escape[row]) e = {U16(average * 8), 3, Byte(zip ? 7 : 4)};
        }
    }
    static void swap(Prediction &a, Prediction &b) {
        auto t = a;
        a = b;
        b = t;
    }
    Prediction *locate(Context &c, Byte v) {
        auto list = states(c);
        for (unsigned i = 0; i < c.count(); ++i)
            if (list[i].value == v) return list + i;
        broken = true;
        return nullptr;
    }
    // Rescale probabilities in descending frequency order, returning
    // zero-frequency slots to the model and folding singletons back inline.
    Prediction *rescale(Context &c, Prediction *hit) {
        auto list = states(c);
        auto first = *hit;
        while (hit > list) {
            *hit = hit[-1];
            --hit;
        }
        list[0] = first;
        unsigned n = c.count(), extra = c.total(), sum = 0;
        for (unsigned i = 0; i < n; ++i) {
            unsigned w = list[i].weight;
            extra -= w;
            w = (w + 4 * unsigned(i == 0) + unsigned(missing != 0)) / 2;
            list[i].weight = Byte(w);
            sum += w;
            for (unsigned j = i; j && list[j].weight > list[j - 1].weight; --j)
                swap(list[j], list[j - 1]);
        }
        unsigned kept = n;
        while (kept > 1 && !list[kept - 1].weight) --kept;
        extra += n - kept;
        if (kept == 1) {
            auto only = list[0];
            if (!extra) {
                broken = true;
                return nullptr;
            }
            unsigned w = only.weight;
            if (zip)
                w = min(41u, (2 * w + extra - 1) / extra);
            else
                do {
                    extra /= 2;
                    w = (w + 1) / 2;
                } while (extra > 1);
            only.weight = Byte(w);
            put(c.slot.link(), bucket((n + 1) / 2));
            c.last = 0;
            c.slot = only;
            c.tags = Byte((c.tags & 16) | (only.value >= 64 ? 8 : 0));
        } else {
            if (!resize(c, n, kept)) {
                broken = true;
                return nullptr;
            }
            c.last = Byte(kept - 1);
            c.total(sum + (extra + 1) / 2);
            if (zip) c.tags |= 4;
        }
        return states(c);
    }
    Prediction *reinforce(Context &c, Byte symbol, bool promote) {
        auto s = locate(c, symbol);
        if (!s) return nullptr;
        if (!c.last) {
            if (s->weight < 32) ++s->weight;
        } else {
            if (promote && s != states(c) && s->weight >= s[-1].weight) {
                swap(*s, s[-1]);
                --s;
            }
            if (s->weight < 115) {
                s->weight += 2;
                c.total(c.total() + 2);
            }
        }
        return s;
    }
    // A link into the history becomes a chain of single-symbol contexts
    // when the continuation is seen a second time.
    U32 materialize(U32 at, Prediction &hit, bool skip, Prediction *touched) {
        U32 branch = hit.link();
        Prediction *pending[66];
        unsigned n = 0;
        if (!skip) pending[n++] = &hit;
        while (context(at).parent) {
            at = context(at).parent;
            auto &c = context(at);
            auto s = touched ? touched : locate(c, hit.value);
            if (!s) return 0;
            if (zip && !touched) {
                if (c.last) {
                    if (s->weight < 115) {
                        ++s->weight;
                        c.total(c.total() + 1);
                    }
                } else if (c.parent && !context(c.parent).last && s->weight < 24)
                    ++s->weight;
            }
            touched = nullptr;
            if (s->link() != branch) {
                at = s->link();
                if (!at || at > units) {
                    broken = true;
                    return 0;
                }
                break;
            }
            if (n == 66) {
                broken = true;
                return 0;
            }
            pending[n++] = s;
        }
        if (!n) return at;
        if (branch < history || branch - history >= written) {
            broken = true;
            return 0;
        }
        Byte next = space.p[branch - history];
        auto &basis = context(at);
        unsigned w = basis.slot.weight;
        if (basis.last) {
            auto s = locate(basis, next);
            if (!s) return 0;
            unsigned a = s->weight - 1, b = basis.total() - basis.count() - a + unsigned(zip);
            if (!b) {
                broken = true;
                return 0;
            }
            if (2 * a <= b)
                w = 1 + (5 * a > b);
            else if (zip)
                w = 1 + (a + 2 * b - 3) / b;
            else
                w = 2 + (2 * a + b - 1) / (2 * b);
        }
        while (n) {
            auto id = allocate(1, true);
            if (!id) return 0;
            auto &child = *::new (address(id)) Context{};
            child.parent = at;
            child.tags = Byte((hit.value >= 64 ? 16 : 0) | (next >= 64 ? 8 : 0));
            child.slot.value = next;
            child.slot.weight = Byte(w);
            child.slot.link(branch + 1);
            pending[--n]->link(id);
            at = id;
        }
        return at;
    }
    U32 shorter(U32 where, Prediction &hit, Prediction *touched) {
        auto at = where;
        auto s = &hit;
        while (true) {
            ++missing;
            s->link(history + written);
            if (!context(at).parent) return at;
            at = context(at).parent;
            s = touched ? touched : reinforce(context(at), hit.value, false);
            if (!s) return 0;
            touched = nullptr;
            if (s->link()) break;
        }
        U32 result = s->link();
        if (result >= history) result = materialize(at, *s, false, nullptr);
        if (missing == 1 && current == where) {
            hit.link(result);
            --written;
        }
        return result;
    }
    bool insert(Context &c, unsigned alphabet, unsigned base, Prediction hit, U32 link) {
        unsigned n = c.count(), sum;
        if (n == 256) {
            broken = true;
            return false;
        }
        if (n == 1) {
            auto ref = allocate(1);
            if (!ref) return false;
            auto list = ::new (address(ref)) Prediction[2];
            list[0] = c.slot;
            list[0].weight = Byte(list->weight < 30 ? list->weight * 2 : 120);
            c.slot.link(ref);
            sum = list->weight + initialEscape + (alphabet > 3);
        } else {
            if (!resize(c, n, n + 1)) return false;
            sum = c.total();
            if (zip)
                sum += 3 * (n - 1) + 1 < alphabet - 1;
            else
                sum += (2 * n < alphabet) + 2 * ((4 * n <= alphabet) && (sum <= 8 * n));
        }
        unsigned scaled = 2 * (sum + 6) * hit.weight, denom = base + sum;
        if (scaled < 6 * denom) {
            hit.weight = Byte(1 + (scaled > denom) + (scaled >= 4 * denom));
            sum += zip ? 4 : 3;
        } else {
            unsigned v = scaled - unsigned(zip);
            hit.weight = Byte(4 + (v >= 9 * denom) + (v >= 12 * denom) + (v >= 15 * denom));
            sum += hit.weight;
        }
        hit.link(link);
        ++c.last;
        c.total(sum);
        states(c)[n] = hit;
        if (zip && hit.value >= 64) c.tags |= 8;
        return true;
    }
    bool advance(U32 where, Prediction &hit) {
        auto successor = hit.link();
        if (!missing && successor && successor < history) {
            current = successor;
            return true;
        }
        auto &basis = context(where);
        Prediction *touched = nullptr;
        if (hit.weight < 31 && basis.parent) {
            touched = reinforce(context(basis.parent), hit.value, true);
            if (!touched) return false;
        }
        if (!missing && successor) {
            current = materialize(where, hit, true, touched);
            if (!current) return false;
            hit.link(current);
            return true;
        }
        space.p[written++] = hit.value;
        if (space.p + written >= address(bottom)) return false;
        auto link = history + written;
        if (!successor && !zip) {
            hit.link(link);
            successor = where;
        } else {
            if (!successor)
                successor = shorter(where, hit, touched);
            else if (successor >= history)
                successor = materialize(where, hit, false, touched);
            if (!successor) return false;
            if (!--missing) {
                link = successor;
                written -= current != where;
            }
        }
        unsigned base = basis.total() - basis.count() + 1 - hit.weight;
        for (; current != where; current = context(current).parent) {
            if (!current) {
                broken = true;
                return false;
            }
            if (!insert(context(current), basis.count(), base, hit, link)) return false;
        }
        current = successor;
        return true;
    }
    Estimate *estimator(Context &c, unsigned excluded) {
        if (!c.parent) return nullptr;
        auto parentSize = context(c.parent).count();
        unsigned n = c.count(), left = n - excluded;
        if (zip) {
            auto index = c.tags + (c.total() > 11 * n) + 2 * (2 * n < parentSize + excluded);
            return &escape[groups[n + 1] - 3][index];
        }
        unsigned index = (left < parentSize - n) + 2 * (c.total() < 11 * n) +
                         4 * (excluded > left) + 8 * (lastValue >= 64);
        return &escape[groups[left - 1]][index];
    }
    int accept(U32 at, Prediction *p, bool escaped) {
        auto &c = context(at);
        lastValue = p->value;
        if (!c.last) {
            previous = 1;
            ++streak;
            if (p->weight < (zip ? 196 : 128)) ++p->weight;
        } else {
            auto list = states(c);
            previous = (!escaped && p == list && 2u * p->weight + unsigned(zip) > c.total());
            if (escaped)
                streak = initialStreak;
            else
                streak += previous;
            p->weight += 4;
            c.total(c.total() + 4);
            if (!escaped && p != list && p->weight > p[-1].weight) {
                swap(*p, p[-1]);
                --p;
            }
            if (p->weight > 124) p = rescale(c, p);
            if (!p) return -2;
        }
        int result = lastValue;
        if (!advance(at, *p)) {
            if (broken) return -2;
            restart();
        }
        return result;
    }
    int symbol(Interval &range) {
        U32 at = current;
        bool masked[256]{};
        unsigned excluded = 0;
        for (;;) {
            auto &c = context(at);
            auto list = states(c);
            if (!c.last) {
                if (!c.parent || !list->weight || excluded) return -2;
                unsigned parentSize = context(c.parent).count();
                unsigned column = previous + ((streak >> 31) * 32) +
                                  (parentSize == 1    ? 0
                                   : parentSize == 2  ? 2
                                   : parentSize <= 11 ? 4
                                                      : 6);
                column += zip ? c.tags : 8 * (lastValue >= 64) + 16 * (list->value >= 64);
                unsigned row = zip ? groups[list->weight - 1] : list->weight - 1;
                if (row >= 128 || column >= 64) return -2;
                auto &prob = binary[row][column];
                U32 split = (range.width >> 14) * prob;
                prob -= U16((prob + 32) >> 7);
                bool match = range.value < split;
                if (match) {
                    prob += 128;
                    if (!range.select(0, split)) return -2;
                    return accept(at, list, false);
                }
                constexpr Byte adjustment[]{25, 14, 9, 7, 5, 5, 4, 4, 4, 3, 3, 3, 2, 2, 2, 2};
                if (prob >= 16384) return -2;
                initialEscape = adjustment[prob >> 10];
                auto all = zip ? (range.width & ~16383u) : range.width;
                if (!range.select(split, all - split)) return -2;
            } else {
                unsigned scale = c.total();
                Estimate *estimate = nullptr;
                if (excluded) {
                    if (excluded >= c.count()) return -2;
                    if (c.last != 255) estimate = estimator(c, excluded);
                    scale = estimate ? estimate->escape() : 1;
                    for (unsigned i = 0; i < c.count(); ++i)
                        if (!masked[list[i].value]) scale += list[i].weight;
                }
                unsigned total = zip ? min(range.width, scale) : scale;
                if (!total || range.width < total) return -2;
                U32 step = range.width / total, offset = range.value / step;
                if (offset >= total) return -2;
                unsigned cursor = 0;
                for (unsigned i = 0; i < c.count(); ++i) {
                    auto &candidate = list[i];
                    if (masked[candidate.value]) continue;
                    if (offset < cursor + candidate.weight) {
                        if (!range.select(step * cursor, step * candidate.weight)) return -2;
                        if (estimate) estimate->success();
                        return accept(at, &candidate, excluded != 0);
                    }
                    cursor += candidate.weight;
                }
                if (cursor >= total || !range.select(cursor * step, (total - cursor) * step))
                    return -2;
                if (estimate) estimate->sum += U16(scale);
            }
            excluded = c.count();
            previous = 0;
            for (unsigned i = 0; i < excluded; ++i) masked[list[i].value] = true;
            do {
                if (!context(at).parent) return -1;
                at = context(at).parent;
                ++missing;
            } while (context(at).count() == excluded);
        }
    }
};
} // namespace
bool unpack_ppmd(const Byte *input, size_t bytes, Byte *out, size_t length, const Byte *properties,
                 const Channel &job) {
    bool zip = !properties;
    unsigned depth;
    U32 memory;
    if (zip) {
        if (bytes < 6) return false;
        unsigned params = input[0] + 256 * input[1];
        if ((params >> 12) > 1) return false;
        depth = (params & 15) + 1;
        memory = (((params >> 4) & 255) + 1) << 20;
        input += 2;
        bytes -= 2;
    } else {
        depth = properties[0];
        memory = 0;
        for (int i = 4; i >= 1; --i) memory = memory * 256 + properties[i];
    }
    if (depth < 2 || depth > 64 || memory < 2048 || memory > (1u << 30)) return false;
    Interval range{input, input + bytes, zip};
    Predictor model{};
    model.zip = zip;
    if (!range.begin() || !model.space.get(memory)) return false;
    model.initialize(depth);
    for (size_t i = 0; i < length; ++i) {
        if (!(i & 4095) && job.cancelled()) return false;
        int value = model.symbol(range);
        if (value < 0) return false;
        out[i] = Byte(value);
    }
    if (zip && model.symbol(range) != -1) return false;
    return range.value == 0 && range.src == range.end;
}
} // namespace files
