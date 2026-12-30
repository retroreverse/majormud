/***************************************************************************
 *                                                                         *
 *   VDIROS.H                                                              *
 *                                                                         *
 *   Copyright (c) 1994-1997 Galacticomm, Inc.    All Rights Reserved.     *
 *                                                                         *
 *   Virtual Directory API Server for selected OS drives                   *
 *                                                                         *
 *                                        - RNStein  7/11/94               *
 *                                                                         *
 ***************************************************************************/

#include "vdir.h"

#ifndef __VDIROS_H
#define __VDIROS_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

extern CHAR * VDIREXP ospath;      /* Allowed drives (must be upper case)  */
extern GBOOL VDIREXP osdots;       /* show "." and ".." in file listing    */
extern struct vdirsvc VDIREXP vdiros; /* VDIRserver for OS subtree         */

GBOOL
canosvis(VOID);                    /* Exit point: can user view file names?*/

GBOOL
canosget(VOID);                    /* Exit point: can user read files      */

GBOOL
canosput(VOID);                    /* Exit point: can user write files     */

#ifdef __cplusplus
}; // extern "C"
#endif // __cplusplus

#endif // __VDIROS_H
