/* ---------------------------------------------------------------------------------------------------
 * AppleMenuOptions -- the library behind "Recent Items" and the "Apple Menu Options" control panel.
 *
 * The Finder (patched by goldenpatch, finder_recent_items) calls AMONote after it has opened something,
 * AMOTidy before it builds the Apple menu and AMOSubmenusOn while it builds it; the panel calls AMOGetOptions
 * and AMOSetOptions. Every call runs in the caller's context, keeps nothing between calls and reports no
 * error that could make an Open fail.
 *
 * Recent items are alias files in "Recent Applications" and "Recent Documents" in "Apple Menu Items" (made at the
 * first item). The Apple menu shows those folders as submenus, sorted by name; how many are kept is a
 * setting, and the one used longest ago (the alias file's modification date) goes first. No volume is ever
 * mounted: an entry whose item is gone, in the Trash or on a volume that is away is removed before the menu
 * is built.
 *
 * Preferences: "Apple Menu Options Preferences" (Preferences folder, plain text).
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "apple_menu_options_logic.h"
#include "small_panel_files.h"

typedef struct {
    uint32_t descriptorType;
    void *dataHandle;
} AEDesc;

extern OSErr FSpDelete(const FSSpec *spec);
extern OSErr DirCreate(int16_t vRefNum, int32_t parentDirID, const uint8_t *directoryName, int32_t *createdDirID);
extern OSErr PBSetCatInfoSync(CInfoPB *pb);
extern void GetDateTime(uint32_t *secs);
extern void FSpCreateResFile(const FSSpec *spec, uint32_t creator, uint32_t fileType, int8_t script);
extern int16_t FSpOpenResFile(const FSSpec *spec, int8_t permission);
extern int16_t CurResFile(void);
extern void UseResFile(int16_t refNum);
extern void CloseResFile(int16_t refNum);
extern OSErr ResError(void);
extern Handle Get1Resource(uint32_t type, int16_t id);
extern void AddResource(Handle data, uint32_t type, int16_t id, const uint8_t *name);
extern void DisposeHandle(Handle h);
extern OSErr NewAlias(const FSSpec *fromFile, const FSSpec *target, Handle *alias);
extern OSErr FollowFinderAlias(const FSSpec *fromFile, Handle alias, Boolean logon, FSSpec *target,
                               Boolean *wasChanged);
extern OSErr AECountItems(const AEDesc *list, int32_t *count);
extern OSErr AEGetNthPtr(const AEDesc *list, int32_t index, uint32_t wantedType, uint32_t *keyword,
                         uint32_t *typeCode, void *data, int32_t maximumSize, int32_t *actualSize);

OSErr AMOGetOptions(AMOOptions *out);
OSErr AMOSetOptions(const AMOOptions *in);
void AMONote(const FSSpec *program, const AEDesc *documents);
void AMOTidy(void);
uint8_t AMOSubmenusOn(void);

enum { kResRead = 1, kResReadWrite = 3, kMaxDocuments = 32, kMaxTries = 99, kScan = 512 };

static const uint8_t kMenuFolder[] = "\x10" "Apple Menu Items";
static const uint8_t kPanelsFolder[] = "\x0E" "Control Panels";
static const uint8_t kApps[] = "\x13" "Recent Applications";
static const uint8_t kDocs[] = "\x10" "Recent Documents";
static const uint8_t kPrefsName[] = AMO_PREFS_NAME;

static const uint8_t *list_name(int kind)
{
    return kind == kAmoApps ? kApps : kDocs;
}

/* ---- the preferences ---- */
static OSErr prefs_spec(FSSpec *spec, Boolean create)
{
    PK_PREFS_SPEC(kPrefsName, spec, create);
}

OSErr AMOGetOptions(AMOOptions *out)
{
    char buf[kSpPrefsBytes];
    FSSpec spec;
    int16_t ref;
    int32_t n = 0;
    OSErr err = prefs_spec(&spec, 0);
    PK_PREFS_READ(err, spec, ref, buf, n);
    amo_prefs_parse(buf, (int)n, out);
    return noErr;
}

static void write_prefs(const AMOOptions *o)
{
    char buf[kAmoPrefsMax];
    int32_t n = amo_prefs_format(buf, o);
    FSSpec spec;
    int16_t ref;
    OSErr err = prefs_spec(&spec, 1);
    PK_PREFS_WRITE(err, spec, ref, buf, n);
}

