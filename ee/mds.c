/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright (C) 2026 Trevor792221
   PS2 linking exception: see LICENSE-EXCEPTION.md */
#include <string.h>
#include "mds.h"

#define GAP 40            /* ms between packets */
#define TIMEOUT 600       /* ms to wait for a reply */
#define RECHECK 3500      /* ms before asking again about titles the deck said don't exist */
#define RETOC 10000        /* ms between checks, while stopped, that it's still the same disc */
#define SILENCE 4500       /* ms without a word from the deck, which is asked something every second */
#define QN 16

mds_t mds;
static mds_send_fn send_;
static mds_log_fn log_;
typedef struct { unsigned char p[12]; int len, isname, trk; } pkt_t;
static pkt_t q[QN], cur;
static int qh, qt, waiting, link_;
static unsigned sent_at, last_tx, last_status, remote_at;
static int want_toc, want_disc, want_time, toc_tries, rem_tries;
static unsigned toc_at, name_at;       /* earliest time for the next request of each kind */
static unsigned char tries[MDS_MAXTRK + 1], nonames[MDS_MAXTRK + 1];   /* index 0 is the disc title */
static unsigned char doubt[MDS_MAXTRK + 1];       /* title came with an unexpected track number */
static short endlen[MDS_MAXTRK + 1];       /* length at which a title seemed to end without an end mark */
static unsigned char endseen[MDS_MAXTRK + 1];     /* how many times in a row */
static int parts_work;                     /* later pieces are numbered 2, 3, 4... as the manual shows */
static unsigned time_at;                   /* last elapsed-time message */
static unsigned heard_at;                  /* last time the deck said anything */
static unsigned slow_at;
static unsigned len_at;                    /* track lengths: earliest next request */
static unsigned sweep_at;
static int lastlen, lenfails, lensweep, lensweeps, lenmode;
static int probe;                          /* while connecting: 0 ask for status next, 1 take control next */
static int lastname, playprobe, tp_retry, tn_works, lastpart;
static unsigned noname_at;                 /* when the deck last said a title doesn't exist */
static unsigned char rx[32], lasttx[12];
static int rxn, lasttxlen, namepos;
static unsigned rxtime;

static int same(const unsigned char *a, const unsigned char *b, int n) { return memcmp(a, b, n) == 0; }
static void note(const char *s, unsigned now) { mds.note = s; mds.notetime = now; }

static void forget_disc(void)
{
    memset(mds.name, 0, sizeof(mds.name));
    memset(mds.namestate, NAME_NEED, sizeof(mds.namestate));
    mds.disc[0] = 0; mds.discstate = NAME_NEED;
    mds.first = mds.last = mds.totmin = mds.totsec = 0;
    mds.track = mds.min = mds.sec = 0;
    mds.toc = 0; mds.remmin = -1; mds.remsec = 0;
    toc_tries = rem_tries = 0;
    memset(tries, 0, sizeof(tries)); memset(nonames, 0, sizeof(nonames)); memset(doubt, 0, sizeof(doubt)); memset(endlen, 0, sizeof(endlen)); memset(endseen, 0, sizeof(endseen));
    lastname = playprobe = 0;
    memset(mds.len, 0xFF, sizeof(mds.len));
    lastlen = lenfails = lensweep = lensweeps = 0;
}

/* The deck only reports time played; Sony's manual says to work out the rest from the track lengths. */
int mds_left(int disc)
{
    int i, left, sum = 0, after = 0, t = mds.track;
    if (t < 1 || t > mds.last || mds.len[t] < 0) return -1;
    left = mds.len[t] - (mds.min * 60 + mds.sec);
    if (left < 0) left = 0;
    if (!disc) return left;
    for (i = 1; i <= mds.last; i++) {
        if (mds.len[i] < 0) return -1;
        sum += mds.len[i];
        if (i > t) after += mds.len[i];
    }
    /* lengths come in whole seconds, so on a long disc they add up to a little less than the disc's total: share that out */
    if (sum > 0) after += (int)((long long)(mds.totmin * 60 + mds.totsec - sum) * after / sum);
    return left + (after > 0 ? after : 0);
}

