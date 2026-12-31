/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright (C) 2026 Trevor792221
   PS2 linking exception: see LICENSE-EXCEPTION.md */
/* Sony MDS-E12/E11/E52 RS-232C protocol. No PS2 dependencies, so it runs on a PC too. */
#ifndef MDS_H
#define MDS_H
#define MDS_MAXTRK 255
#define MDS_NAMELEN 201
enum { MODE_STOP, MODE_PLAY, MODE_PAUSE, MODE_EJECT, MODE_REC, MODE_RECPAUSE, MODE_REHEARSAL,
       MODE_NOPLAY = 15, MODE_UNKNOWN = 99 };
enum { NAME_NEED, NAME_ASKED, NAME_HAVE, NAME_NONE };
typedef struct {
    int remote;                   /* deck has confirmed remote ON */
    int echo;                     /* our own bytes came back: loopback plug or wrong wiring */
    int heard;                    /* any valid reply ever */
    int mode, tocread, track, min, sec;
    int toc;                      /* 0 not known yet, 1 track count received, 2 deck won't give one */
    int recordable, remmin, remsec;   /* time left to record; remmin is -1 until known */
    int first, last, totmin, totsec;
    char disc[MDS_NAMELEN];       /* titles are kept as the deck sent them; see title.h */
    int discstate;
    char name[MDS_MAXTRK + 1][MDS_NAMELEN];
    unsigned char namestate[MDS_MAXTRK + 1];
    short len[MDS_MAXTRK + 1];    /* playing time of each track in seconds, -1 until known */
    int namesleft;                /* titles still to be read */
    const char *note;             /* last thing worth telling the user */
    unsigned notetime;
} mds_t;
extern mds_t mds;
typedef int (*mds_send_fn)(const unsigned char *p, int len);
typedef void (*mds_log_fn)(int tx, const unsigned char *p, int len);
void mds_init(mds_send_fn send, mds_log_fn log);
void mds_link(int up);            /* adapter plugged / unplugged */
void mds_rx(unsigned char b, unsigned now);
void mds_tick(unsigned now);      /* call often; now in ms */
int mds_cmd2(int a, int b);       /* queue a two-byte command, e.g. 02 01 = PLAY */
int mds_play_track(int n);
void mds_ff_release(void);
void mds_remote_off(void);        /* sent at once, bypassing the queue */
int mds_left(int disc);           /* seconds left of the track, or of the track and all after it; -1 if not known */
int mds_blank(void);              /* disc is in and read, but has no tracks */
const char *mds_modename(void);
#endif