/* ---- the folders ---- */
typedef struct {
    int16_t vref;
    int32_t system, menu;
} Root;

static int find_root(Root *r)
{
    r->menu = 0;
    if (FindFolder(kOnSystemDisk, FOURCC('m', 'a', 'c', 's'), 0, &r->vref, &r->system) != noErr)
        return 0;
    r->menu = folder_in(r->vref, r->system, kMenuFolder);
    return r->menu != 0;
}

/* The catalog information of the item `name` in `dir`; 0 if it is not there. */
static int item_info(int16_t vref, int32_t dir, const uint8_t *name, CInfoPB *pb, uint8_t *copy)
{
    for (int i = 0; i <= name[0]; i++)
        copy[i] = name[i];
    clear_pb(pb);
    pb->ioNamePtr = copy;
    pb->ioVRefNum = vref;
    pb->ioDirID = dir;
    return PBGetCatInfoSync(pb) == noErr;
}

/* A change of the Finder flags and the date of the file `name` in `dir`. */
static void mark(int16_t vref, int32_t dir, const uint8_t *name, int flags, uint32_t when)
{
    CInfoPB pb;
    uint8_t copy[64];
    if (!item_info(vref, dir, name, &pb, copy) || (pb.ioFlAttrib & kDirAttribute))
        return;
    pb.fdRest[0] = (uint8_t)(pb.fdRest[0] | (flags >> 8));
    pb.ioFlMdDat = when;
    pb.ioDirID = dir; /* the call before left the file number here */
    (void)PBSetCatInfoSync(&pb);
}

static void entry_spec(FSSpec *spec, int16_t vref, int32_t dir, const uint8_t *name)
{
    spec->vRefNum = vref;
    spec->parID = dir;
    for (int i = 0; i < 64; i++)
        spec->name[i] = i <= name[0] && i <= kAmoNameBytes ? name[i] : 0;
}

/* ---- the entries ---- */

/* 1 if the item is in the Trash of its volume. */
static int in_trash(const FSSpec *spec)
{
    int16_t v = 0;
    int32_t trash = 0, dir = spec->parID;
    CInfoPB pb;
    uint8_t name[64];
    if (FindFolder(spec->vRefNum, FOURCC('t', 'r', 's', 'h'), 0, &v, &trash) != noErr)
        return 0;
    for (int depth = 0; depth < 32 && dir > 2; depth++) {
        if (dir == trash)
            return 1;
        clear_pb(&pb);
        name[0] = 0;
        pb.ioNamePtr = name;
        pb.ioVRefNum = spec->vRefNum;
        pb.ioFDirIndex = -1; /* the folder ioDirID itself */
        pb.ioDirID = dir;
        if (PBGetCatInfoSync(&pb) != noErr)
            return 0;
        dir = pb.ioFlParID;
    }
    return 0;
}

/* The item the alias file `entry` stands for. No volume is mounted (logon is false) and no dialog comes up. */
static OSErr resolve(const FSSpec *entry, FSSpec *target)
{
    int16_t before = CurResFile();
    int16_t ref = FSpOpenResFile(entry, kResRead);
    OSErr err;
    Handle alias;
    Boolean changed = 0;
    int ours;
    if (ref == -1) {
        err = ResError();
        return err != noErr ? err : -39;
    }
    /* A file that was open already is not made current; it is not ours to close. */
    ours = CurResFile() == ref && ref != before;
    UseResFile(ref);
    alias = Get1Resource(FOURCC('a', 'l', 'i', 's'), 0);
    err = -192; /* resNotFound */
    if (alias != 0)
        err = FollowFinderAlias(entry, alias, 0, target, &changed);
    if (ours)
        CloseResFile(ref);
    UseResFile(before);
    if (err == noErr) {
        CInfoPB pb;
        uint8_t copy[64];
        if (!item_info(target->vRefNum, target->parID, target->name, &pb, copy))
            err = fnfErr;
    }
    return err;
}

/* The alias files of a list folder: their number, and the name of the one used longest ago, `keep` apart. */
static int survey(int16_t vref, int32_t folder, const uint8_t *keep, uint8_t *oldest)
{
    CInfoPB pb;
    uint8_t name[64];
    uint32_t when = 0;
    int count = 0;
    oldest[0] = 0;
    for (int i = 1; i <= kScan && folder_item(vref, folder, i, &pb, name); i++) {
        if ((pb.ioFlAttrib & kDirAttribute) || !(finder_flags(&pb) & kFinderAlias) || name[0] > kAmoNameBytes)
            continue;
        count++;
        if (keep != 0 && amo_same_name(name, keep))
            continue;
        if (oldest[0] == 0 || pb.ioFlMdDat < when) {
            when = pb.ioFlMdDat;
            for (int k = 0; k <= name[0]; k++)
                oldest[k] = name[k];
        }
    }
    return count;
}

