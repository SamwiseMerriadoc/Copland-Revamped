/*
 * Host test of "File Synchronization": the walk of file_sync_engine.h on a file system kept in memory, and
 * what file_sync_logic.h decides and draws: paths, the preferences text, the date and count lines, the
 * scroll bars, hit testing and the two windows.
 *
 * Not run by ctest:
 *   test_file_sync_panel_host --mvg FONT_TTF OUT.mvg         an ImageMagick drawing of the window with three
 *                                                            made-up pairs, the second selected, at 1:1
 *   test_file_sync_panel_host --mvg-choose FONT_TTF OUT.mvg  the window "Choose Folder" with five made-up
 *                                                            folders
 */
#define _CRT_SECURE_NO_WARNINGS
#include "small_panel_preview.h"
#include "../../source/copland/system/file_sync_logic.h"
#include "../../source/copland/system/panel_kit.h"

/* ---- the file system in memory ---- */
enum { kNodes = 256, kForkBytes = 24 };

typedef struct {
    int used, parent, kind, invisible, locked, marked, open;
    char name[32];
    uint32_t mdate, cdate, info;
    char data[kForkBytes], rsrc[kForkBytes];
} Node;

typedef struct {
    Node node[kNodes]; /* a folder's ID is its index; 1 and 2 are the two roots */
    const char *fail_copy, *fail_exchange, *fail_info, *fail_folder, *fail_remove;
    int removed_other; /* removals of anything but the temporary file */
    int removed_temp;
    int locks, locked_after_info;
    char fail_lock[32];
} Disk;

static Disk gDisk;
static FsItem gArena[kFsArenaItems];

static const char *c_name(const uint8_t *p)
{
    static char out[4][32];
    static int at;
    at = (at + 1) % 4;
    memcpy(out[at], p + 1, p[0]);
    out[at][p[0]] = 0;
    return out[at];
}

static int same_name(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        int x = *a, y = *b;
        if (x >= 'A' && x <= 'Z')
            x += 'a' - 'A';
        if (y >= 'A' && y <= 'Z')
            y += 'a' - 'A';
        if (x != y)
            return 0;
    }
    return !*a && !*b;
}

static void disk_reset(void)
{
    memset(&gDisk, 0, sizeof gDisk);
    gDisk.node[1].used = gDisk.node[2].used = 1;
    gDisk.node[1].kind = gDisk.node[2].kind = kFsFolder;
}

static int find(int dir, const char *name)
{
    for (int i = 3; i < kNodes; i++)
        if (gDisk.node[i].used && gDisk.node[i].parent == dir && same_name(gDisk.node[i].name, name))
            return i;
    return 0;
}

static int new_node(int dir, const char *name, int kind)
{
    for (int i = 3; i < kNodes; i++)
        if (!gDisk.node[i].used) {
            Node *n = &gDisk.node[i];
            memset(n, 0, sizeof *n);
            n->used = 1;
            n->parent = dir;
            n->kind = kind;
            snprintf(n->name, sizeof n->name, "%s", name);
            return i;
        }
    CHECK(!"the fake disk is full");
    return 0;
}

static int file(int dir, const char *name, uint32_t mdate, const char *data)
{
    int i = new_node(dir, name, kFsFile);
    Node *n = &gDisk.node[i];
    n->mdate = mdate;
    n->cdate = mdate / 2;
    n->info = mdate + 7;
    snprintf(n->data, sizeof n->data, "%s", data);
    snprintf(n->rsrc, sizeof n->rsrc, "r:%s", data);
    return i;
}

static int folder(int dir, const char *name)
{
    return new_node(dir, name, kFsFolder);
}

static void item_of(int i, FsItem *item)
{
    const Node *n = &gDisk.node[i];
    size_t len = strlen(n->name);
    memset(item, 0, sizeof *item);
    item->name[0] = (uint8_t)len;
    memcpy(item->name + 1, n->name, len);
    item->kind = (uint8_t)n->kind;
    item->invisible = (uint8_t)n->invisible;
    item->locked = (uint8_t)n->locked;
    item->marked = (uint8_t)n->marked;
    item->open = (uint8_t)n->open;
    item->mdate = n->mdate;
    item->dir = n->kind == kFsFolder ? i : 0;
}

static int f_entry(void *ctx, FsFolder dir, int index, FsItem *item)
{
    (void)ctx;
    for (int i = 3; i < kNodes; i++)
        if (gDisk.node[i].used && gDisk.node[i].parent == dir.dir && !--index) {
            item_of(i, item);
            return kFsOk;
        }
    return kFsAbsent;
}

static int f_info(void *ctx, FsFolder dir, const uint8_t *name, FsItem *item)
{
    (void)ctx;
    int i = find(dir.dir, c_name(name));
    if (!i)
        return kFsAbsent;
    item_of(i, item);
    return kFsOk;
}

static int f_make_folder(void *ctx, FsFolder parent, const uint8_t *name, FsFolder *made)
{
    (void)ctx;
    if (find(parent.dir, c_name(name)) || (gDisk.fail_folder && same_name(c_name(name), gDisk.fail_folder)))
        return -1;
    made->vref = parent.vref;
    made->dir = folder(parent.dir, c_name(name));
    return 0;
}

static int f_create(void *ctx, FsFolder dir, const uint8_t *name)
{
    (void)ctx;
    if (find(dir.dir, c_name(name)))
        return -48;
    gDisk.node[file(dir.dir, c_name(name), 999999u, "")].marked = 1;
    return 0;
}

