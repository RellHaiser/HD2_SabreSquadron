// The server review's harness mode (ds_translate.py): the port compiled as the server calls functions that only the
// server build has (src/net/net_autorestart.cpp's watchdog). A client suite does not link them; these stand-ins do
// nothing. ds_translate.py adds this file to a suite's g++ lines unless the suite links net_autorestart.cpp itself
// (MinGW's weak definitions do not satisfy other objects' references, so they are plain ones). A suite that logs
// them itself (net/sess_diff.cpp) defines HD2_DS_OWN_AUTORESTART_FAKES.

#ifndef HD2_DS_OWN_AUTORESTART_FAKES
void WatchSession(const char *) {}
void UnwatchSession(const char *) {}
#endif
