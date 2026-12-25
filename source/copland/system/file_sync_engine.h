/* ---------------------------------------------------------------------------------------------------
 * file_sync_engine.h: the two-way synchronization of "File Synchronization": two folders are walked, and
 * what one side lacks, or holds in an older version, is copied from the other. Nothing is deleted but the
 * engine's own temporary file, known by its name AND its type and creator: a user's file of that name is a
 * file like any other.
 *
 *   a file on one side only              it is copied to the other side
 *   on both, different modification date the newer is copied over the older
 *   on both, same date                   nothing
 *   the older of the two is locked       it is left as it is, a conflict
 *   the older of the two is open         the same: the program that has it would lose what it saves later
 *   a folder on one side only            it is made on the other side and walked; it gets the Finder info,
 *                                        the dates and the folder's own icon file
 *   a folder against a file              skipped, a conflict
 *   invisible items, own temporaries     skipped
 *
 * A folder more than kFsMaxDepth below the two chosen ones, a listing that does not fit the arena and
 * every failed call are counted as errors: the run is then not a complete one.
 *
 * A file is copied into "~sync temp" (or "~sync temp 2" and so on, if the name is taken) in the destination
 * folder, then exchanged with the file it replaces, or renamed if there is none; on any failure the temporary
 * file is removed and the walk goes on. A copy of a locked file is locked, last of all.
 *
 * Plain C99, no Toolbox types. The file system is reached only through the FSIO_ operations below. A host
 * build calls them through the table FsIo. The PowerPC program defines FSIO_DIRECT and the ten functions
 * fsio_entry .. fsio_lock before it includes this file: its GCC code cannot call through a pointer,
 * because elf2pef makes of a function's address a transition vector (ADR-0007).
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_FILE_SYNC_ENGINE_H
#define COPLAND_FILE_SYNC_ENGINE_H

#include <stdint.h>

enum {
    kFsNameBytes = 31,   /* an HFS name */
    kFsMaxDepth = 16,    /* folders below the two chosen ones */
    kFsArenaItems = 2048, /* the listings of one folder and of all folders above it */
    kFsTempNames = 99     /* temporary names tried in one folder */
};
/* The marker of the engine's temporary file, set when it is made. */
#define kFsTempType 0x4370546Du    /* 'CpTm' */
#define kFsTempCreator 0x43705379u /* 'CpSy' */
enum { kFsNone, kFsFile, kFsFolder };
/* What entry() and info() return. */
enum { kFsOk = 0, kFsAbsent = 1, kFsFailed = -1 };

typedef struct {
    int16_t vref;
    int32_t dir;
} FsFolder;

typedef struct {
    uint8_t name[kFsNameBytes + 1]; /* a Pascal string */
    uint8_t kind;                   /* kFsFile or kFsFolder */
    uint8_t invisible;
    uint8_t locked;                 /* of a file */
    uint8_t marked;                 /* a file with the temporary file's type and creator */
    uint8_t open;                   /* of a file: a fork of it is open */
    uint32_t mdate;                 /* of a file */
    int32_t dir;                    /* a folder's own ID */
} FsItem;

typedef struct {
    int32_t left_to_right, right_to_left, folders, conflicts, errors;
} FsCounts;