static int f_copy_forks(void *ctx, FsFolder from, const uint8_t *name, FsFolder to, const uint8_t *as)
{
    (void)ctx;
    int a = find(from.dir, c_name(name)), b = find(to.dir, c_name(as));
    if (!a || !b)
        return -1;
    memcpy(gDisk.node[b].data, gDisk.node[a].data, kForkBytes);
    if (gDisk.fail_copy && same_name(c_name(name), gDisk.fail_copy))
        return -34; /* half written */
    memcpy(gDisk.node[b].rsrc, gDisk.node[a].rsrc, kForkBytes);
    return 0;
}

static int f_exchange(void *ctx, FsFolder dir, const uint8_t *a, const uint8_t *b)
{
    (void)ctx;
    int i = find(dir.dir, c_name(a)), k = find(dir.dir, c_name(b));
    if (!i || !k || (gDisk.fail_exchange && same_name(c_name(b), gDisk.fail_exchange)))
        return -1;
    Node *x = &gDisk.node[i], *y = &gDisk.node[k];
    char fork[kForkBytes];
    memcpy(fork, x->data, kForkBytes);
    memcpy(x->data, y->data, kForkBytes);
    memcpy(y->data, fork, kForkBytes);
    memcpy(fork, x->rsrc, kForkBytes);
    memcpy(x->rsrc, y->rsrc, kForkBytes);
    memcpy(y->rsrc, fork, kForkBytes);
    uint32_t date = x->mdate;
    x->mdate = y->mdate;
    y->mdate = date;
    return 0;
}

static int f_rename(void *ctx, FsFolder dir, const uint8_t *name, const uint8_t *as)
{
    (void)ctx;
    int i = find(dir.dir, c_name(name));
    if (!i || find(dir.dir, c_name(as)))
        return -1;
    snprintf(gDisk.node[i].name, sizeof gDisk.node[i].name, "%s", c_name(as));
    return 0;
}

static int f_remove(void *ctx, FsFolder dir, const uint8_t *name)
{
    (void)ctx;
    int i = find(dir.dir, c_name(name));
    if (!i)
        return -43;
    if (gDisk.fail_remove && same_name(c_name(name), gDisk.fail_remove))
        return -47;
    if (gDisk.node[i].marked && strncmp(gDisk.node[i].name, "~sync temp", 10) == 0)
        gDisk.removed_temp++;
    else
        gDisk.removed_other++;
    gDisk.node[i].used = 0;
    return 0;
}

static int f_set_info(void *ctx, FsFolder from, FsFolder to, const uint8_t *name)
{
    (void)ctx;
    int a = find(from.dir, c_name(name)), b = find(to.dir, c_name(name));
    if (!a || !b || (gDisk.fail_info && same_name(c_name(name), gDisk.fail_info)))
        return -1;
    gDisk.node[b].mdate = gDisk.node[a].mdate;
    gDisk.node[b].cdate = gDisk.node[a].cdate;
    gDisk.node[b].info = gDisk.node[a].info;
    gDisk.node[b].marked = gDisk.node[a].marked; /* the source's type and creator */
    return 0;
}

static int f_lock(void *ctx, FsFolder dir, const uint8_t *name)
{
    (void)ctx;
    int i = find(dir.dir, c_name(name));
    if (!i || (gDisk.fail_lock[0] && same_name(c_name(name), gDisk.fail_lock)))
        return -1;
    gDisk.node[i].locked = 1;
    gDisk.locks++;
    return 0;
}

static const FsIo kIo = {0,        f_entry,  f_info,   f_make_folder, f_create,
                         f_copy_forks, f_exchange, f_rename, f_remove,      f_set_info,
                         f_lock};

static FsCounts sync_roots(int capacity)
{
    FsFolder left = {1, 1}, right = {2, 2};
    FsCounts c;
    fs_sync(&kIo, left, right, gArena, capacity, &c);
    return c;
}

static int counts_are(FsCounts c, int lr, int rl, int folders, int conflicts, int errors)
{
    int ok = c.left_to_right == lr && c.right_to_left == rl && c.folders == folders && c.conflicts == conflicts &&
             c.errors == errors;
    if (!ok)
        printf("counts %d %d %d %d %d\n", (int)c.left_to_right, (int)c.right_to_left, (int)c.folders,
               (int)c.conflicts, (int)c.errors);
    return ok;
}

/* The file `name` of `dir` is a whole copy of one made with that date and text. */
static int holds(int dir, const char *name, uint32_t mdate, const char *data)
{
    int i = find(dir, name);
    char rsrc[kForkBytes];
    if (!i)
        return 0;
    const Node *n = &gDisk.node[i];
    snprintf(rsrc, sizeof rsrc, "r:%s", data);
    return n->kind == kFsFile && n->mdate == mdate && n->cdate == mdate / 2 && n->info == mdate + 7 &&
           strcmp(n->data, data) == 0 && strcmp(n->rsrc, rsrc) == 0;
}

static int nodes(void)
{
    int n = 0;
    for (int i = 3; i < kNodes; i++)
        n += gDisk.node[i].used;
    return n;
}

