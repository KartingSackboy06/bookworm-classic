// vita_WebBrowserTask.cpp - OpenURL / "more games" links. The Vita has no in-game browser call wired up yet: log the request.
#include "WebBrowserTask.h"
#include "zuma_log.h"
#include <cstdio>

void WebBrowserTask::Show() { LaunchUri(this->Uri); }

void WebBrowserTask::LaunchUri(cs::Uri* uri)
{
    if (!uri) return;
    ZLOG("[web] OpenURL ignored on Vita: %s\n", uri->ToString().c_str());   // later: sceAppUtilLaunchWebBrowser
}