int mds_blank(void) { return mds.remote && mds.tocread && mds.toc && !mds.last && mds.mode != MODE_EJECT; }

/* no track count: ask again in case the deck was busy, then take the disc as empty */
static void toc_failed(unsigned now)
{
    if (mds.toc == 1) { want_toc = 1; toc_at = now + RETOC; return; }        /* only a routine recheck */
    if (++toc_tries < 5) { want_toc = 1; toc_at = now + 1000; }
    else { mds.toc = 2; want_toc = 1; toc_at = now + 5000; }     /* keep checking now and then */
}
static int asked(int a, int b) { return waiting && cur.p[4] == a && cur.p[5] == b; }

static void len_failed(unsigned now)
{
    lenfails++;
    len_at = now + (lenfails < 6 ? 700 : 10000);           /* long enough for a late reply to have come and gone */
}

static void reset(void)
{
    qh = qt = waiting = rxn = tn_works = probe = 0;
    last_tx -= 10000;
    want_toc = want_disc = want_time = 0;
    memset(&mds, 0, sizeof(mds));
    mds.mode = MODE_UNKNOWN;
    forget_disc();
}

void mds_init(mds_send_fn s, mds_log_fn l) { send_ = s; log_ = l; link_ = 0; reset(); }
void mds_link(int up) { if (up != link_) { link_ = up; reset(); } }

static void build(pkt_t *k, const unsigned char *d, int n)
{
    memset(k, 0, sizeof(*k));
    k->p[0] = 0x7E; k->p[1] = n + 5; k->p[2] = 0x05; k->p[3] = 0x47;
    memcpy(k->p + 4, d, n);
    k->p[4 + n] = 0xFF;
    k->len = n + 5;
}

static int push(const unsigned char *d, int n)
{
    int nx = (qh + 1) % QN;
    if (!mds.remote || nx == qt) return -1;
    build(&q[qh], d, n);
    qh = nx;
    return 0;
}

int mds_cmd2(int a, int b) { unsigned char d[2]; d[0] = a; d[1] = b; return push(d, 2); }
void mds_ff_release(void) { unsigned char d[1] = { 0 }; push(d, 1); }
int mds_play_track(int n)
{
    unsigned char d[4] = { 0x03, 0x42, 0x01, 0 };
    if (n < 1 || n > 255) return -1;
    d[3] = n;
    tp_retry = 1;
    return push(d, 4);
}

static int transmit(const pkt_t *k, unsigned now)
{
    memcpy(lasttx, k->p, k->len); lasttxlen = k->len;
    if (log_) log_(1, k->p, k->len);
    last_tx = now;
    return send_(k->p, k->len) < 0 ? -1 : 0;
}

void mds_remote_off(void)
{
    static const unsigned char off[2] = { 0x10, 0x04 };
    pkt_t k;
    if (!mds.remote) return;
    build(&k, off, 2);
    transmit(&k, last_tx);
}

/* ---- names ---- */
static void name_done(int st)
{
    if (cur.trk) mds.namestate[cur.trk] = st; else mds.discstate = st;
    waiting = 0;
}

/* A deck that is still spinning down after being stopped answers late, refuses or stays silent.
   That says nothing about the title, so wait a little and ask again. */
static void name_failed(unsigned now)
{
    int t = cur.trk, st;
    waiting = 0;
    if (mds.mode != MODE_STOP) playprobe++;
    else if (tries[t] < 255) tries[t]++;
    if (nonames[t] && tries[t] >= 10) nonames[t]++;
    st = nonames[t] ? NAME_NONE : tries[t] >= 10 ? NAME_NONE : NAME_NEED;
    if (t) mds.namestate[t] = st;
    else { mds.discstate = st; want_disc = st == NAME_NEED; }
    name_at = now + (tries[t] < 4 ? 700 : 1500);
}