static void test_files(void)
{
    disk_reset();
    file(1, "new left", 100, "L");
    file(2, "new right", 200, "R");
    file(1, "newer left", 500, "new");
    file(2, "newer left", 400, "old");
    file(1, "newer right", 300, "old");
    file(2, "Newer Right", 600, "new"); /* one name to HFS */
    file(1, "same", 700, "one");
    file(2, "same", 700, "two");
    CHECK(counts_are(sync_roots(kFsArenaItems), 2, 2, 0, 0, 0));
    CHECK(holds(2, "new left", 100, "L") && holds(1, "new right", 200, "R"));
    CHECK(holds(2, "newer left", 500, "new") && holds(1, "newer left", 500, "new"));
    CHECK(holds(1, "newer right", 600, "new") && holds(2, "newer right", 600, "new"));
    CHECK(holds(1, "same", 700, "one") && holds(2, "same", 700, "two"));
    CHECK(nodes() == 10 && !find(1, "~sync temp") && !find(2, "~sync temp"));
    CHECK(gDisk.removed_other == 0 && gDisk.removed_temp == 2);
    CHECK(counts_are(sync_roots(kFsArenaItems), 0, 0, 0, 0, 0)); /* a second run has nothing to do */
}

static void test_folders(void)
{
    disk_reset();
    int a = folder(1, "a"), b = folder(a, "b"), c = folder(b, "c"), only = folder(2, "only right");
    int inner = folder(only, "inner");
    file(c, "deep", 10, "d");
    file(inner, "x", 20, "x");
    folder(1, "empty");
    int s1 = folder(1, "shared"), s2 = folder(2, "Shared");
    file(s1, "l", 30, "l");
    file(s2, "r", 40, "r");
    CHECK(counts_are(sync_roots(kFsArenaItems), 2, 2, 6, 0, 0));
    int a2 = find(2, "a"), b2 = find(a2, "b"), c2 = find(b2, "c");
    CHECK(a2 && b2 && c2 && holds(c2, "deep", 10, "d"));
    int only1 = find(1, "only right"), inner1 = find(only1, "inner");
    CHECK(only1 && inner1 && holds(inner1, "x", 20, "x"));
    CHECK(find(2, "empty") && holds(s2, "l", 30, "l") && holds(s1, "r", 40, "r"));
    CHECK(gDisk.removed_other == 0);
}

static void test_skipped(void)
{
    disk_reset();
    int d1 = folder(1, "clash");
    file(d1, "inside", 1, "i");
    file(2, "clash", 2, "f");
    file(1, "other clash", 3, "f");
    folder(2, "other clash");
    CHECK(counts_are(sync_roots(kFsArenaItems), 0, 0, 0, 2, 0));
    CHECK(nodes() == 5 && gDisk.node[find(2, "clash")].kind == kFsFile);

    disk_reset();
    int hidden = file(1, "hidden", 5, "h");
    gDisk.node[hidden].invisible = 1;
    int hidden_folder = folder(2, "Trash");
    gDisk.node[hidden_folder].invisible = 1;
    file(hidden_folder, "gone", 6, "g");
    gDisk.node[file(1, "~sync temp", 7, "stale")].marked = 1; /* left by a broken run */
    file(2, "~syncing", 8, "s");
    /* newer, but the other side's file of the name is invisible */
    file(1, "half", 900, "visible");
    int half = file(2, "half", 100, "unseen");
    gDisk.node[half].invisible = 1;
    folder(1, "~sync folder");
    CHECK(counts_are(sync_roots(kFsArenaItems), 0, 1, 1, 0, 0));
    CHECK(!find(2, "hidden") && !find(1, "Trash") && holds(1, "~syncing", 8, "s") && find(2, "~sync folder"));
    CHECK(!find(2, "~sync temp"));
    CHECK(holds(2, "half", 100, "unseen"));
}

static void test_depth_and_room(void)
{
    char name[16];
    disk_reset();
    int at = 1;
    for (int depth = 1; depth <= kFsMaxDepth + 2; depth++) {
        snprintf(name, sizeof name, "d%d", depth);
        at = folder(at, name);
        file(at, "f", (uint32_t)depth, "f");
    }
    CHECK(counts_are(sync_roots(kFsArenaItems), kFsMaxDepth, 0, kFsMaxDepth, 0, 1));
    at = 2;
    for (int depth = 1; depth <= kFsMaxDepth; depth++) {
        snprintf(name, sizeof name, "d%d", depth);
        at = find(at, name);
        CHECK(at && holds(at, "f", (uint32_t)depth, "f"));
    }
    CHECK(!find(at, "d17"));
    /* the same when both sides have the folders already */
    CHECK(counts_are(sync_roots(kFsArenaItems), 0, 0, 0, 0, 1));

    disk_reset();
    file(1, "a", 1, "a");
    file(1, "b", 2, "b");
    file(1, "c", 3, "c");
    FsCounts c = sync_roots(2); /* no room for the third: it is an error, not silence */
    CHECK(c.left_to_right == 2 && c.errors >= 1 && !find(2, "c"));
}