#ifndef FSIO_DIRECT
/* Unless said otherwise 0 is success. Names are Pascal strings. */
typedef struct {
    void *ctx;
    /* Item `index` (from 1) of a folder; kFsAbsent past the last. */
    int (*entry)(void *ctx, FsFolder folder, int index, FsItem *item);
    int (*info)(void *ctx, FsFolder folder, const uint8_t *name, FsItem *item);
    int (*make_folder)(void *ctx, FsFolder parent, const uint8_t *name, FsFolder *made);
    /* An empty file of type kFsTempType and creator kFsTempCreator. */
    int (*create)(void *ctx, FsFolder folder, const uint8_t *name);
    /* Both forks of from/name into the existing file to/as. */
    int (*copy_forks)(void *ctx, FsFolder from, const uint8_t *name, FsFolder to, const uint8_t *as);
    /* The forks of two files change places. */
    int (*exchange)(void *ctx, FsFolder folder, const uint8_t *a, const uint8_t *b);
    int (*rename)(void *ctx, FsFolder folder, const uint8_t *name, const uint8_t *as);
    int (*remove)(void *ctx, FsFolder folder, const uint8_t *name);
    /* The dates and the Finder info (fs_finder_info) of from/name onto to/name, a file or a folder. */
    int (*set_info)(void *ctx, FsFolder from, FsFolder to, const uint8_t *name);
    int (*lock)(void *ctx, FsFolder folder, const uint8_t *name);
} FsIo;
#define FSIO_ENTRY(io, f, i, it) ((io)->entry((io)->ctx, f, i, it))
#define FSIO_INFO(io, f, n, it) ((io)->info((io)->ctx, f, n, it))
#define FSIO_MAKE_FOLDER(io, p, n, m) ((io)->make_folder((io)->ctx, p, n, m))
#define FSIO_CREATE(io, f, n) ((io)->create((io)->ctx, f, n))
#define FSIO_COPY_FORKS(io, f, n, t, a) ((io)->copy_forks((io)->ctx, f, n, t, a))
#define FSIO_EXCHANGE(io, f, a, b) ((io)->exchange((io)->ctx, f, a, b))
#define FSIO_RENAME(io, f, n, a) ((io)->rename((io)->ctx, f, n, a))
#define FSIO_REMOVE(io, f, n) ((io)->remove((io)->ctx, f, n))
#define FSIO_SET_INFO(io, f, t, n) ((io)->set_info((io)->ctx, f, t, n))
#define FSIO_LOCK(io, f, n) ((io)->lock((io)->ctx, f, n))
#else
typedef struct {
    void *ctx;
} FsIo;
static int fsio_entry(void *ctx, FsFolder folder, int index, FsItem *item);
static int fsio_info(void *ctx, FsFolder folder, const uint8_t *name, FsItem *item);
static int fsio_make_folder(void *ctx, FsFolder parent, const uint8_t *name, FsFolder *made);
static int fsio_create(void *ctx, FsFolder folder, const uint8_t *name);
static int fsio_copy_forks(void *ctx, FsFolder from, const uint8_t *name, FsFolder to, const uint8_t *as);
static int fsio_exchange(void *ctx, FsFolder folder, const uint8_t *a, const uint8_t *b);
static int fsio_rename(void *ctx, FsFolder folder, const uint8_t *name, const uint8_t *as);
static int fsio_remove(void *ctx, FsFolder folder, const uint8_t *name);
static int fsio_set_info(void *ctx, FsFolder from, FsFolder to, const uint8_t *name);
static int fsio_lock(void *ctx, FsFolder folder, const uint8_t *name);
#define FSIO_ENTRY(io, f, i, it) fsio_entry((io)->ctx, f, i, it)
#define FSIO_INFO(io, f, n, it) fsio_info((io)->ctx, f, n, it)
#define FSIO_MAKE_FOLDER(io, p, n, m) fsio_make_folder((io)->ctx, p, n, m)
#define FSIO_CREATE(io, f, n) fsio_create((io)->ctx, f, n)
#define FSIO_COPY_FORKS(io, f, n, t, a) fsio_copy_forks((io)->ctx, f, n, t, a)
#define FSIO_EXCHANGE(io, f, a, b) fsio_exchange((io)->ctx, f, a, b)
#define FSIO_RENAME(io, f, n, a) fsio_rename((io)->ctx, f, n, a)
#define FSIO_REMOVE(io, f, n) fsio_remove((io)->ctx, f, n)
#define FSIO_SET_INFO(io, f, t, n) fsio_set_info((io)->ctx, f, t, n)
#define FSIO_LOCK(io, f, n) fsio_lock((io)->ctx, f, n)
#endif

static const uint8_t kFsTempName[] = "\x0A" "~sync temp";
static const uint8_t kFsIconName[] = "\x05" "Icon\r"; /* a folder's own icon */

/* The two Finder info records of a file or a folder, made ready for a copy: the Finder has not seen it yet,
 * a comment number means nothing on another volume, and a folder's numbers of other folders (the open chain,
 * "put away") belong to the source. rest: from the Finder flags on; more: the extended record. */
static inline void fs_finder_info(uint8_t rest[8], uint8_t more[16], int folder, int other_volume)
{
    rest[0] &= (uint8_t)~0x01; /* inited */
    if (other_volume)
        more[10] = more[11] = 0;
    if (folder)
        for (int i = 0; i < 4; i++)
            more[4 + i] = more[12 + i] = 0;
}