static void name_data(const unsigned char *d, int n, unsigned now)
{
    char *t = cur.trk ? mds.name[cur.trk] : mds.disc;
    int i;
    if (!namepos) t[0] = 0;
    for (i = 0; i < n; i++) {
        if (d[i] == 0) { name_done(NAME_HAVE); return; }
        if (namepos < MDS_NAMELEN - 1) { t[namepos++] = d[i]; t[namepos] = 0; }
    }
    sent_at = now;                 /* full packet: wait for a continuation */
}

/* ---- connection ---- */
static void attach(unsigned now)
{
    int i;
    mds.remote = 1; remote_at = now;
    waiting = 0; qh = qt = 0;
    want_time = want_toc = 1; toc_at = now;
    /* whatever was being asked when the link went down has to be asked again */
    for (i = 1; i <= MDS_MAXTRK; i++) if (mds.namestate[i] == NAME_ASKED) mds.namestate[i] = NAME_NEED;
    if (mds.discstate != NAME_HAVE) want_disc = 1;
    last_status = now - 10000;
    name_at = now + 300;
}

/* The deck was switched off, unplugged, or dropped out of remote mode. */
static void lost(unsigned now)
{
    mds.remote = 0;
    waiting = 0; qh = qt = 0;
    probe = 0; last_tx = now - 1000 + GAP;         /* ask how it is almost at once */
}