static void test_failures(void)
{
    disk_reset();
    file(1, "a", 1, "a");
    file(1, "bad", 2, "b");
    file(1, "c", 3, "c");
    file(2, "d", 4, "d");
    gDisk.fail_copy = "bad";
    CHECK(counts_are(sync_roots(kFsArenaItems), 2, 1, 0, 0, 1));
    CHECK(!find(2, "bad") && !find(2, "~sync temp") && holds(2, "c", 3, "c") && holds(1, "d", 4, "d"));
    CHECK(gDisk.removed_temp == 1 && gDisk.removed_other == 0);

    disk_reset(); /* over an older file: the old one stays whole */
    file(1, "bad", 20, "new");
    file(2, "bad", 10, "old");
    gDisk.fail_copy = "bad";
    CHECK(counts_are(sync_roots(kFsArenaItems), 0, 0, 0, 0, 1));
    CHECK(holds(2, "bad", 10, "old") && !find(2, "~sync temp") && gDisk.removed_other == 0);
    gDisk.fail_copy = NULL;
    gDisk.fail_exchange = "bad";
    CHECK(counts_are(sync_roots(kFsArenaItems), 0, 0, 0, 0, 1));
    CHECK(holds(2, "bad", 10, "old") && !find(2, "~sync temp") && gDisk.removed_other == 0);
    gDisk.fail_exchange = NULL;
    gDisk.fail_info = "bad";
    CHECK(counts_are(sync_roots(kFsArenaItems), 0, 0, 0, 0, 1));
    CHECK(!find(2, "~sync temp") && gDisk.removed_other == 0);

    disk_reset(); /* a temporary file left over is removed; a folder of that name is not */
    file(1, "a", 1, "a");
    gDisk.node[file(2, "~sync temp", 9, "stale")].marked = 1;
    CHECK(counts_are(sync_roots(kFsArenaItems), 1, 0, 0, 0, 0));
    CHECK(holds(2, "a", 1, "a") && !find(2, "~sync temp") && gDisk.removed_other == 0);
    disk_reset();
    file(1, "a", 1, "a");
    folder(2, "~sync temp"); /* a user's folder of that name: left alone, another name is used */
    CHECK(counts_are(sync_roots(kFsArenaItems), 1, 0, 1, 0, 0));
    CHECK(find(2, "~sync temp") && find(1, "~sync temp") && holds(2, "a", 1, "a") && gDisk.removed_other == 0);

    disk_reset(); /* a folder that cannot be made */
    int d = folder(1, "no");
    file(d, "x", 1, "x");
    file(1, "y", 2, "y");
    gDisk.fail_folder = "no";
    CHECK(counts_are(sync_roots(kFsArenaItems), 1, 0, 0, 0, 1));
    CHECK(!find(2, "no") && holds(2, "y", 2, "y"));
}

/* A user's own file of the temporary file's name is never deleted, on either side. */
static void test_temp_name(void)
{
    for (int side = 1; side <= 2; side++) {
        int other = 3 - side;
        disk_reset();
        file(side, "~sync temp", 50, "mine");
        file(other, "a", 1, "a"); /* copied into the folder that holds it */
        CHECK(counts_are(sync_roots(kFsArenaItems), 1, 1, 0, 0, 0));
        CHECK(holds(side, "~sync temp", 50, "mine") && holds(other, "~sync temp", 50, "mine"));
        CHECK(holds(side, "a", 1, "a") && gDisk.removed_other == 0 && nodes() == 4);
        CHECK(!find(1, "~sync temp 2") && !find(2, "~sync temp 2"));
        CHECK(counts_are(sync_roots(kFsArenaItems), 0, 0, 0, 0, 0));
    }

    disk_reset(); /* several names taken: two by the user, one by a leftover, which is removed and used */
    file(1, "a", 1, "a");
    file(2, "~sync temp", 2, "u1");
    file(2, "~sync temp 2", 3, "u2");
    gDisk.node[file(2, "~sync temp 3", 4, "old")].marked = 1;
    CHECK(counts_are(sync_roots(kFsArenaItems), 1, 2, 0, 0, 0));
    CHECK(holds(2, "~sync temp", 2, "u1") && holds(2, "~sync temp 2", 3, "u2") && !find(2, "~sync temp 3"));
    CHECK(holds(2, "a", 1, "a") && gDisk.removed_other == 0);

    disk_reset(); /* every name taken: an error, nothing deleted */
    char name[32] = "~sync temp";
    for (int k = 1; k <= kFsTempNames; k++) {
        if (k > 1)
            snprintf(name, sizeof name, "~sync temp %d", k);
        file(1, name, 5, "u");
        file(2, name, 5, "u");
    }
    file(1, "a", 1, "a");
    CHECK(counts_are(sync_roots(kFsArenaItems), 0, 0, 0, 0, 1));
    CHECK(!find(2, "a") && gDisk.removed_other == 0 && gDisk.removed_temp == 0 && nodes() == 2 * kFsTempNames + 1);

    disk_reset(); /* a finished copy still marked, under its real name, is an ordinary file */
    gDisk.node[file(1, "done", 1, "d")].marked = 1;
    CHECK(counts_are(sync_roots(kFsArenaItems), 1, 0, 0, 0, 0) && holds(2, "done", 1, "d"));
}

static void test_locked(void)
{
    disk_reset(); /* copies of locked files are locked, whether new or replacing */
    gDisk.node[file(1, "new", 5, "n")].locked = 1;
    gDisk.node[file(1, "over", 20, "new")].locked = 1;
    file(2, "over", 10, "old");
    CHECK(counts_are(sync_roots(kFsArenaItems), 2, 0, 0, 0, 0));
    CHECK(gDisk.node[find(2, "new")].locked && gDisk.node[find(2, "over")].locked && holds(2, "over", 20, "new"));
    CHECK(gDisk.locks == 2);

    for (int side = 1; side <= 2; side++) { /* a locked older file is not replaced: a conflict, both kept */
        int other = 3 - side;
        disk_reset();
        gDisk.node[file(side, "kept", 10, "old")].locked = 1;
        file(other, "kept", 20, "new");
        CHECK(counts_are(sync_roots(kFsArenaItems), 0, 0, 0, 1, 0));
        CHECK(holds(side, "kept", 10, "old") && holds(other, "kept", 20, "new") && gDisk.locks == 0);
        CHECK(gDisk.node[find(side, "kept")].locked && nodes() == 2);
    }

    disk_reset(); /* a lock that cannot be set is an error */
    gDisk.node[file(1, "new", 5, "n")].locked = 1;
    strcpy(gDisk.fail_lock, "new");
    CHECK(counts_are(sync_roots(kFsArenaItems), 0, 0, 0, 0, 1) && holds(2, "new", 5, "n"));
}

