/***************************************************************************
 *                                                                         *
 *   MUDPORT.H                                                             *
 *                                                                         *
 *   Lets one source file build for Worldgroup 2 (DOS, Borland C++ 4.52)   *
 *   and Worldgroup 3 (Windows NT, Borland C++ 5.0).  The sources use the  *
 *   Worldgroup 3 names; for DOS they are mapped to the older ones here.   *
 *   Include after "gcomm.h" (and "majorbbs.h" in a DLL).                  *
 *                                                                         *
 **************************************************************************/

#ifdef GCWINNT

#define MUDPLAT "WG3NT"            /* platform part of the version string  */

extern DFAFILE* WGSEXP clsbb;      /* class database                       */

#else

#define MUDPLAT "WG"

#ifndef PHARLAP                    /* else PHAPI.H has declared them       */
typedef int SHORT;
typedef unsigned USHORT;
typedef unsigned long ULONG;
#endif
typedef int GBOOL;
#ifndef WGSEXP
#define WGSEXP
#endif
typedef FILE *HMCVFILE;

#define usroff(unum)  (&user[unum])

extern BTVFILE *clsbb;             /* class database                       */

#define dfaSetBlk     setbtv
#define dfaRstBlk     rstbtv
#define dfaAcqLock    obtbtvl
#define dfaAcqEQ(r,k,n)  obtbtvl(r,k,n,5,0)
#define dfaAcqGT(r,k,n)  obtbtvl(r,k,n,8,0)
#define dfaAcqGE(r,k,n)  obtbtvl(r,k,n,9,0)
#define dfaAcqLO(r,n) alobtv(r,n)
#define dfaAcqHI(r,n) ahibtv(r,n)
#define dfaAcqAbs(r,a,n) aabbtv(r,a,n)
#define dfaAbs        absbtv
#define dfaUpdateV    upvbtv
#define dfaInsertV    invbtv
#define dfaDelete     delbtv
#define dfaOpen(f,n,o) opnbtv(f,n)
#define dfaClose      clsbtv
#define dfaCountRec   cntrbtv
#define dfaQueryLO(n) qlobtv(n)
#define dfaQueryHI(n) qhibtv(n)
#define dfaQueryEQ(k,n) qeqbtv(k,n)
#define dfaQueryNX()  qnxbtv()
#define dfaQueryPR()  qprbtv()
#define dfaAbsRec(r,n) gcrbtv(r,n)
#define dfaStepLO(r)  slobtv(r)
#define dfaStepNX(r)  snxbtv(r)
#define dfaUpdate     updbtv
#define dfaInsert     insbtv
#define dfaInsertDup  dinsbtv
#define dfaUpdateDup  dupdbtv
#define DFAFILE       BTVFILE

#ifndef free                       /* GCOMM.H did not map free() to galfree() */
#define galmalloc     malloc
#define galfree       free
#endif

#define initvid()                  /* Windows NT only                      */
#define clsvid()
#define TRY
#define EXCEPT

#endif /* GCWINNT */