/* ---- replies ---- */
static void packet(const unsigned char *p, int len, unsigned now)
{
    const unsigned char *d = p + 4;
    int n = len - 5, op, i;
    if (log_) log_(0, p, len);
    if (p[0] == 0x7E) {            /* the deck never sends 7E */
        if (len == lasttxlen && same(p, lasttx, len)) { mds.echo = 1; note("Loopback: adapter works", now); }
        return;
    }
    mds.heard = 1; mds.echo = 0; heard_at = now;
    if (n < 2) return;
    op = d[0] << 8 | d[1];

    if (op == 0x1003) {
        if (!mds.remote) {
            attach(now);
            forget_disc(); mds.tocread = 0;            /* could be another disc by now; status will tell */
            note("Remote control on", now);
        }
        return;
    }
    if (!mds.remote) {
        /* A status reply means the deck is still in remote mode, say after a loose cable or a restart of
           the PS2. Carry on without REMOTE ON, which would stop the music. */
        if (op == 0x2020) { attach(now); note("Reconnected", now); }
        else { if (op == 0x4003 && probe) last_tx = now - 700 + GAP; return; }
    }
    if (op == 0x1004) { mds.remote = 0; waiting = 0; return; }

    /* these arrive unprompted during playback, so they don't answer a pending request */
    if (op == 0x2051) time_at = now;
    if (op == 0x2051 && n >= 6) { mds.track = d[2]; mds.min = d[4]; mds.sec = d[5]; return; }

    if ((op == 0x2048 || op == 0x2049 || op == 0x204A || op == 0x204B) && n >= 4) {
        int first = op == 0x2048 || op == 0x204A, fordisc = op < 0x204A;
        if (!waiting || !cur.isname || fordisc != !cur.trk) return;      /* late, or for something else */
        if (first && !fordisc) {
            /* The third byte should be the track number. Believe it once it has been right for a track
               other than 1, and from then on drop replies that belong to an earlier request. */
            if (d[2] == cur.trk && cur.trk > 1 && !tn_works) {
                int i;
                tn_works = 1;
                for (i = 1; i <= mds.last; i++) if (doubt[i] && i != cur.trk) mds.namestate[i] = NAME_NEED;   /* recheck */
            }
            if (tn_works && d[2] != cur.trk) return;
            doubt[cur.trk] = d[2] != cur.trk;
        }
        if (first) namepos = 0;
        else {
            if (!namepos || d[2] == lastpart) return;        /* tail of an older title, or a repeat */
            if (lastpart < 0 && d[2] == 2) parts_work = 1;
            if (parts_work && d[2] != (lastpart < 0 ? 2 : (lastpart + 1) & 255)) { name_failed(now); return; }    /* a piece went missing */
        }
        lastpart = first ? -1 : d[2];
        name_data(d + 3, n - 3, now);
        return;
    }
    if (op == 0x2085 || op == 0x2086) {
        if (waiting && cur.isname) {
            nonames[cur.trk]++;                /* checked once more later, in case the deck was busy */
            name_done(NAME_NONE);
            noname_at = now;
        }
        return;
    }

    if (op == 0x2062 && n >= 6) {
        /* it doesn't say which track it's for, so it only counts as the answer to the request just made */
        if (!asked(0x20, 0x45)) return;
        waiting = 0; lenfails = 0; len_at = now;
        i = cur.p[7];
        if (i <= mds.last) mds.len[i] = d[4] * 60 + d[5];
        return;
    }

    if (op == 0x2089) { if (asked(0x20, 0x44)) { waiting = 0; toc_failed(now); } return; }

    if (op == 0x4003 && asked(0x20, 0x20)) { lost(now); return; }      /* always allowed, unless remote mode is off */

    if (op == 0x4003 || op == 0x4001) {
        if (asked(0x20, 0x44)) toc_failed(now);
        if (asked(0x20, 0x45)) len_failed(now);
        if (waiting && cur.isname) {
            name_failed(now);
        } else if (asked(0x03, 0x42) && tp_retry) {
            /* if the deck won't jump tracks while playing, stop it first */
            int t = cur.p[7];
            mds_cmd2(0x02, 0x02);
            mds_play_track(t);
            tp_retry = 0;
        } else if (waiting && cur.p[4] != 0x20 && cur.p[4] != 0x07) {
            note(op == 0x4003 ? "Deck can't do that right now" : "Deck doesn't know that command", now);
        }
        waiting = 0;
        return;
    }

    if (op == 0x2020 && n >= 7) {
        int m = d[2] & 15, toc = d[3] >> 7;
        if (d[2] & 0x10) m = MODE_UNKNOWN;             /* powered off */
        if (toc && !mds.tocread) { want_toc = want_disc = 1; toc_at = now; }
        if (!toc && mds.tocread) forget_disc();
        mds.tocread = toc; mds.mode = m;
        mds.recordable = d[3] >> 5 & 1;
        if (d[6] && d[6] != mds.track) { mds.track = d[6]; mds.min = mds.sec = 0; }
        if (m == MODE_STOP) mds.min = mds.sec = 0;
    } else if (op == 0x2060 && n >= 7) {
        int t = mds.track, m = mds.min, s = mds.sec;
        want_toc = 1; toc_at = now + RETOC;
        if (mds.toc == 1 && mds.first == d[3] && mds.last == d[4] && mds.totmin == d[5] && mds.totsec == d[6]) {
            if (!(waiting && (cur.isname || asked(0x20, 0x45)))) waiting = 0;
            return;
        }
        forget_disc();
        mds.toc = 1; mds.track = t; mds.min = m; mds.sec = s; want_disc = 1;
        mds.first = d[3]; mds.last = d[4]; mds.totmin = d[5]; mds.totsec = d[6];
    } else if (op == 0x2054 && n >= 5) { mds.remmin = d[3]; mds.remsec = d[4]; }
    else if (op == 0x0201) mds.mode = MODE_PLAY;
    else if (op == 0x0202) mds.mode = MODE_STOP;
    else if (op == 0x0203) mds.mode = MODE_PAUSE;
    else if (op == 0x0240) { mds.mode = MODE_EJECT; mds.tocread = 0; forget_disc(); }
    if (!(waiting && (cur.isname || asked(0x20, 0x45)))) waiting = 0;
}