/* An older file that a program has open is not replaced: what the program saves later would go into the
 * temporary file, which is deleted. Counted as a conflict, as a locked one is. */
static void test_open(void)
{
    for (int side = 1; side <= 2; side++) {
        int other = 3 - side;
        disk_reset();
        gDisk.node[file(side, "doc", 10, "old")].open = 1;
        file(other, "doc", 20, "new");
        CHECK(counts_are(sync_roots(kFsArenaItems), 0, 0, 0, 1, 0));
        CHECK(holds(side, "doc", 10, "old") && holds(other, "doc", 20, "new") && nodes() == 2);
        gDisk.node[find(side, "doc")].open = 0; /* closed: the next run copies it */
        CHECK(counts_are(sync_roots(kFsArenaItems), side == 2, side == 1, 0, 0, 0));
        CHECK(holds(side, "doc", 20, "new") && nodes() == 2);
    }

    disk_reset(); /* an open source is read and copied, and the copy is not marked open or locked */
    gDisk.node[file(1, "doc", 20, "new")].open = 1;
    file(2, "doc", 10, "old");
    gDisk.node[file(1, "alone", 5, "a")].open = 1;
    CHECK(counts_are(sync_roots(kFsArenaItems), 2, 0, 0, 0, 0));
    CHECK(holds(2, "doc", 20, "new") && holds(2, "alone", 5, "a") && gDisk.locks == 0);
}

/* The old contents cannot be removed after the exchange: an error, and the replaced file still gets the
 * source's date, or the next run would copy it back over the source. */
static void test_remove_after_exchange(void)
{
    disk_reset();
    file(1, "doc", 20, "new");
    file(2, "doc", 10, "old");
    gDisk.fail_remove = "~sync temp";
    CHECK(counts_are(sync_roots(kFsArenaItems), 0, 0, 0, 0, 1));
    CHECK(holds(2, "doc", 20, "new") && holds(1, "doc", 20, "new"));
}

static void test_made_folders(void)
{
    disk_reset();
    int d = folder(1, "Photos");
    gDisk.node[d].mdate = 700, gDisk.node[d].cdate = 350, gDisk.node[d].info = 707;
    gDisk.node[file(d, "Icon\r", 30, "icon")].invisible = 1;
    gDisk.node[file(d, "secret", 31, "s")].invisible = 1;
    file(d, "p", 32, "p");
    CHECK(counts_are(sync_roots(kFsArenaItems), 1, 0, 1, 0, 0));
    int made = find(2, "Photos");
    CHECK(made && gDisk.node[made].mdate == 700 && gDisk.node[made].cdate == 350 && gDisk.node[made].info == 707);
    CHECK(holds(made, "Icon\r", 30, "icon") && holds(made, "p", 32, "p") && !find(made, "secret"));

    disk_reset(); /* the folder's information cannot be set: not a complete run */
    d = folder(2, "F");
    gDisk.fail_info = "F";
    CHECK(counts_are(sync_roots(kFsArenaItems), 0, 0, 1, 0, 1));
}

static void test_finder_info(void)
{
    uint8_t rest[8], more[16];
    for (int folder_case = 0; folder_case <= 1; folder_case++)
        for (int other = 0; other <= 1; other++) {
            memset(rest, 0xFF, sizeof rest);
            memset(more, 0xAA, sizeof more);
            fs_finder_info(rest, more, folder_case, other);
            CHECK(rest[0] == 0xFE && rest[1] == 0xFF && rest[7] == 0xFF);
            CHECK(more[10] == (other ? 0 : 0xAA) && more[11] == (other ? 0 : 0xAA)); /* the comment number */
            CHECK(more[4] == (folder_case ? 0 : 0xAA) && more[15] == (folder_case ? 0 : 0xAA));
            CHECK(more[0] == 0xAA && more[9] == 0xAA);
        }
}

/* ---- the preferences reader of panel_kit.h: a failed read gives no bytes ---- */
enum { noErr = 0, fsRdPerm = 1 };
static int gReadResult, gReadBytes;
static int FSpOpenDF(const int *spec, int permission, short *ref)
{
    (void)spec;
    (void)permission;
    *ref = 1;
    return noErr;
}
static int FSRead(short ref, int32_t *count, void *buffer)
{
    (void)ref;
    (void)buffer;
    *count = gReadBytes;
    return gReadResult;
}
static void FSClose(short ref)
{
    (void)ref;
}

static int32_t prefs_bytes(int result, int bytes)
{
    char buf[128];
    int spec = 0;
    short ref = 0;
    int32_t n = 0;
    gReadResult = result;
    gReadBytes = bytes;
    int found = spec; /* 0, but not a constant to the compiler (MSVC C4127) */
    PK_PREFS_READ(found, spec, ref, buf, n);
    return n;
}

static void test_prefs_read(void)
{
    CHECK(prefs_bytes(noErr, 128) == 128);
    CHECK(prefs_bytes(-39, 17) == 17); /* end of file: a short file */
    CHECK(prefs_bytes(-36, 128) == 0); /* a disk error: the buffer holds nothing */
    CHECK(prefs_bytes(-51, 40) == 0);
}

