/***************************************************************************
 *                                                                         *
 *   VDIRBBS.H                                                             *
 *                                                                         *
 *   Copyright (c) 1994-1997 Galacticomm, Inc.    All Rights Reserved.     *
 *                                                                         *
 *   Virtual Directory API Server for File Libraries, etc.                 *
 *                                                                         *
 *   Glue for getting:  FTP Server Daemon / Virtual Directory API          *
 *   to live with:  File Libraries / File Reservations Kernel.             *
 *   This is the only source file with references to both systems.         *
 *                                                                         *
 *                                        - RNStein  7/11/94               *
 *                                                                         *
 ***************************************************************************/

#include "vdir.h"

#ifndef __VDIRBBS_H
#define __VDIRBBS_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

extern CHAR * VDIREXP osvkey;      /* key required to view DOS sub-tree    */
extern CHAR * VDIREXP osgkey;      /* key required to read fm DOS sub-tree */
extern CHAR * VDIREXP ospkey;      /* key required to write to DOS sub-tree*/
extern CHAR * VDIREXP libkey;      /* extra key req for Library sub-tree   */
extern struct vdirsvc VDIREXP vdirlib; /* VDIRserver for Library sub-tree  */

#ifdef __cplusplus
}; // extern "C"
#endif // __cplusplus

#endif // __VDIRBBS_H
