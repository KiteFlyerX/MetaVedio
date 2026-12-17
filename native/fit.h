#pragma once
#include "drama.h"

int guideCount(int view);
const WCHAR *guideName(int view,int which);
BOOL guidesPlausible(const Guides *g,int view);
BOOL estimateGuides(const U32 *img,int view,Guides *g);
BOOL traceProfile(const U32 *img,const Guides *g,ProfileTrace *out);
int profileError(const Surface *s,const ProfileTrace *trace,Mark *projected);
BOOL applyGuides(Project *p,int i,int view);
BOOL assignReference(Project *p,int i,int view,U64 id);
U64 readReference(const WCHAR *path);
BOOL exportReference(const WCHAR *path,U64 id);
BOOL fitDialog(HWND owner,Project *p,int i,BOOL test);
void pictureCamera(Camera *c,int cm,int direction,BOOL fullBody);