/* ---- paths ---- */
static int prepend(FsPath *p, const char *name)
{
    uint8_t pascal[64];
    size_t n = strlen(name);
    pascal[0] = (uint8_t)n;
    memcpy(pascal + 1, name, n);
    return fs_path_prepend(p, pascal);
}

static int leaf_is(const char *path, const char *want)
{
    uint8_t out[kFsNameBytes + 1];
    fs_path_leaf(out, path);
    return out[0] == strlen(want) && memcmp(out + 1, want, out[0]) == 0;
}

static void test_paths(void)
{
    FsPath p;
    char out[kFsPathBytes + 1];
    fs_path_start(&p);
    CHECK(fs_path_finish(&p, out) == -1);
    CHECK(prepend(&p, "Disk") == 0 && fs_path_finish(&p, out) == 0 && strcmp(out, "Disk:") == 0);
    fs_path_start(&p);
    CHECK(prepend(&p, "Letters") == 0 && prepend(&p, "Work") == 0 && prepend(&p, "Disk") == 0);
    CHECK(fs_path_finish(&p, out) == 0 && strcmp(out, "Disk:Work:Letters") == 0);
    CHECK(prepend(&p, "a\tb") == -1 && prepend(&p, "a\rb") == -1 && prepend(&p, "a\nb") == -1);
    CHECK(prepend(&p, "a:b") == -1 && prepend(&p, "") == -1 &&
          prepend(&p, "a name of more than thirty-one bytes") == -1);
    fs_path_start(&p);
    int added = 0;
    while (prepend(&p, "0123456789012345678901234567890") == 0)
        added++;
    CHECK(added == 8); /* 8 * 32 - 1 = 255 */
    CHECK(fs_path_finish(&p, out) == 0 && strlen(out) == kFsPathBytes);
    CHECK(leaf_is("Disk:", "Disk") && leaf_is("Disk:Work:Letters", "Letters") && leaf_is("Disk:Work:", "Work"));
    CHECK(fs_nested("Disk:a", "Disk:a") && fs_nested("Disk:a", "disk:A:b") && fs_nested("Disk:a:b", "Disk:a"));
    CHECK(fs_nested("Disk:", "Disk:a") && fs_nested("Disk:a", "Disk:"));
    CHECK(!fs_nested("Disk:a", "Disk:ab") && !fs_nested("Disk:a", "Disk:b") && !fs_nested("Disk:", "Other:"));
    CHECK(!fs_nested("Disk:", "Disk 2:a"));
}

/* ---- preferences and lines ---- */
static FsPairs gPairs;
static char gText[kFsPrefsMost + 64];

static void parse(const char *text)
{
    fs_prefs_parse(text, (int)strlen(text), &gPairs);
}

static void test_prefs(void)
{
    parse("pair=Disk:a\tOther:b\t0\npair=Disk:c d\tDisk:\t4294967295\r");
    CHECK(gPairs.count == 2 && strcmp(gPairs.pair[0].left, "Disk:a") == 0);
    CHECK(strcmp(gPairs.pair[0].right, "Other:b") == 0 && gPairs.pair[0].last == 0);
    CHECK(strcmp(gPairs.pair[1].left, "Disk:c d") == 0 && gPairs.pair[1].last == 4294967295u);
    int n = fs_prefs_write(gText, &gPairs);
    gText[n] = 0;
    CHECK(strcmp(gText, "pair=Disk:a\tOther:b\t0\npair=Disk:c d\tDisk:\t4294967295\n") == 0);
    parse("");
    CHECK(gPairs.count == 0);
    parse("junk\npair=\n" "pair=a:\tb:\n" "pair=a:\tb:\t\n" "pair=a:\tb:\t12x\n" "pair=a:\tb:\t4294967296\n"
          "pair=nocolon\tb:\t1\n" "pair=:rel\tb:\t1\n" "pair=a:\t\t1\n" "pari=a:\tb:\t1\n"
          "pair=a:\tta\tb:\t1\n" "pair=a:x\ty\tb:\t1\n" "pair=a:\tb:\t1\t\n" "pair=good:\tb:\t5\n");
    CHECK(gPairs.count == 1 && strcmp(gPairs.pair[0].left, "good:") == 0 && gPairs.pair[0].last == 5);
    /* a path too long */
    int at = sm_put(gText, 0, "pair=a:");
    for (int i = 0; i < kFsPathBytes; i++)
        gText[at++] = 'x';
    at = sm_put(gText, at, "\tb:\t1\npair=c:\td:\t2\n");
    gText[at] = 0;
    parse(gText);
    CHECK(gPairs.count == 1 && strcmp(gPairs.pair[0].left, "c:") == 0);
    /* more than eight */
    at = 0;
    for (int i = 0; i < 10; i++)
        at = sm_put(gText, at, "pair=a:\tb:\t1\n");
    gText[at] = 0;
    parse(gText);
    CHECK(gPairs.count == kFsMaxPairs);
    /* a file of 4 KB and more: what may be cut does not count */
    memset(gText, 'z', sizeof gText);
    at = kFsPrefsMost - 14;
    gText[at - 1] = '\n';
    memcpy(gText + at, "pair=a:\tb:\t123", 14);
    fs_prefs_parse(gText, kFsPrefsMost, &gPairs);
    CHECK(gPairs.count == 0);
    fs_prefs_parse(gText, kFsPrefsMost - 1, &gPairs);
    CHECK(gPairs.count == 1);
    /* the longest paths do not all fit into 4 KB */
    gPairs.count = kFsMaxPairs;
    for (int i = 0; i < kFsMaxPairs; i++) {
        memset(gPairs.pair[i].left, 'l', kFsPathBytes);
        memset(gPairs.pair[i].right, 'r', kFsPathBytes);
        gPairs.pair[i].left[kFsPathBytes] = gPairs.pair[i].right[kFsPathBytes] = 0;
        gPairs.pair[i].left[1] = gPairs.pair[i].right[1] = ':';
        gPairs.pair[i].last = 4294967295u;
    }
    CHECK(fs_prefs_write(gText, &gPairs) == -1);
    gPairs.count = 7;
    n = fs_prefs_write(gText, &gPairs);
    CHECK(n > 0 && n <= kFsPrefsMost);
    fs_prefs_parse(gText, n, &gPairs);
    CHECK(gPairs.count == 7);
}