/* At most `limit` entries stay. */
static void trim(int16_t vref, int32_t folder, int limit, const uint8_t *keep)
{
    for (int round = 0; round < kScan; round++) {
        uint8_t oldest[64];
        FSSpec spec;
        if (survey(vref, folder, keep, oldest) <= limit || oldest[0] == 0)
            return;
        entry_spec(&spec, vref, folder, oldest);
        if (FSpDelete(&spec) != noErr)
            return;
    }
}

/* The entry of `folder` that stands for `target`; its name in `name` (64 bytes). */
static int find_entry(int16_t vref, int32_t folder, const FSSpec *target, uint8_t *name)
{
    CInfoPB pb;
    for (int i = 1; i <= kScan && folder_item(vref, folder, i, &pb, name); i++) {
        FSSpec entry, found;
        if ((pb.ioFlAttrib & kDirAttribute) || !(finder_flags(&pb) & kFinderAlias) || name[0] > kAmoNameBytes)
            continue;
        entry_spec(&entry, vref, folder, name);
        if (resolve(&entry, &found) == noErr && found.vRefNum == target->vRefNum && found.parID == target->parID &&
            amo_same_name(found.name, target->name))
            return 1;
    }
    return 0;
}

/* A new alias file for `target` in `folder`; its name in `name` (64 bytes). 1 if it was made. */
static int add_entry(int16_t vref, int32_t folder, const FSSpec *target, uint32_t type, uint32_t creator,
                     uint8_t *name)
{
    FSSpec entry;
    Handle alias = 0;
    int16_t before, ref;
    OSErr err;
    int n;
    for (n = 1; n <= kMaxTries; n++) {
        CInfoPB pb;
        uint8_t copy[64];
        amo_entry_name(name, target->name, n);
        if (!item_info(vref, folder, name, &pb, copy))
            break;
    }
    if (n > kMaxTries)
        return 0;
    entry_spec(&entry, vref, folder, name);
    before = CurResFile();
    FSpCreateResFile(&entry, creator, type, 0);
    if (ResError() != noErr)
        return 0;
    ref = FSpOpenResFile(&entry, kResReadWrite);
    if (ref == -1) {
        UseResFile(before);
        (void)FSpDelete(&entry);
        return 0;
    }
    err = NewAlias(0, target, &alias);
    if (err == noErr && alias == 0)
        err = -108; /* memFullErr */
    if (err == noErr) {
        AddResource(alias, FOURCC('a', 'l', 'i', 's'), 0, (const uint8_t *)"");
        err = ResError();
        if (err != noErr)
            DisposeHandle(alias); /* not in the map: still ours */
    }
    CloseResFile(ref);
    if (err == noErr)
        err = ResError();
    UseResFile(before);
    if (err != noErr) {
        (void)FSpDelete(&entry);
        return 0;
    }
    return 1;
}

static void note_item(const Root *root, const AMOOptions *o, const FSSpec *item, int program_only)
{
    CInfoPB pb, dir_pb;
    uint8_t copy[64], name[64];
    int kind, limit, flags;
    int32_t folder;
    uint32_t now = 0;

    if (item->name[0] == 0 || item->name[0] > kAmoNameBytes ||
        !item_info(item->vRefNum, item->parID, item->name, &pb, copy) || (pb.ioFlAttrib & kDirAttribute))
        return;
    flags = finder_flags(&pb);
    /* An alias: the Finder opens what it stands for, and that is noted. */
    if (flags & (kFinderAlias | kFinderInvisible))
        return;
    kind = amo_is_program(pb.fdType) ? kAmoApps : kAmoDocs;
    if (program_only && kind != kAmoApps)
        return;
    /* A control panel is not a program the person would look for here. */
    if (item->vRefNum == root->vref && item->parID != 0 &&
        item->parID == folder_in(root->vref, root->system, kPanelsFolder))
        return;
    limit = kind == kAmoApps ? o->n_applications : o->n_documents;
    if (limit == 0 || in_trash(item))
        return;
    folder = folder_in(root->vref, root->menu, list_name(kind));
    if (folder == 0) {
        if (item_info(root->vref, root->menu, list_name(kind), &dir_pb, copy) ||
            DirCreate(root->vref, root->menu, list_name(kind), &folder) != noErr)
            return;
    }
    GetDateTime(&now);
    if (find_entry(root->vref, folder, item, name)) {
        mark(root->vref, folder, name, 0, now);
    } else {
        if (!add_entry(root->vref, folder, item, pb.fdType, pb.fdCreator, name))
            return;
        mark(root->vref, folder, name, kFinderAlias, now);
    }
    trim(root->vref, folder, limit, name);
    (void)FlushVol(0, root->vref);
}