void mds_rx(unsigned char b, unsigned now)
{
    if (rxn && now - rxtime > 200) rxn = 0;            /* half a packet, then silence */
    rxtime = now;
    if (rxn == 0 && b != 0x6F && b != 0x7E) return;
    rx[rxn++] = b;
    if (rxn == 2 && (b < 6 || b > 32)) { rxn = 0; return; }
    if (rxn > 2 && rxn == rx[1]) {
        int len = rxn;
        rxn = 0;
        if (b == 0xFF && rx[2] == 0x05 && rx[3] == 0x47) packet(rx, len, now);
    }
}

/* Track lengths: the current one first, then the rest, but titles go before those while the deck is stopped. */
static int want_len(unsigned now)
{
    int i, n, sum = 0, t = mds.track, off;
    if (!lenfails && t >= 1 && t <= mds.last && mds.len[t] < 0) return t;
    if (mds.mode == MODE_STOP ? mds.namesleft || want_disc : mds.mode != MODE_PLAY && mds.mode != MODE_PAUSE) return 0;
    for (n = 0; n < mds.last; n++) {
        i = (lastlen + n) % mds.last + 1;
        if (mds.len[i] < 0) return i;
        sum += mds.len[i];
    }
    /* All in: they should add up to the disc's own total, give or take the rounding. If they don't, a late reply
       was taken for another track's, so go round once more: twice straight away, then once a minute. */
    if (!lensweep) {
        off = mds.totmin * 60 + mds.totsec - sum;
        if (off < 0) off = -off;
        if (off <= mds.last + 2 || (lensweeps >= 2 && (int)(now - sweep_at) < 0)) return 0;
        if (lensweeps < 2) lensweeps++;
        lensweep = mds.last; sweep_at = now + 60000;
    }
    lensweep--;
    return lastlen % mds.last + 1;
}

/* Pick background work when the user isn't asking for anything. */
static int background(unsigned now)
{
    unsigned char d[4];
    int i, n;
    d[0] = 0x20;
    if (now - last_status >= 1000) { last_status = now; d[1] = 0x20; build(&cur, d, 2); return 1; }
    /* the manual says elapsed time can't be enabled straight after remote ON */
    if (mds.mode == MODE_PLAY && now - time_at > 4000) want_time = 1;       /* the clock has stopped: ask again */
    if (want_time && now - remote_at > 1000) { want_time = 0; time_at = now; d[0] = 7; d[1] = 0x10; build(&cur, d, 2); return 1; }
    if (!mds.tocread) return 0;
    if (want_toc && (int)(now - toc_at) >= 0 && (mds.toc != 1 || mds.mode == MODE_STOP)) { toc_at = now + 2000; d[1] = 0x44; d[2] = 1; build(&cur, d, 3); return 1; }
    if (lenmode != mds.mode) { lenmode = mds.mode; if (lenfails) { lenfails = 1; len_at = now; } }     /* it may be allowed now */
    if (mds.toc == 1 && mds.last && (int)(now - len_at) >= 0 && (i = want_len(now))) {
        d[1] = 0x45; d[2] = 1; d[3] = i; lastlen = i; build(&cur, d, 4); return 1;
    }
    if ((int)(now - name_at) < 0) return 0;
    if (mds.mode == MODE_PLAY || mds.mode == MODE_PAUSE) {
        /* Sony says titles are only given in stop mode. Try the current one twice anyway: harmless,
           and useful if the deck turns out to be more generous than its manual. */
        i = mds.track;
        if (playprobe >= 2 || i < 1 || i > mds.last || mds.namestate[i] != NAME_NEED) return 0;
        goto ask;
    }
    if (mds.mode != MODE_STOP) return 0;
    if (mds_blank() && mds.recordable && mds.remmin < 0 && rem_tries < 3) {
        rem_tries++; d[1] = 0x54; d[2] = 1; build(&cur, d, 3); return 1;
    }
    if (want_disc) {
        want_disc = 0; d[1] = 0x48; d[2] = 1; build(&cur, d, 3);
        cur.isname = 1; namepos = 0; return 1;
    }
    if (!mds.last) return 0;
    if (!mds.namesleft && now - noname_at >= RECHECK && mds.discstate == NAME_NONE && nonames[0] == 1) { want_disc = 1; return 0; }
    /* go round the tracks so one stubborn title can't hold up the rest; unnamed ones get a second look at the end */
    for (n = 0; n < (now - noname_at >= RECHECK ? 2 : 1) * mds.last; n++) {
        i = (lastname + n) % mds.last + 1;
        if (n < mds.last ? mds.namestate[i] == NAME_NEED : mds.namestate[i] == NAME_NONE && nonames[i] == 1) goto ask;
    }
    /* titles given up on during a bad spell: one more go every so often */
    if (now - slow_at > 5000) {
        slow_at = now;
        if (mds.discstate == NAME_NONE && !nonames[0]) { want_disc = 1; return 0; }
        for (n = 0; n < mds.last; n++) {
            i = (lastname + n) % mds.last + 1;
            if (mds.namestate[i] == NAME_NONE && !nonames[i]) goto ask;
        }
    }
    return 0;
ask:
    d[1] = 0x4A; d[2] = i; build(&cur, d, 3);
    cur.isname = 1; cur.trk = lastname = i; namepos = 0;
    if (mds.namestate[i] == NAME_NEED) mds.namestate[i] = NAME_ASKED;
    return 1;
}