/* One of the engine's own temporary files, left behind by a run that was broken off. Name and marker both:
 * a finished copy may still carry the marker under its real name, and a user may use the name. */
static inline int fs_leftover(const FsItem *it)
{
    if (it->kind != kFsFile || !it->marked || it->name[0] < kFsTempName[0])
        return 0;
    for (int i = 1; i <= kFsTempName[0]; i++)
        if (it->name[i] != kFsTempName[i])
            return 0;
    return 1;
}

static inline int fs_skipped(const FsItem *it)
{
    return it->invisible || fs_leftover(it);
}

/* The same name to the file system (letters a to z in either case). */
static inline int fs_same_name(const uint8_t *a, const uint8_t *b)
{
    if (a[0] != b[0])
        return 0;
    for (int i = 1; i <= a[0]; i++) {
        int x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z')
            x += 'a' - 'A';
        if (y >= 'A' && y <= 'Z')
            y += 'a' - 'A';
        if (x != y)
            return 0;
    }
    return 1;
}

/* A name free for the temporary file in `to`, not `name` itself; a leftover under it is removed. A file or
 * folder that is not a leftover is never touched. 1 on success. temp: kFsNameBytes + 1. */
static inline int fs_temp_name(const FsIo *io, FsFolder to, const uint8_t *name, uint8_t *temp)
{
    for (int k = 1; k <= kFsTempNames; k++) {
        FsItem there;
        int n = 0, r;
        for (volatile int i = 1; i <= kFsTempName[0]; i++)
            temp[++n] = kFsTempName[i];
        if (k > 1) {
            temp[++n] = ' ';
            if (k > 9)
                temp[++n] = (uint8_t)('0' + k / 10);
            temp[++n] = (uint8_t)('0' + k % 10);
        }
        temp[0] = (uint8_t)n;
        if (fs_same_name(temp, name))
            continue;
        r = FSIO_INFO(io, to, temp, &there);
        if (r == kFsAbsent)
            return 1;
        if (r != kFsOk)
            return 0;
        if (fs_leftover(&there) && FSIO_REMOVE(io, to, temp) == 0)
            return 1;
    }
    return 0;
}

/* from/name onto to/name; exists: there is a file of that name in `to`; lock: the source is locked. 1 on
 * success. */
static inline int fs_copy_file(const FsIo *io, FsFolder from, FsFolder to, const uint8_t *name, int exists,
                               int lock)
{
    uint8_t temp[kFsNameBytes + 1];
    int ok, replaced = 0;
    if (!fs_temp_name(io, to, name, temp) || FSIO_CREATE(io, to, temp) != 0)
        return 0;
    ok = FSIO_COPY_FORKS(io, from, name, to, temp) == 0;
    if (ok && exists) {
        ok = replaced = FSIO_EXCHANGE(io, to, temp, name) == 0;
        /* the temporary file now holds the old forks, or still the copy */
        if (FSIO_REMOVE(io, to, temp) != 0)
            ok = 0;
    } else if (ok) {
        ok = FSIO_RENAME(io, to, temp, name) == 0;
        if (!ok)
            (void)FSIO_REMOVE(io, to, temp);
    } else {
        (void)FSIO_REMOVE(io, to, temp);
    }
    /* a replaced file gets the source's dates even after a failure: the exchange has left it the date of the
     * temporary file, and dated later than its source the next run would copy it back over the source */
    if (!ok && !replaced)
        return 0;
    if (FSIO_SET_INFO(io, from, to, name) != 0 || !ok)
        return 0;
    return !lock || FSIO_LOCK(io, to, name) == 0; /* after everything else */
}

typedef struct {
    const FsIo *io;
    FsItem *arena;
    int capacity;
    FsCounts *counts;
} FsRun;

/* Byte by byte: the program has no memcpy, which GCC calls for a structure this large. */
static inline void fs_bytes(void *to, const void *from, unsigned n)
{
    uint8_t *t = to;
    const uint8_t *f = from;
    for (unsigned i = 0; i < n; i++)
        t[i] = f[i];
}