/* `documents` is the list of documents (aliases) the Finder built for the open, not its Apple event: by the time
 * a launch has succeeded the Finder has turned the event into launch parameters ('appa'). */
void AMONote(const FSSpec *program, const AEDesc *documents)
{
    AMOOptions o;
    Root root;
    int32_t count = 0;

    (void)AMOGetOptions(&o);
    if (!o.remember || !find_root(&root))
        return;
    if (program != 0)
        note_item(&root, &o, program, 1);
    /* The list stays 'null' when the Finder opens a program with no documents. It is the Finder's to dispose of. */
    if (documents == 0 || documents->descriptorType == FOURCC('n', 'u', 'l', 'l') ||
        AECountItems(documents, &count) != noErr)
        return;
    for (int32_t i = 1; i <= count && i <= kMaxDocuments; i++) {
        FSSpec spec;
        uint32_t keyword = 0, type = 0;
        int32_t size = 0;
        if (AEGetNthPtr(documents, i, FOURCC('f', 's', 's', ' '), &keyword, &type, &spec, (int32_t)sizeof spec,
                        &size) == noErr && size > 6)
            note_item(&root, &o, &spec, 0);
    }
}

/* One list: entries whose item is gone are removed, then the oldest beyond the count. */
static void tidy_list(int16_t vref, int32_t folder, int limit)
{
    CInfoPB pb;
    uint8_t name[64];
    for (int i = 1, seen = 0; seen < kScan && folder_item(vref, folder, i, &pb, name); seen++) {
        FSSpec entry, target;
        OSErr err;
        if ((pb.ioFlAttrib & kDirAttribute) || !(finder_flags(&pb) & kFinderAlias) || name[0] > kAmoNameBytes) {
            i++;
            continue;
        }
        entry_spec(&entry, vref, folder, name);
        err = resolve(&entry, &target);
        if ((amo_is_gone(err) || (err == noErr && in_trash(&target))) && FSpDelete(&entry) == noErr)
            continue; /* the next item has taken this index */
        i++;
    }
    trim(vref, folder, limit, 0);
}

void AMOTidy(void)
{
    AMOOptions o;
    Root root;

    (void)AMOGetOptions(&o);
    if (!o.remember || !find_root(&root))
        return;
    for (int kind = 0; kind < kAmoLists; kind++) {
        int32_t folder = folder_in(root.vref, root.menu, list_name(kind));
        if (folder != 0)
            tidy_list(root.vref, folder, kind == kAmoApps ? o.n_applications : o.n_documents);
    }
}

OSErr AMOSetOptions(const AMOOptions *in)
{
    AMOOptions o = *in;
    Root root;

    o.n_documents = amo_clamp(o.n_documents);
    o.n_applications = amo_clamp(o.n_applications);
    o.n_servers = amo_clamp(o.n_servers);
    write_prefs(&o);
    if (!find_root(&root))
        return noErr;
    for (int kind = 0; kind < kAmoLists; kind++) {
        int32_t folder = folder_in(root.vref, root.menu, list_name(kind));
        if (folder == 0)
            continue;
        trim(root.vref, folder, !o.remember ? 0 : kind == kAmoApps ? o.n_applications : o.n_documents, 0);
        if (!o.remember) { /* off: the lists go, and their folders if nothing else is in them */
            FSSpec spec;
            entry_spec(&spec, root.vref, root.menu, list_name(kind));
            (void)FSpDelete(&spec); /* refused for a folder that is not empty */
        }
    }
    (void)FlushVol(0, root.vref);
    return noErr;
}

uint8_t AMOSubmenusOn(void)
{
    AMOOptions o;
    (void)AMOGetOptions(&o);
    return o.submenus;
}