void mds_tick(unsigned now)
{
    static const unsigned char on[2] = { 0x10, 0x03 };
    if (!link_) return;
    if (!mds.remote) {
        static const unsigned char ask[2] = { 0x20, 0x20 };
        if (now - last_tx >= (probe ? 700 : 1000)) { pkt_t k; build(&k, probe ? on : ask, 2); probe = !probe; transmit(&k, now); }
        return;
    }
    if (now - heard_at > SILENCE) { lost(now); return; }
    if (waiting) {
        /* some commands get no reply: don't let them hold up the next button press */
        unsigned limit = qt != qh ? (cur.isname ? 150 : 100) : TIMEOUT;
        if (now - sent_at < limit) return;
        if (cur.isname && namepos && limit == TIMEOUT) {
            /* Either the title is exactly 16, 32... characters, or its last piece was lost. Three equal answers settle it. */
            if (endlen[cur.trk] != namepos) { endlen[cur.trk] = namepos; endseen[cur.trk] = 0; }
            if (++endseen[cur.trk] >= 3) name_done(NAME_HAVE);
            else { name_failed(now); name_at = now + GAP; }
        }
        else if (cur.isname) name_failed(now);
        else if (asked(0x20, 0x44)) toc_failed(now);
        else if (asked(0x20, 0x45)) len_failed(now);
        waiting = 0;
    }
    {
        int i;
        mds.namesleft = 0;
        for (i = 1; i <= mds.last; i++) mds.namesleft += mds.namestate[i] == NAME_NEED || mds.namestate[i] == NAME_ASKED;
    }
    if (now - last_tx < GAP) return;
    if (qt != qh) {
        static int again;
        cur = q[qt];
        if (transmit(&cur, now) < 0 && ++again < 5) return;       /* a button press is worth another try */
        if (again >= 5) note("USB write failed", now);
        again = 0;
        qt = (qt + 1) % QN;
    } else {
        if (!background(now)) return;
        transmit(&cur, now);                                      /* these come round again by themselves */
    }
    sent_at = now;
    waiting = 1;
}

const char *mds_modename(void)
{
    switch (mds.mode) {
        case MODE_STOP: return "STOP";      case MODE_PLAY: return "PLAY";
        case MODE_PAUSE: return "PAUSE";    case MODE_EJECT: return "NO DISC";
        case MODE_REC: return "REC";        case MODE_RECPAUSE: return "REC PAUSE";
        case MODE_REHEARSAL: return "REHEARSE"; case MODE_NOPLAY: return "NO PLAY";
        default: return "---";
    }
}