/* The listing of a folder into the arena from `used` on; the number of items. */
static inline int fs_collect(FsRun *run, FsFolder folder, int used)
{
    int n = 0;
    for (int index = 1; index <= 0x7FFF; index++) {
        FsItem item;
        int r = FSIO_ENTRY(run->io, folder, index, &item);
        if (r == kFsAbsent)
            break;
        if (r != kFsOk || used + n >= run->capacity) {
            run->counts->errors++;
            break;
        }
        if (!fs_skipped(&item))
            fs_bytes(&run->arena[used + n++], &item, sizeof item);
    }
    return n;
}

static void fs_walk(FsRun *run, FsFolder left, FsFolder right, int depth, int used);

/* `it` of the folder `from` is not in `to`. */
static inline void fs_missing(FsRun *run, const FsItem *it, FsFolder from, FsFolder to, int to_right, int depth,
                              int used)
{
    if (it->kind == kFsFile) {
        if (fs_copy_file(run->io, from, to, it->name, 0, it->locked))
            *(to_right ? &run->counts->left_to_right : &run->counts->right_to_left) += 1;
        else
            run->counts->errors++;
        return;
    }
    FsFolder sub = {from.vref, it->dir}, made = {0, 0};
    if (depth >= kFsMaxDepth || FSIO_MAKE_FOLDER(run->io, to, it->name, &made) != 0) {
        run->counts->errors++;
        return;
    }
    run->counts->folders++;
    FsItem icon; /* invisible, so the walk leaves it out */
    int r = FSIO_INFO(run->io, sub, kFsIconName, &icon);
    if (r == kFsOk && icon.kind == kFsFile) {
        if (!fs_copy_file(run->io, sub, made, kFsIconName, 0, icon.locked))
            run->counts->errors++;
    } else if (r == kFsFailed) {
        run->counts->errors++;
    }
    fs_walk(run, to_right ? sub : made, to_right ? made : sub, depth + 1, used);
    /* last: what was put into the folder has changed its date */
    if (FSIO_SET_INFO(run->io, from, to, it->name) != 0)
        run->counts->errors++;
}

/* depth: 0 for the two chosen folders. used: arena items taken by the folders above. */
static void fs_walk(FsRun *run, FsFolder left, FsFolder right, int depth, int used)
{
    /* every name of the left side */
    int n = fs_collect(run, left, used);
    for (int i = 0; i < n; i++) {
        const FsItem *it = &run->arena[used + i];
        FsItem other;
        int r = FSIO_INFO(run->io, right, it->name, &other);
        if (r == kFsAbsent) {
            fs_missing(run, it, left, right, 1, depth, used + n);
        } else if (r != kFsOk) {
            run->counts->errors++;
        } else if (fs_skipped(&other)) {
            continue;
        } else if (other.kind != it->kind) {
            run->counts->conflicts++;
        } else if (it->kind == kFsFolder) {
            FsFolder l = {left.vref, it->dir}, rr = {right.vref, other.dir};
            if (depth >= kFsMaxDepth)
                run->counts->errors++;
            else
                fs_walk(run, l, rr, depth + 1, used + n);
        } else if (it->mdate != other.mdate) {
            int to_right = it->mdate > other.mdate;
            if (to_right ? other.locked || other.open : it->locked || it->open)
                run->counts->conflicts++; /* locked or open, it is the user's: nothing is replaced */
            else if (fs_copy_file(run->io, to_right ? left : right, to_right ? right : left, it->name, 1,
                                  to_right ? it->locked : other.locked))
                *(to_right ? &run->counts->left_to_right : &run->counts->right_to_left) += 1;
            else
                run->counts->errors++;
        }
    }
    /* then what only the right side has */
    n = fs_collect(run, right, used);
    for (int i = 0; i < n; i++) {
        const FsItem *it = &run->arena[used + i];
        FsItem other;
        int r = FSIO_INFO(run->io, left, it->name, &other);
        if (r == kFsAbsent)
            fs_missing(run, it, right, left, 0, depth, used + n);
        else if (r != kFsOk)
            run->counts->errors++;
    }
}

/* arena: `capacity` items. */
static inline void fs_sync(const FsIo *io, FsFolder left, FsFolder right, FsItem *arena, int capacity,
                           FsCounts *counts)
{
    FsRun run = {io, arena, capacity, counts};
    counts->left_to_right = counts->right_to_left = counts->folders = counts->conflicts = counts->errors = 0;
    fs_walk(&run, left, right, 0, 0);
}

#endif /* COPLAND_FILE_SYNC_ENGINE_H */
