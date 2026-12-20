#ifndef SASY_APPS_H
#define SASY_APPS_H

static const char app_paint_sm[] =
    "window \"paint\" 900 560\n"
    "canvas\n";

static const char app_monitor_sm[] =
    "window \"monitor\" 760 480\n"
    "loop {\n"
    "  clear #0B101E\n"
    "  text 24 18 \"SASY System Monitor\" #38BDF8 2\n"
    "  line 24 44 win_w - 24 44 #24324E\n"
    "  rrect 24 62 win_w - 48 64 10 #131B2E\n"
    "  text 40 72 \"Usable RAM (MB)\" #A78BFA 1\n"
    "  text 40 90 ram #34D399 2\n"
    "  rrect 220 90 (ram * (win_w - 280)) / (ram_tot + 1) 18 6 #34D399\n"
    "  rrect 24 140 win_w - 48 64 10 #131B2E\n"
    "  text 40 150 \"Kernel Heap Free (KB)\" #A78BFA 1\n"
    "  text 40 168 heap_f #38BDF8 2\n"
    "  rrect 220 168 (heap_f * (win_w - 280)) / (heap_t + 1) 18 6 #38BDF8\n"
    "  rrect 24 218 win_w - 48 64 10 #131B2E\n"
    "  text 40 228 \"FAT32 Free (MB)\" #A78BFA 1\n"
    "  text 40 246 disk_f #FBBF24 2\n"
    "  rrect 220 246 (disk_f * (win_w - 280)) / (disk_t + 1) 18 6 #FBBF24\n"
    "  rrect 24 296 win_w - 48 64 10 #131B2E\n"
    "  text 40 308 \"Uptime (s):\" #7A8AA6 2\n"
    "  text 190 308 uptime #E6EDF7 2\n"
    "  text 320 308 \"Windows:\" #7A8AA6 2\n"
    "  text 430 308 wins #38BDF8 2\n"
    "  frame\n"
    "  sleep 250\n"
    "}\n";

static const char app_calc_sm[] =
    "window \"calc\" 460 520\n"
    "scicalc\n";

#endif
static const char app_files_sm[] =
    "window \"Files\" 940 520\n"
    "filemgr\n";
