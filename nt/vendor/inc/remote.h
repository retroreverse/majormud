/***************************************************************************
 *                                                                         *
 *   REMOTE.H                                                              *
 *                                                                         *
 *   Copyright (c) 1991-1997 Galacticomm, Inc.    All Rights Reserved.     *
 *                                                                         *
 *   Header file for use with Remote Sysop stuff                           *
 *                                                                         *
 *                               - S. Brinker & R. Skurnick 3/29/91        *
 *                                                                         *
 *                               (based upon Functions and Utilities by    *
 *                                A. Von Gauss, R. Skurnick, & S. Brinker) *
 *                                                                         *
 ***************************************************************************/

#ifndef __REMOTE_H
#define __REMOTE_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#if defined(GCWINNT)
#ifdef __BUILDREMSYS
#define RSYEXP __export
#else // __BUILDREMSYS
#define RSYEXP __import
#endif // __BUILDREMSYS
#else // GWINNT
#define RSYEXP
#endif // GCWINNT

#ifndef UNIX
#include <sys/stat.h>
#endif                             /* UNIX                                 */

#define FNDSIZE      64            /* file name size for dos activity      */

extern INT rmsyst;                 /* remote sysop state number            */

extern INT WGSEXP kilipg;          /* kill-system command in progress      */
extern INT WGSEXP errcod;          /* MS-DOS exit codes (for batch files)  */
extern INT WGSEXP kilsrc;          /* kill-command source (-1=cons, -2=MCU,*/
                                   /* -3=timed event, >=0=chan #)          */
extern INT WGSEXP kilctr;          /* kill-system in this many minutes     */
extern INT WGSEXP rsetop;          /* reset option: busy=B; no-answer=N    */
extern INT WGSEXP chnemd;          /* channel currently being emulated     */
extern INT WGSEXP rmtsys;          /* remote sysop emul channel (-1 if no) */
extern HMCVFILE RSYEXP rsymb;      /* Exported Message Block pointer       */
extern INT RSYEXP rsykil;          /* Export kill timer                    */
extern ULONG RSYEXP trkflgs;       /* Export tracking flags                */

struct rsysop {                    /* "remote Sysop" data structure        */
     FILE *sfp;                    /*   DOS functions source file pointer  */
     FILE *dfp;                    /*   DOS functions dest. file pointer   */
     LONG fpos;                    /*   DOS functions file position        */
     INT chan;                     /*   scratch channel number             */
     INT rkilctr;                  /*   kilctr for this remote sysop       */
     INT flags;                    /*   bit flags for remote sysop         */
     INT genctr;                   /*   general purpose counter            */
     CHAR dftinp;                  /*   default character handler input    */
     struct usracc acc;            /*   scratch userid buffer              */
     struct ffblk dirblk;          /*   structure used for directory lists */
     CHAR sfname[FNDSIZE];         /*   file name 1 for general use        */
     CHAR dfname[FNDSIZE];         /*   file name 2 for general use        */
     struct clstab *cltptr;        /*   pointer to class table element     */
     CHAR text[MTXSIZ];            /*   general purpose text area          */
};

#define CRTCLS      1              /*   remote sysop is creating a class   */
#define EDTCLS      2              /*   remote sysop is editing a class    */
#define EDTKYR      4              /*   remote sysop is editing a keyring  */

#define rsyptr ((struct rsysop *)vdaptr)
#define remoff(u) ((struct rsysop *)vdaoff(u))

/* REMSYS.C 23/05/92 14.20.58 */
VOID EXPORT init__remsys(VOID);
GBOOL account(VOID);
VOID rcpydat(VOID);
VOID dspsts(VOID);
VOID dspmdu(VOID);
VOID dspsaa(VOID);
VOID dspcus(VOID);
VOID acsthn(VOID);
VOID emuinp(INT hangup);
VOID clremu(INT unum);
VOID updaxs(VOID);
VOID bgnmon(INT msg,ULONG wch);
VOID rblwof(INT msg);
VOID sisokq(VOID);
VOID dsponl(VOID);
VOID chkdat(INT date);
VOID chkcrd(LONG credits);
VOID xltescp(VOID);
VOID prfaxs(struct usracc *uacptr);
VOID clsfils(VOID);
INT fnamchk(CHAR *touse);
VOID shwdft(VOID);
VOID dspcll(VOID);

/* REMSYS2.C 23/05/92 13.56.52 */
VOID rsop62(VOID);
VOID rsop62a(VOID);
VOID rsop71(VOID);
VOID acczero(VOID);
INT acconex(VOID);
VOID clsrsy(VOID);
extern INT RSYEXP rsyevt(VOID);
INT emuinu(VOID);
INT wrdlen(CHAR *str);
INT anyaxs(struct usracc *uacptr);
VOID zaprsy(VOID);
extern INT ckfnams(CHAR *touse,CHAR *test);
SHORT dwedt11(SHORT flags);
SHORT dwedt12(SHORT flags);
SHORT dwedt13(SHORT flags);
SHORT dwedtj5(SHORT flags);
SHORT dwedtjj(SHORT flags);
VOID ntfysop(CHAR *audrec);
VOID EXPORT init__galrsy(VOID);
VOID rsprom(INT msg);
/* C/S function declarations */
VOID inicsrsy(VOID);
extern CHAR * RSYEXP stpname(CHAR *fname);
extern CHAR * RSYEXP makpath(CHAR *fname);
extern CHAR * RSYEXP stppath(CHAR *fname);
extern CHAR * RSYEXP fixfil(CHAR *fname);
extern GBOOL RSYEXP iswild(CHAR *fname);
extern CHAR * RSYEXP rtmfmt(ULONG ntval);

#ifdef __cplusplus
}; // extern "C"
#endif // __cplusplus

#endif                             /* __REMOTE_H                           */
