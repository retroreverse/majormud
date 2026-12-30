/***************************************************************************
 *                                                                         *
 *   SECWEB.H                                                              *
 *                                                                         *
 *   Copyright 1997      Galacticomm, Inc.   All Rights Reserved.          *
 *                                                                         *
 *   Web Security User Tracking.                                           *
 *                                                                         *
 *                                                 - 3/25/97 N.C. Osterc   *
 *                                                                         *
 ***************************************************************************/

#ifndef __SECWEB_H
#define __SECWEB_H

#include <functional>
#include <vector>
#include <string>
using namespace std;

#define LINKSIZ 40
#define PWDSIZ 16
#define KEYLEN 16
#define MAXLINX 100

#if defined (GCWINNT)
#ifdef __BUILDSCWAH
#define SCWEXP _export
#else
#define SCWEXP _import
#endif // __BUILDSCWAH
#else
#define SCWEXP
#endif // GCWINNT

class EXPORT SecWeb {
public:
     SecWeb();                         // default constructor
     SecWeb(CHAR *uid, CHAR *link);
     ~SecWeb();
     CHAR *GetUid();
     CHAR *GetLink();
     GBOOL IsLinkOk(CHAR *uid, CHAR *link);
     VOID LinkIsOk(CHAR *uid, CHAR *link);

private:
     CHAR _uid[UIDSIZ];
     CHAR _link[LINKSIZ];
};

typedef vector< SecWeb*> SECVEC;

extern SECVEC SCWEXP usrSecVec;

extern DFAFILE* SCWEXP scwbb;

struct secwebdat {
     CHAR dpname[LINKSIZ];
     CHAR keynam[KEYLEN];
     CHAR psword[PWDSIZ];
};

/* SECWEB.C */
#ifdef __cplusplus
extern "C" {
#endif // __cplusplus
#ifdef __cplusplus
};
#endif // __cplusplus
#endif // __SECWEB_H

