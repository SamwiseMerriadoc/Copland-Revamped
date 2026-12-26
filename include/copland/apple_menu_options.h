/* apple_menu_options.h: what the "AppleMenuOptions" library offers (recent items, and the Apple menu's submenu
 * switch). Its callers: the Finder (patched by goldenpatch, finder_recent_items) and the "Apple Menu Options"
 * control panel. */
#ifndef COPLAND_APPLE_MENU_OPTIONS_H
#define COPLAND_APPLE_MENU_OPTIONS_H

#include <stdint.h>

typedef struct {
    uint8_t submenus; /* 1: folders in the Apple menu have submenus */
    uint8_t remember; /* 1: recently used items are noted */
    uint8_t pad[2];
    uint16_t n_documents, n_applications, n_servers; /* 0..99 */
} AMOOptions;

#endif
