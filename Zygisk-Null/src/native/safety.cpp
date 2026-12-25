// Safety skips for the home app and the core Android providers.

#include <string.h>
#include <strings.h>
#include <ctype.h>
#include "config_xml.h"

static const char *const LAUNCHER_PREFIXES[] = {
    "com.android.launcher",
    "com.google.android.apps.nexuslauncher",
    "com.miui.home",
    "com.samsung.android.app.launcher",
    "com.coloros.launcher", "com.oppo.launcher", "com.oneplus.launcher",
    "com.realme.launcher", "com.teslacoilsw.launcher",
    "org.lineageos.launcher",
    nullptr
};

static const char *const MEDIA_EXACT[] = {
    "com.android.providers.media.module", "com.android.providers.media",
    "com.google.android.media.module", "com.android.media.module",
    "com.android.externalstorage", "com.android.documentsui",
    "com.google.android.documentsui",
    "com.android.providers.downloads.module", "com.android.providers.downloads",
    nullptr
};

static const char *const CONTACTS_EXACT[] = {
    "com.android.providers.contacts.module", "com.android.providers.contacts",
    "com.google.android.contacts", "com.android.contacts",
    nullptr
};

static const char *const PROVIDER_PREFIXES[] = {
    "com.android.providers.", nullptr
};
static const char *const PROVIDER_EXACT[] = {
    "com.android.settings", "com.android.storagemanager",
    "com.android.sharedstoragebackup", "com.android.keychain",
    nullptr
};

static int in_exact(const char *s, const char *const *list) {
    if (!s || !list) return 0;
    for (int i = 0; list[i]; i++) if (strcmp(s, list[i]) == 0) return 1;
    return 0;
}

static int in_prefix(const char *s, const char *const *list) {
    if (!s || !list) return 0;
    for (int i = 0; list[i]; i++) {
        size_t n = strlen(list[i]);
        if (strncmp(s, list[i], n) == 0) return 1;
    }
    return 0;
}

int zygisknull_safety_skip(const struct zygisknull_config *cfg,
        const char *pkg, const char **label) {
    if (!cfg || !cfg->broad || !pkg || !pkg[0]) return 0;

    if (cfg->safety & ZN_SAFETY_LAUNCHER) {
        if ((cfg->launcher[0] && strcmp(pkg, cfg->launcher) == 0)
                || in_prefix(pkg, LAUNCHER_PREFIXES)) {
            if (label) *label = "launcher";
            return 1;
        }
    }
    if ((cfg->safety & ZN_SAFETY_MEDIA) && in_exact(pkg, MEDIA_EXACT)) {
        if (label) *label = "media provider";
        return 1;
    }
    if ((cfg->safety & ZN_SAFETY_CONTACTS) && in_exact(pkg, CONTACTS_EXACT)) {
        if (label) *label = "contacts provider";
        return 1;
    }
    if ((cfg->safety & ZN_SAFETY_PROVIDERS)
            && (in_prefix(pkg, PROVIDER_PREFIXES) || in_exact(pkg, PROVIDER_EXACT))) {
        if (label) *label = "system provider";
        return 1;
    }
    return 0;
}