static int date_is(uint32_t seconds, const char *want)
{
    char out[32];
    fs_date_text(out, seconds);
    if (strcmp(out, want) != 0)
        printf("date %u: %s\n", (unsigned)seconds, out);
    return strcmp(out, want) == 0;
}

static void test_lines(void)
{
    char out[64];
    CHECK(date_is(0, "\xD1") && date_is(1, "1/1/1904  0:00"));
    CHECK(date_is(59u * 86400u, "2/29/1904  0:00") && date_is(60u * 86400u, "3/1/1904  0:00"));
    CHECK(date_is(3880879500u, "12/23/2026  14:05"));
    CHECK(date_is(4294967295u, "2/6/2040  6:28"));
    FsCounts c = {2, 3, 1, 0, 4};
    fs_counts_text(out, &c);
    CHECK(strcmp(out, "Copied: 5  Folders: 1  Conflicts: 0  Errors: 4") == 0);
    FsCounts big = {100000, 100000, 100000, 100000, 100000};
    fs_counts_text(out, &big);
    CHECK(strlen(out) <= 63 && 19 + (int)strlen(out) * 6 <= kSpWidth);
}

/* ---- hit testing and scrolling ---- */
static void test_hits(void)
{
    for (int i = 0; i < kFsMainButtons; i++) {
        const FsButton *b = &kFsMain[i];
        CHECK(fs_button_at(kFsMain, kFsMainButtons, b->left, b->top) == i);
        CHECK(fs_button_at(kFsMain, kFsMainButtons, b->right - 1, b->bottom - 1) == i);
        CHECK(fs_button_at(kFsMain, kFsMainButtons, b->right, b->top) != i);
        CHECK(fs_button_at(kFsMain, kFsMainButtons, b->left, b->bottom) == -1);
    }
    for (int i = 0; i < kFsChooseButtons; i++)
        CHECK(fs_button_at(kFsPick, kFsChooseButtons, kFsPick[i].left + 3, kFsPick[i].top + 3) == i);
    CHECK(fs_main_active(kFsAdd, 0, -1) && !fs_main_active(kFsAdd, kFsMaxPairs, 0));
    CHECK(!fs_main_active(kFsRemove, 3, -1) && fs_main_active(kFsRemove, 3, 2) && !fs_main_active(kFsSync, 3, 3));
    const FsList *l = &kFsPairList;
    CHECK(fs_row_at(l, 100, l->top + 1, 0, 3) == 0 && fs_row_at(l, 100, l->top + 21, 0, 3) == 1);
    CHECK(fs_row_at(l, 100, l->top + 61, 0, 3) == -1 && fs_row_at(l, 100, l->top, 0, 3) == -1);
    CHECK(fs_row_at(l, l->left, l->top + 5, 0, 3) == -1 && fs_row_at(l, l->right - 3, l->top + 5, 0, 3) == 0);
    CHECK(fs_row_at(l, l->right - 3, l->top + 5, 0, 5) == -1); /* the scroll bar */
    CHECK(fs_row_at(l, 100, l->top + 61, 4, 8) == 7 && fs_row_at(l, 100, l->top + 81, 4, 8) == -1);
    CHECK(fs_max_top(l, 4) == 0 && fs_max_top(l, 8) == 4 && fs_clamp_top(l, 9, 8) == 4 && fs_clamp_top(l, -1, 8) == 0);
    for (int top = 0; top <= 4; top++)
        CHECK(fs_top_at(l, fs_thumb_top(l, top, 8) - l->top - kFsArrow, 8) == top);
    CHECK(fs_bar_part(l, 400, l->top, 0, 4) == kFsPartNone && fs_bar_part(l, 400, l->top, 0, 8) == kFsPartUp);
    CHECK(fs_bar_part(l, 395, l->top, 0, 8) == kFsPartNone);
    CHECK(fs_bar_part(l, 400, l->bottom - 1, 0, 8) == kFsPartDown);
    CHECK(fs_bar_part(l, 400, l->top + kFsArrow, 0, 8) == kFsPartThumb);
    CHECK(fs_bar_part(l, 400, l->top + kFsArrow, 4, 8) == kFsPartPageUp);
    CHECK(fs_bar_part(l, 400, l->bottom - kFsArrow - 1, 0, 8) == kFsPartPageDown);
    CHECK(fs_scrolled(l, kFsPartDown, 0, 8) == 1 && fs_scrolled(l, kFsPartPageDown, 0, 8) == 3);
    CHECK(fs_scrolled(l, kFsPartUp, 0, 8) == 0 && fs_scrolled(l, kFsPartPageUp, 4, 8) == 1);
    CHECK(fs_showing(l, 7, 0, 8) == 4 && fs_showing(l, 0, 4, 8) == 0 && fs_showing(l, 2, 1, 8) == 1);
}

/* ---- the windows ---- */
static FsRows gRows;

static void add_row(const char *name)
{
    uint8_t pascal[64];
    size_t n = strlen(name);
    pascal[0] = (uint8_t)n;
    memcpy(pascal + 1, name, n);
    fs_rows_add(&gRows, pascal, -1, (int32_t)n);
}

static void sample_rows(void)
{
    gRows.count = 0;
    add_row("Projects");
    add_row("Letters");
    add_row("Pictures");
    add_row("archive");
    add_row("Reports");
    fs_rows_sort(&gRows);
}

static void sample_pairs(int n)
{
    static const char *const left[3] = {"Macintosh HD:Documents:Letters", "Macintosh HD:Projects",
                                        "Macintosh HD:A folder with a long name here"};
    static const char *const right[3] = {"Backup:Letters", "Backup:Projects", "Backup:Pictures"};
    gPairs.count = n;
    for (int i = 0; i < n; i++) {
        snprintf(gPairs.pair[i].left, sizeof gPairs.pair[i].left, "%s", left[i % 3]);
        snprintf(gPairs.pair[i].right, sizeof gPairs.pair[i].right, "%s", right[i % 3]);
        gPairs.pair[i].last = 3880879500u;
        gPairs.pair[i].missing = i == 2;
    }
}

static void test_windows(void)
{
    FsCounts c = {1, 1, 0, 0, 0};
    sample_pairs(3);
    reset_drawn(kFsHeight);
    fs_draw_window(&gPairs, 1, 0, kFsDone, &c);
    CHECK(gOutside == 0 && strstr(gWords, "12/23/2026  14:05") && strstr(gWords, "Copied: 2  "));
    CHECK(strstr(gWords, "Synchronize Now") && strstr(gWords, "Pairs") && strstr(gWords, "\xC9"));
    /* the face: behind each of the three buttons and the lines; no fixed grey without a scroll bar */
    CHECK(gFaceBoxes == 4 && gGreyBoxes == 0);
    CHECK(strstr(gFaceWords, "File Synchronization\nLast synchronized:\n12/23/2026  14:05\nCopied: 2  "));
    reset_drawn(kFsHeight);
    fs_draw_window(&gPairs, -1, 0, kFsBusy, &c);
    CHECK(gOutside == 0 && strstr(gWords, "Last synchronized:\n\xD1\n") && strstr(gWords, "Synchronizing\xC9"));
    sample_pairs(kFsMaxPairs);
    reset_drawn(kFsHeight);
    fs_draw_window(&gPairs, 7, 4, kFsIdle, &c);
    CHECK(gOutside == 0 && gFaceBoxes == 4 && gGreyBoxes == 2); /* the scroll bar's two arrow boxes */
    gRows.count = 0;
    sample_rows();
    CHECK(fs_row(&gRows, 0)->name[1] == 'a' && fs_row(&gRows, 4)->name[1] == 'R');
    reset_drawn(kFsChooseHeight);
    fs_draw_choose(&gRows, 2, 0, (const uint8_t *)"\x0C" "Macintosh HD");
    CHECK(gOutside == 0 && strncmp(gWords, "Up\nMacintosh HD\narchive\n", 24) == 0 && strstr(gWords, "Choose"));
    CHECK(strcmp(gFaceWords, "Macintosh HD\n") == 0 && gFaceBoxes == 3 && gGreyBoxes == 0);
    reset_drawn(kFsChooseHeight);
    fs_draw_choose(NULL, -1, 0, NULL);
    CHECK(gOutside == 0 && strcmp(gWords, "Up\nVolumes\nCancel\nChoose\n") == 0);
    for (int i = gRows.count; i < kFsMaxRows; i++)
        add_row("more");
    CHECK(gRows.count == kFsMaxRows && !fs_rows_add(&gRows, (const uint8_t *)"\x01x", 0, 0));
    reset_drawn(kFsChooseHeight);
    fs_draw_choose(&gRows, 0, 100, (const uint8_t *)"\x01x");
    CHECK(gOutside == 0 && kFsRowList.top + 1 + kFsRowList.visible * kFsRowList.row_height < kFsRowList.bottom);
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--mvg") == 0) {
        FsCounts none = {0, 0, 0, 0, 0};
        sample_pairs(3);
        if (!preview_open(argv[2], argv[3], kFsHeight))
            return 1;
        fs_draw_window(&gPairs, 1, 0, kFsIdle, &none);
        return fclose(gOut) == 0 ? 0 : 1;
    }
    if (argc == 4 && strcmp(argv[1], "--mvg-choose") == 0) {
        sample_rows();
        if (!preview_open(argv[2], argv[3], kFsChooseHeight))
            return 1;
        fs_draw_choose(&gRows, 2, 0, (const uint8_t *)"\x0C" "Macintosh HD");
        return fclose(gOut) == 0 ? 0 : 1;
    }
    test_files();
    test_folders();
    test_skipped();
    test_depth_and_room();
    test_failures();
    test_temp_name();
    test_locked();
    test_open();
    test_remove_after_exchange();
    test_made_folders();
    test_finder_info();
    test_prefs_read();
    test_paths();
    test_prefs();
    test_lines();
    test_hits();
    test_windows();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
