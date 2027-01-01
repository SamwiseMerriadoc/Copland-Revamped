/*
 * hfs_hcopy.c — goldenpatch: add one file to a classic HFS volume with the exact on-disk result of
 * the frozen _hcopy_macbinary_keep_dates() (hfsutils 3.2.6 `hmount`/`hcopy -m`/`humount`, then the
 * frozen timestamp restore). See hfs_hcopy.h. Independent implementation of the observable
 * behaviour; no hfsutils code is used.
 *
 * What the frozen sequence leaves on the image, in order:
 *  1. hcopy mounts read-write: the MDB attribute "hardware locked" bit is cleared in memory and, at
 *     the first block write, the "cleanly unmounted" bit is cleared and drWrCnt incremented.
 *  2. The file is created: drNxtCNID++, the catalog record is inserted into the B*-tree (splitting
 *     nodes when full; the split clones the node, so a new node keeps the clone's stale bytes past
 *     its records), drFilCnt++ (drNmFls++ in the root), the parent folder valence +1.
 *  3. Each fork is written: whenever the write passes the physical length a clump
 *     (drClpSiz / drAlBlkSiz blocks) is requested from the allocation pointer, which first backs
 *     up over free blocks just before it; the largest free run up to the request is taken and the
 *     pointer left at its end; contiguous runs merge into the last extent. Bytes are written in
 *     place with no zero fill (a partial last sector keeps its old tail). When the fork is done the
 *     blocks past the logical end are freed (the allocation pointer is not moved back).
 *  4. The record is rewritten with the final lengths, extents and the MacBinary dates; at unmount
 *     the MDB is rewritten in full (volume name zero-padded, bytes 162-511 zeroed, "cleanly
 *     unmounted" set again).
 *  5. The frozen tool restores the folder dirMdDat (every leaf record of the folder, value taken
 *     from the last such record before the copy) and drLsMod (primary MDB, and the alternate MDB
 *     when it carries the HFS signature).
 */
#include "hfs_hcopy.h"
#include "coplandhost/cfmapp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned g_quit_failures;

unsigned ch_hcopy_quit_failures(void)
{
    return g_quit_failures;
}

#include "coplandhost/hfs_write.h"

#define NODE_SZ 512u
#define MAX_NRECS 35            /* most records a 512-byte node can hold (minimum record size) */
#define CAT_INDEX_KEYLEN 0x25u  /* catalog index records always carry a 37-byte key */
#define CAT_INDEX_RECLEN 42u    /* 1 + 37 key bytes (padded to 38) + 4-byte child node number */
#define ND_INDEX 0x00u
#define ND_HEADER 0x01u
#define ND_LEAF 0xFFu
#define ATRB_HLOCKED 0x0080u
#define ATRB_UMOUNTED 0x0100u
#define ATRB_SLOCKED 0x8000u
#define CDR_DIR 1u
#define CDR_FILE 2u
#define CDR_DIR_THREAD 3u
#define FILE_DATA_LEN 102u      /* packed catalog file record data */
#define ROOT_FOLDER_ID 2u
#define DIR_DATA_LEN 70u        /* packed catalog folder record data */
#define THREAD_DATA_LEN 46u     /* packed catalog thread record data */

/* Mac OS HFS catalog name ordering (Mac Roman; the case- and diacritic-folding order that catalog
 * keys sort by). Names compare by this weight, byte by byte. */
static const uint8_t hfs_name_order[256] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f,
    0x20, 0x22, 0x23, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36,
    0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46,
    0x47, 0x48, 0x58, 0x5a, 0x5e, 0x60, 0x67, 0x69, 0x6b, 0x6d, 0x73, 0x75, 0x77, 0x79, 0x7b, 0x7f,
    0x8d, 0x8f, 0x91, 0x93, 0x96, 0x98, 0x9f, 0xa1, 0xa3, 0xa5, 0xa8, 0xaa, 0xab, 0xac, 0xad, 0xae,
    0x54, 0x48, 0x58, 0x5a, 0x5e, 0x60, 0x67, 0x69, 0x6b, 0x6d, 0x73, 0x75, 0x77, 0x79, 0x7b, 0x7f,
    0x8d, 0x8f, 0x91, 0x93, 0x96, 0x98, 0x9f, 0xa1, 0xa3, 0xa5, 0xa8, 0xaf, 0xb0, 0xb1, 0xb2, 0xb3,
    0x4c, 0x50, 0x5c, 0x62, 0x7d, 0x81, 0x9a, 0x55, 0x4a, 0x56, 0x4c, 0x4e, 0x50, 0x5c, 0x62, 0x64,
    0x65, 0x66, 0x6f, 0x70, 0x71, 0x72, 0x7d, 0x89, 0x8a, 0x8b, 0x81, 0x83, 0x9c, 0x9d, 0x9e, 0x9a,
    0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0x95, 0xbb, 0xbc, 0xbd, 0xbe, 0xbf, 0xc0, 0x52, 0x85,
    0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xcb, 0x57, 0x8c, 0xcc, 0x52, 0x85,
    0xcd, 0xce, 0xcf, 0xd0, 0xd1, 0xd2, 0xd3, 0x26, 0x27, 0xd4, 0x20, 0x4a, 0x4e, 0x83, 0x87, 0x87,
    0xd5, 0xd6, 0x24, 0x25, 0x2d, 0x2e, 0xd7, 0xd8, 0xa7, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xdf,
    0xe0, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xeb, 0xec, 0xed, 0xee, 0xef,
    0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff,
};

/* ---- catalog B*-tree -------------------------------------------------------------------------- */

typedef struct {
    uint32_t nnum;
    uint32_t flink, blink;
    uint8_t type, height;
    uint16_t nrecs, resv2;
    int rnum; /* record the last search stopped at (-1: before the first) */
    uint16_t roff[MAX_NRECS + 1];
    uint8_t data[NODE_SZ];
} hc_node;

typedef struct {
    ch_buf *ct; /* the catalog fork, edited in place */
    uint16_t depth;
    uint32_t root, nrecs, lnode, nnodes, free;
    uint8_t *map; /* header node map record (2048 node bits) */
    int hdr_dirty;
    int join_left; /* a removal may merge a leaf into its left sibling (ch_hcopy_delete_file_joining) */
} hc_tree;

typedef struct {
    uint32_t parid;
    char name[32];
} hc_key;

static int map_test(const uint8_t *map, uint32_t n)
{
    return (map[n >> 3] >> (7 - (n & 7))) & 1;
}

static void node_check(const hc_tree *t, uint32_t nnum)
{
    if ((nnum > 0 && nnum >= t->nnodes) || !map_test(t->map, nnum))
        ch_die("catalog: B*-tree node %u is not allocated", nnum);
}

static void node_get(const hc_tree *t, uint32_t nnum, hc_node *n)
{
    const uint8_t *d;
    unsigned i;
    node_check(t, nnum);
    memcpy(n->data, t->ct->p + (size_t)nnum * NODE_SZ, NODE_SZ);
    d = n->data;
    n->nnum = nnum;
    n->flink = ch_rd32(d);
    n->blink = ch_rd32(d + 4);
    n->type = d[8];
    n->height = d[9];
    n->nrecs = ch_rd16(d + 10);
    n->resv2 = ch_rd16(d + 12);
    n->rnum = -1;
    if (n->nrecs > MAX_NRECS)
        ch_die("catalog: node %u has too many records", nnum);
    for (i = 0; i <= n->nrecs; i++)
        n->roff[i] = ch_rd16(d + NODE_SZ - 2 * (i + 1));
    for (i = 0; i < n->nrecs; i++)
        if (n->roff[i] < 14 || n->roff[i] > n->roff[i + 1])
            ch_die("catalog: node %u has a malformed record table", nnum);
    if (n->roff[n->nrecs] + 2u * (n->nrecs + 1u) > NODE_SZ)
        ch_die("catalog: node %u records overlap its offset table", nnum);
}

static void node_put(hc_tree *t, hc_node *n)
{
    uint8_t *d = n->data;
    unsigned i;
    node_check(t, n->nnum);
    ch_wr32(d, n->flink);
    ch_wr32(d + 4, n->blink);
    d[8] = n->type;
    d[9] = n->height;
    ch_wr16(d + 10, n->nrecs);
    ch_wr16(d + 12, n->resv2);
    for (i = 0; i <= n->nrecs; i++)
        ch_wr16(d + NODE_SZ - 2 * (i + 1), n->roff[i]);
    memcpy(t->ct->p + (size_t)n->nnum * NODE_SZ, d, NODE_SZ);
}

/* Claim the lowest free node (n keeps its other contents). */
static void node_new(hc_tree *t, hc_node *n)
{
    uint32_t num = 0;
    if (t->free == 0)
        ch_die("catalog: B*-tree full");
    while (num < t->nnodes && map_test(t->map, num))
        num++;
    if (num == t->nnodes)
        ch_die("catalog: free B*-tree node not found");
    n->nnum = num;
    t->map[num >> 3] = (uint8_t)(t->map[num >> 3] | (0x80u >> (num & 7)));
    t->free--;
    t->hdr_dirty = 1;
}

static void node_init(hc_node *n, uint8_t type, uint8_t height)
{
    memset(n, 0, sizeof(*n));
    n->type = type;
    n->height = height;
    n->rnum = -1;
    n->roff[0] = 14;
}

static unsigned key_skip(const uint8_t *rec)
{
    return (1u + rec[0] + 1u) & ~1u;
}

/* Unpack the catalog key at rec (avail bytes readable): parent ID and the name as a C string. */
static void key_unpack(const uint8_t *rec, size_t avail, hc_key *k)
{
    unsigned len;
    if (avail < 7)
        ch_die("catalog: truncated key");
    k->parid = ch_rd32(rec + 2);
    len = rec[6];
    if (len == 0 || len >= sizeof(k->name))
        len = 0;
    if (7u + len > avail)
        ch_die("catalog: key name runs past its node");
    memcpy(k->name, rec + 7, len);
    k->name[len] = 0;
}

static int key_compare(const hc_key *a, const hc_key *b)
{
    const unsigned char *s1 = (const unsigned char *)a->name, *s2 = (const unsigned char *)b->name;
    if (a->parid != b->parid)
        return a->parid < b->parid ? -1 : 1;
    while (*s1 && *s2) {
        int diff = hfs_name_order[*s1] - hfs_name_order[*s2];
        if (diff)
            return diff;
        s1++, s2++;
    }
    if (!*s1 && *s2)
        return -1;
    if (*s1 && !*s2)
        return 1;
    return 0;
}

/* Find the record with record's key, or the one it would follow; sets n->rnum. 1 = exact match. */
static int node_search(hc_node *n, const uint8_t *record)
{
    hc_key k1, k2;
    int i, comp = -1;
    key_unpack(record, NODE_SZ, &k2);
    for (i = n->nrecs; i-- > 0;) {
        const uint8_t *rec = n->data + n->roff[i];
        if (rec[0] == 0)
            continue; /* deleted record */
        key_unpack(rec, NODE_SZ - n->roff[i], &k1);
        comp = key_compare(&k1, &k2);
        if (comp <= 0)
            break;
    }
    n->rnum = i;
    return comp == 0;
}

/* Index record pointing at child (key: the child's first key, forced to the 37-byte form). */
static void node_index(const hc_node *child, uint8_t *record, unsigned *reclen)
{
    const uint8_t *key = child->data + child->roff[0];
    if (child->nrecs == 0 || key[0] > CAT_INDEX_KEYLEN)
        ch_die("catalog: cannot index node %u", child->nnum);
    record[0] = CAT_INDEX_KEYLEN;
    memset(record + 1, 0, CAT_INDEX_KEYLEN);
    memcpy(record + 1, key + 1, key[0]);
    ch_wr32(record + key_skip(record), child->nnum);
    if (reclen)
        *reclen = CAT_INDEX_RECLEN;
}

/* Insert record after n->rnum; the caller has made sure it fits. */
static void node_insert_at(hc_node *n, const uint8_t *record, unsigned reclen)
{
    int rnum = n->rnum + 1, i;
    unsigned from = n->roff[rnum], end = n->roff[n->nrecs];
    if (n->nrecs >= MAX_NRECS || end + reclen + 2u * (n->nrecs + 2u) > NODE_SZ)
        ch_die("catalog: node %u overflows", n->nnum);
    memmove(n->data + from + reclen, n->data + from, end - from);
    n->nrecs++;
    for (i = n->nrecs; i > rnum; i--)
        n->roff[i] = (uint16_t)(n->roff[i - 1] + reclen);
    memcpy(n->data + n->roff[rnum], record, reclen);
}

/* Drop deleted records (key length 0), packing the rest down in place. */
static void node_compact(hc_node *n)
{
    unsigned offset = 14, i, kept = 0;
    uint8_t *ptr = n->data + 14;
    for (i = 0; i < n->nrecs; i++) {
        const uint8_t *rec = n->data + n->roff[i];
        unsigned len = (unsigned)(n->roff[i + 1] - n->roff[i]);
        if (rec[0] > 0) {
            n->roff[kept++] = (uint16_t)offset;
            offset += len;
            if (ptr == rec)
                ptr += len;
            else
                while (len--)
                    *ptr++ = *rec++;
        }
    }
    n->roff[kept] = (uint16_t)offset;
    n->nrecs = (uint16_t)kept;
}

/* Split left into left + a new right node and insert record into the right half; on return
 * record/reclen hold the index record the parent must take for the new node. */
static void node_split(hc_tree *t, hc_node *left, uint8_t *record, unsigned *reclen)
{
    hc_node right_node, *right = &right_node, *side = NULL;
    int mark, i;

    *right = *left; /* the clone keeps left's bytes; compaction leaves the tail stale */
    node_new(t, right);
    left->flink = right->nnum;
    right->blink = left->nnum;

    mark = (int)((unsigned)(left->roff[left->nrecs] - left->roff[0]) + 2u * left->nrecs + *reclen + 2u) >> 1;
    if (left->rnum == -1) {
        side = left;
        mark -= (int)*reclen + 2;
    }
    for (i = 0; i < left->nrecs; i++) {
        hc_node *np = (mark > 0) ? right : left;
        uint8_t *rec = np->data + np->roff[i];
        mark -= (np->roff[i + 1] - np->roff[i]) + 2;
        rec[0] = 0; /* delete from this half */
        if (left->rnum == i) {
            side = (mark > 0) ? left : right;
            mark -= (int)*reclen + 2;
        }
    }
    node_compact(left);
    node_compact(right);
    if (!side)
        ch_die("catalog: split found no node for the new record");
    node_search(side, record);
    node_insert_at(side, record, *reclen);
    node_put(t, left);
    node_put(t, right);

    node_index(right, record, reclen);
    if (t->lnode == left->nnum) {
        t->lnode = right->nnum;
        t->hdr_dirty = 1;
    }
    if (right->flink > 0) {
        hc_node sib;
        node_get(t, right->flink, &sib);
        sib.blink = right->nnum;
        node_put(t, &sib);
    }
}

static void node_insert(hc_tree *t, hc_node *n, uint8_t *record, unsigned *reclen)
{
    unsigned used = n->roff[n->nrecs] + 2u * (n->nrecs + 1u);
    if (n->nrecs >= MAX_NRECS || *reclen + 2u > NODE_SZ - used) {
        node_split(t, n, record, reclen);
        return;
    }
    node_insert_at(n, record, *reclen);
    *reclen = 0;
    node_put(t, n);
}

static void tree_insertx(hc_tree *t, hc_node *n, uint8_t *record, unsigned *reclen)
{
    if (node_search(n, record))
        ch_die("catalog: record already exists");
    if (n->type == ND_INDEX) {
        uint8_t *rec;
        hc_node child;
        if (n->nrecs == 0)
            ch_die("catalog: empty index node %u", n->nnum);
        rec = n->data + n->roff[n->rnum == -1 ? 0 : n->rnum];
        if ((size_t)(rec - n->data) + key_skip(rec) + 4u > NODE_SZ)
            ch_die("catalog: index record runs past node %u", n->nnum);
        node_get(t, ch_rd32(rec + key_skip(rec)), &child);
        tree_insertx(t, &child, record, reclen);
        if (n->rnum == -1) {
            /* the new key sorts first: the parent's first index key follows the child */
            if ((unsigned)(n->roff[1] - n->roff[0]) != CAT_INDEX_RECLEN)
                ch_die("catalog: unexpected index record length in node %u", n->nnum);
            node_index(&child, rec, NULL);
            if (*reclen == 0) {
                node_put(t, n);
                return;
            }
        }
        if (*reclen)
            node_insert(t, n, record, reclen);
    } else if (n->type == ND_LEAF) {
        node_insert(t, n, record, reclen);
    } else {
        ch_die("catalog: unexpected B*-tree node type 0x%02x", n->type);
    }
}

static void tree_insert(hc_tree *t, const uint8_t *record, unsigned reclen)
{
    hc_node root;
    uint8_t newrec[256];
    unsigned len = reclen;
    if (t->root == 0)
        ch_die("catalog: empty B*-tree");
    if (reclen > sizeof(newrec))
        ch_die("catalog: record too long");
    node_get(t, t->root, &root);
    memcpy(newrec, record, reclen);
    tree_insertx(t, &root, newrec, &len);
    if (len) { /* the root split: a new root takes both halves */
        uint8_t oroot[CAT_INDEX_RECLEN];
        unsigned orootlen;
        uint8_t height = (uint8_t)(root.height + 1u);
        node_index(&root, oroot, &orootlen);
        node_init(&root, ND_INDEX, height);
        node_new(t, &root);
        t->depth++;
        t->root = root.nnum;
        node_search(&root, oroot);
        node_insert_at(&root, oroot, orootlen);
        node_search(&root, newrec);
        node_insert_at(&root, newrec, len);
        node_put(t, &root);
    }
    t->nrecs++;
    t->hdr_dirty = 1;
}

/* Packed catalog key (parid, name); returns the key's on-disk length (padded to even). */
static unsigned key_make(uint8_t *out, uint32_t parid, const char *name)
{
    size_t n = strlen(name), len = n + 1;
    memset(out, 0, 38);
    out[0] = (uint8_t)(5 + len + (len & 1));
    ch_wr32(out + 2, parid);
    out[6] = (uint8_t)n;
    memcpy(out + 7, name, n);
    return key_skip(out);
}

/* After a removal: if all of the leaf child's records fit into its left sibling under the same parent, move them
 * there, free the child and drop its index record from parent. The child is not written back, so the freed node
 * keeps its bytes from before the removal, as hfsutils leaves it. Returns 1 if it merged. */
static int leaf_join_left(hc_tree *t, hc_node *parent, const hc_node *child)
{
    hc_node left;
    uint8_t *rec;
    unsigned used, moved, end, i;

    if (parent->rnum < 1 || child->nrecs == 0)
        return 0;
    rec = parent->data + parent->roff[parent->rnum - 1];
    if ((size_t)(rec - parent->data) + key_skip(rec) + 4u > NODE_SZ)
        ch_die("catalog: index record runs past node %u", parent->nnum);
    node_get(t, ch_rd32(rec + key_skip(rec)), &left);
    used = left.roff[left.nrecs] + 2u * (left.nrecs + 1u);
    moved = (unsigned)(child->roff[child->nrecs] - child->roff[0]);
    if (left.type != ND_LEAF || left.flink != child->nnum || left.nrecs + child->nrecs > MAX_NRECS ||
        used + moved + 2u * child->nrecs > NODE_SZ)
        return 0;
    end = left.roff[left.nrecs];
    memcpy(left.data + end, child->data + child->roff[0], moved);
    for (i = 1; i <= child->nrecs; i++)
        left.roff[left.nrecs + i] = (uint16_t)(end + child->roff[i] - child->roff[0]);
    left.nrecs = (uint16_t)(left.nrecs + child->nrecs);
    left.flink = child->flink;
    node_put(t, &left);
    if (child->flink > 0) {
        hc_node sib;
        node_get(t, child->flink, &sib);
        sib.blink = left.nnum;
        node_put(t, &sib);
    }
    if (t->lnode == child->nnum)
        t->lnode = left.nnum;
    t->map[child->nnum >> 3] = (uint8_t)(t->map[child->nnum >> 3] & ~(0x80u >> (child->nnum & 7)));
    t->free++;
    t->hdr_dirty = 1;
    parent->data[parent->roff[parent->rnum]] = 0;
    node_compact(parent);
    node_put(t, parent);
    return 1;
}

/* Take the leaf record with key (a packed catalog key) out of the subtree of n. Returns 1 if n's first key is
 * now another one, so that the index record above has to follow. A node is never emptied. */
static int tree_removex(hc_tree *t, hc_node *n, const uint8_t *key)
{
    int found = node_search(n, key);
    if (n->type == ND_INDEX) {
        uint8_t *rec;
        hc_node child;
        if (n->rnum < 0)
            ch_die("catalog: no record to remove under node %u", n->nnum);
        rec = n->data + n->roff[n->rnum];
        if ((size_t)(rec - n->data) + key_skip(rec) + 4u > NODE_SZ)
            ch_die("catalog: index record runs past node %u", n->nnum);
        node_get(t, ch_rd32(rec + key_skip(rec)), &child);
        found = tree_removex(t, &child, key);
        if (t->join_left && child.type == ND_LEAF) {
            if (leaf_join_left(t, n, &child))
                return 0; /* not the first child, so n's first key stays */
            node_put(t, &child);
        }
        if (!found)
            return 0;
        if ((unsigned)(n->roff[n->rnum + 1] - n->roff[n->rnum]) != CAT_INDEX_RECLEN)
            ch_die("catalog: unexpected index record length in node %u", n->nnum);
        node_index(&child, rec, NULL);
        node_put(t, n);
        return n->rnum == 0;
    }
    if (n->type != ND_LEAF || !found)
        ch_die("catalog: no record to remove in node %u", n->nnum);
    if (n->nrecs < 2)
        ch_die("catalog: removing a record would empty node %u (not supported)", n->nnum);
    found = n->rnum;
    n->data[n->roff[found]] = 0;
    node_compact(n);
    if (!t->join_left || n->nnum == t->root)
        node_put(t, n); /* else the index node above writes it, unless it is merged away */
    return found == 0;
}

static void tree_remove(hc_tree *t, uint32_t parid, const char *name)
{
    hc_node root;
    uint8_t key[38];
    if (t->root == 0)
        ch_die("catalog: empty B*-tree");
    key_make(key, parid, name);
    node_get(t, t->root, &root);
    (void)tree_removex(t, &root, key);
    t->nrecs--;
    t->hdr_dirty = 1;
}

/* The leaf record with key (parid, name); dies if there is none. */
static void tree_find(const hc_tree *t, uint32_t parid, const char *name, hc_node *n)
{
    uint8_t key[38];
    uint32_t nnum = t->root;
    key_make(key, parid, name);
    if (nnum == 0)
        ch_die("catalog: empty B*-tree");
    for (;;) {
        int found;
        const uint8_t *rec;
        node_get(t, nnum, n);
        found = node_search(n, key);
        if (n->type == ND_INDEX) {
            if (n->rnum == -1)
                ch_die("catalog: no record for %u:%s", parid, name);
            rec = n->data + n->roff[n->rnum];
            if ((size_t)(rec - n->data) + key_skip(rec) + 4u > NODE_SZ)
                ch_die("catalog: index record runs past node %u", n->nnum);
            nnum = ch_rd32(rec + key_skip(rec));
        } else if (n->type == ND_LEAF) {
            if (!found)
                ch_die("catalog: no record for %u:%s", parid, name);
            return;
        } else {
            ch_die("catalog: unexpected B*-tree node type 0x%02x", n->type);
        }
    }
}

/* Record data of the record n->rnum points at, with room for need bytes. */
static uint8_t *rec_data(hc_node *n, unsigned need)
{
    uint8_t *rec = n->data + n->roff[n->rnum];
    size_t off = (size_t)(rec - n->data) + key_skip(rec);
    if (off + need > n->roff[n->rnum + 1])
        ch_die("catalog: record in node %u is too short", n->nnum);
    return n->data + off;
}

static void tree_open(hc_tree *t, ch_buf *ct)
{
    const uint8_t *h;
    if (ct->len < NODE_SZ)
        ch_die("catalog: no header node");
    h = ct->p;
    if (h[8] != ND_HEADER || ch_rd16(h + 10) != 3 || ch_rd16(h + 510) != 0x00e || ch_rd16(h + 508) != 0x078 ||
        ch_rd16(h + 506) != 0x0f8 || ch_rd16(h + 504) != 0x1f8)
        ch_die("catalog: malformed B*-tree header node");
    if (ch_rd32(h) != 0)
        ch_die("catalog: B*-tree map nodes are not supported");
    t->ct = ct;
    t->depth = ch_rd16(h + 14);
    t->root = ch_rd32(h + 16);
    t->nrecs = ch_rd32(h + 20);
    t->lnode = ch_rd32(h + 28);
    t->nnodes = ch_rd32(h + 36);
    t->free = ch_rd32(h + 40);
    t->map = ct->p + 0xf8;
    t->hdr_dirty = 0;
    t->join_left = 0;
    if (ch_rd16(h + 32) != NODE_SZ)
        ch_die("catalog: unsupported B*-tree node size");
    if (t->nnodes > 256u * 8u || (size_t)t->nnodes * NODE_SZ > ct->len)
        ch_die("catalog: B*-tree node count does not fit its fork and header map");
}

static void tree_close(hc_tree *t)
{
    uint8_t *h = t->ct->p;
    if (!t->hdr_dirty)
        return;
    ch_wr16(h + 14, t->depth);
    ch_wr32(h + 16, t->root);
    ch_wr32(h + 20, t->nrecs);
    ch_wr32(h + 28, t->lnode);
    ch_wr32(h + 40, t->free);
}

/* ---- volume: MDB, bitmap, forks ---------------------------------------------------------------- */

typedef struct {
    ch_buf *img;
    const ch_hfs *v;
    uint8_t *mdb;
    uint8_t *vbm;
    uint32_t vbm_bits;
    uint32_t nmalblks, alblksiz, clump_blocks;
    uint16_t atrb, nmfls, allocptr, freebks;
    uint32_t nxtcnid, wrcnt, filcnt;
} hc_vol;

typedef struct {
    uint16_t ext[6]; /* (start, count) x 3 */
    uint32_t lglen, pylen;
} hc_fork;

static int vbm_test(const hc_vol *vol, uint32_t n)
{
    if (n >= vol->vbm_bits)
        ch_die("volume bitmap: block %u is past the bitmap", n);
    return (vol->vbm[n >> 3] >> (7 - (n & 7))) & 1;
}

static void vbm_set(hc_vol *vol, uint32_t n, int on)
{
    uint8_t bit = (uint8_t)(0x80u >> (n & 7));
    (void)vbm_test(vol, n);
    vol->vbm[n >> 3] = (uint8_t)(on ? (vol->vbm[n >> 3] | bit) : (vol->vbm[n >> 3] & ~bit));
}

/* First write after mounting: the volume is marked in use and its write count advances. */
static void vol_dirty(hc_vol *vol)
{
    if (vol->atrb & ATRB_UMOUNTED) {
        vol->atrb = (uint16_t)(vol->atrb & ~ATRB_UMOUNTED);
        vol->wrcnt++;
    }
}

/* One clump: the largest free run (up to the clump) from the allocation pointer. */
static void vol_alloc(hc_vol *vol, uint16_t *start_out, uint16_t *count_out)
{
    uint32_t request = vol->clump_blocks, found = 0, foundat = 0, start, end, pt;
    int wrap = 0;
    if (vol->freebks == 0)
        ch_die("volume full");
    start = vol->allocptr;
    end = vol->nmalblks;
    if (!vbm_test(vol, start))
        while (start > 0 && !vbm_test(vol, start - 1))
            start--;
    pt = start;
    for (;;) {
        uint32_t mark;
        while (pt < end && vbm_test(vol, pt))
            pt++;
        if (wrap && pt >= start)
            break;
        mark = pt;
        while (pt < end && pt - mark < request && !vbm_test(vol, pt))
            pt++;
        if (pt - mark > found) {
            found = pt - mark;
            foundat = mark;
        }
        if (wrap && pt >= start)
            break;
        if (pt == end) {
            pt = 0;
            wrap = 1;
        }
        if (found == request)
            break;
    }
    if (found == 0 || found > vol->freebks)
        ch_die("bad volume bitmap or free block count");
    vol_dirty(vol);
    vol->allocptr = (uint16_t)pt;
    vol->freebks = (uint16_t)(vol->freebks - found);
    for (pt = foundat; pt < foundat + found; pt++)
        vbm_set(vol, pt, 1);
    *start_out = (uint16_t)foundat;
    *count_out = (uint16_t)found;
}

static void vol_free(hc_vol *vol, uint32_t start, uint32_t len)
{
    uint32_t pt;
    vol_dirty(vol);
    vol->freebks = (uint16_t)(vol->freebks + len);
    for (pt = start; pt < start + len; pt++)
        vbm_set(vol, pt, 0);
}

/* Append a run to the fork: it merges into the last extent when contiguous with it. */
static void fork_add_extent(const hc_vol *vol, hc_fork *fk, uint16_t start, uint16_t count)
{
    uint32_t s = 0, end = fk->pylen / vol->alblksiz;
    int i = -1;
    if (s < end) {
        for (i = 0; i < 3; i++) {
            uint32_t num = fk->ext[2 * i + 1];
            s += num;
            if (s == end)
                break;
            if (s > end)
                ch_die("file extents exceed file physical length");
            if (num == 0)
                ch_die("empty file extent");
        }
        if (s != end)
            ch_die("file needs an extents-overflow record (not supported)");
    }
    if (i >= 0 && (uint32_t)fk->ext[2 * i] + fk->ext[2 * i + 1] == start) {
        fk->ext[2 * i + 1] = (uint16_t)(fk->ext[2 * i + 1] + count);
    } else if (++i < 3) {
        fk->ext[2 * i] = start;
        fk->ext[2 * i + 1] = count;
    } else {
        ch_die("file needs an extents-overflow record (not supported)");
    }
    fk->pylen += (uint32_t)count * vol->alblksiz;
}

/* Allocation block blk of the fork, as a volume allocation block. */
static uint32_t fork_block(const hc_fork *fk, uint32_t blk)
{
    int i;
    for (i = 0; i < 3; i++) {
        if (blk < fk->ext[2 * i + 1])
            return (uint32_t)fk->ext[2 * i] + blk;
        blk -= fk->ext[2 * i + 1];
    }
    ch_die("fork block beyond its extents");
}

static void fork_write(hc_vol *vol, hc_fork *fk, const uint8_t *data, size_t len)
{
    size_t pos = 0;
    if (len > 0x7fffffffu)
        ch_die("fork too large");
    while (fk->pylen < len) {
        uint16_t start, count;
        vol_alloc(vol, &start, &count);
        fork_add_extent(vol, fk, start, count);
    }
    while (pos < len) {
        uint32_t blk = (uint32_t)(pos / vol->alblksiz), off = (uint32_t)(pos % vol->alblksiz);
        size_t n = vol->alblksiz - off;
        uint64_t at = vol->v->ab_base + (uint64_t)fork_block(fk, blk) * vol->alblksiz + off;
        if (n > len - pos)
            n = len - pos;
        if (at + n > vol->img->len)
            ch_die("fork write runs past the end of the image");
        memcpy(vol->img->p + at, data + pos, n); /* in place: no zero fill */
        pos += n;
    }
    fk->lglen = (uint32_t)len;
}

/* Free the blocks past the logical end (the allocation pointer stays where it is). */
static void fork_trunc(hc_vol *vol, hc_fork *fk)
{
    uint32_t al = vol->alblksiz, newpy = (fk->lglen / al + (fk->lglen % al != 0)) * al;
    uint32_t dlen, start = 0, end;
    int i = -1;
    if (newpy > fk->pylen)
        ch_die("file size exceeds physical length");
    if (newpy == fk->pylen)
        return;
    dlen = (fk->pylen - newpy) / al;
    end = newpy / al;
    if (start < end) {
        for (i = 0; i < 3; i++) {
            uint32_t num = fk->ext[2 * i + 1];
            start += num;
            if (start >= end)
                break;
            if (num == 0)
                ch_die("empty file extent");
        }
        if (start < end)
            ch_die("file needs an extents-overflow record (not supported)");
    }
    if (start > end) {
        fk->ext[2 * i + 1] = (uint16_t)(fk->ext[2 * i + 1] - (start - end));
        dlen -= start - end;
        vol_free(vol, (uint32_t)fk->ext[2 * i] + fk->ext[2 * i + 1], start - end);
    }
    fk->pylen = newpy;
    while (dlen && ++i < 3) {
        uint32_t num = fk->ext[2 * i + 1];
        if (num == 0)
            ch_die("empty file extent");
        if (num > dlen)
            ch_die("file extents exceed physical size");
        dlen -= num;
        vol_free(vol, fk->ext[2 * i], num);
        fk->ext[2 * i] = 0;
        fk->ext[2 * i + 1] = 0;
    }
    if (dlen)
        ch_die("file needs an extents-overflow record (not supported)");
}

/* ---- the frozen timestamp restore --------------------------------------------------------------- */

/* Catalog offsets of the dirMdDat of every leaf-typed node's folder record whose dirDirID is
 * folder_id, scanning every node of the fork as the frozen _folder_records() does (free nodes
 * that still carry leaf bytes included). Returns the count; *last gets the last offset. */
static size_t folder_mddat_offsets(const ch_buf *ct, uint32_t folder_id, size_t *offs, size_t cap, size_t *last)
{
    size_t node_idx, n = 0;
    for (node_idx = 0; node_idx < ct->len / NODE_SZ; node_idx++) {
        const uint8_t *node = ct->p + node_idx * NODE_SZ;
        unsigned ri, nrecs;
        if (node[8] != ND_LEAF)
            continue;
        nrecs = ch_rd16(node + 10);
        if (nrecs > 256)
            ch_die("catalog: leaf node %lu record table overruns the node", (unsigned long)node_idx);
        for (ri = 0; ri < nrecs; ri++) {
            unsigned ro = ch_rd16(node + NODE_SZ - 2 * (ri + 1)), klen, doff;
            if (ro >= NODE_SZ)
                ch_die("catalog: record offset past node %lu", (unsigned long)node_idx);
            klen = node[ro];
            if (klen == 0)
                continue;
            doff = ro + 1 + klen + ((1 + klen) % 2);
            if (doff + 18 > NODE_SZ)
                ch_die("catalog: record runs past node %lu", (unsigned long)node_idx);
            if (node[doff] == CDR_DIR && ch_rd32(node + doff + 6) == folder_id) {
                if (n == cap)
                    ch_die("catalog: too many records for folder %u", folder_id);
                offs[n++] = node_idx * NODE_SZ + doff;
            }
        }
    }
    if (n && last)
        *last = offs[n - 1];
    return n;
}

size_t ch_hcopy_folder_record(const ch_buf *ct, uint32_t folder_id)
{
    size_t offs[16], last = 0;
    if (folder_mddat_offsets(ct, folder_id, offs, sizeof offs / sizeof offs[0], &last) == 0)
        ch_die("catalog: no folder record for folder %u", folder_id);
    return last;
}

uint32_t ch_hcopy_child_folder(const ch_buf *ct, uint32_t parent, const char *name)
{
    /* _parse_catalog_raw's dirs: CNID -> (parent, name) over the folder records of every
     * leaf-typed node, a later record of the same CNID replacing an earlier one. */
    struct { uint32_t id, par; uint8_t len; uint8_t name[31]; } *dirs = NULL;
    size_t ndirs = 0, cap = 0, node_idx, k, nlen = strlen(name);
    uint32_t hit = 0;
    unsigned hits = 0;
    if (ct->len < NODE_SZ || ct->p[8] != 0x01)
        ch_die("Invalid Catalog B-tree node 0 header");
    for (node_idx = 0; node_idx < ct->len / NODE_SZ; node_idx++) {
        const uint8_t *node = ct->p + node_idx * NODE_SZ;
        unsigned ri, nrecs;
        if (node[8] != ND_LEAF)
            continue;
        nrecs = ch_rd16(node + 10);
        if (nrecs > 256)
            ch_die("catalog: leaf node %lu record table overruns the node", (unsigned long)node_idx);
        for (ri = 0; ri < nrecs; ri++) {
            unsigned ro = ch_rd16(node + NODE_SZ - 2 * (ri + 1)), klen, doff, kl;
            uint32_t id;
            if (ro >= NODE_SZ)
                ch_die("catalog: record offset past node %lu", (unsigned long)node_idx);
            klen = node[ro];
            if (klen == 0)
                continue;
            doff = ro + 1 + klen + ((1 + klen) % 2);
            if (ro + 7 + node[ro + 6] > NODE_SZ || doff + 10 > NODE_SZ || node[doff] != CDR_DIR)
                continue;
            id = ch_rd32(node + doff + 6);
            for (k = 0; k < ndirs && dirs[k].id != id; k++)
                ;
            if (k == ndirs) {
                if (ndirs == cap) {
                    cap = cap ? 2 * cap : 64;
                    dirs = ch_xrealloc(dirs, cap * sizeof *dirs);
                }
                ndirs++;
            }
            kl = node[ro + 6] < 31 ? node[ro + 6] : 31;
            dirs[k].id = id;
            dirs[k].par = ch_rd32(node + ro + 2);
            dirs[k].len = (uint8_t)kl;
            memcpy(dirs[k].name, node + ro + 7, kl);
        }
    }
    for (k = 0; k < ndirs; k++)
        if (dirs[k].par == parent && dirs[k].len == nlen && memcmp(dirs[k].name, name, nlen) == 0) {
            hit = dirs[k].id;
            hits++;
        }
    free(dirs);
    return hits == 1 ? hit : 0;
}

int ch_hcopy_has_child(const ch_buf *ct, uint32_t parent, const char *name)
{
    size_t nlen = strlen(name), seen = 0, k;
    uint32_t node_idx;

    if (ct->len < NODE_SZ || ct->p[8] != 0x01)
        ch_die("Invalid Catalog B-tree node 0 header");
    for (node_idx = ch_rd32(ct->p + 24); node_idx != 0; node_idx = ch_rd32(ct->p + (size_t)node_idx * NODE_SZ)) {
        const uint8_t *node;
        unsigned ri, nrecs;
        if (node_idx >= ct->len / NODE_SZ || ++seen > ct->len / NODE_SZ)
            ch_die("catalog: the chain of leaf nodes is damaged");
        node = ct->p + (size_t)node_idx * NODE_SZ;
        nrecs = ch_rd16(node + 10);
        if (node[8] != ND_LEAF || nrecs > MAX_NRECS)
            ch_die("catalog: node %lu is not a leaf node", (unsigned long)node_idx);
        for (ri = 0; ri < nrecs; ri++) {
            unsigned ro = ch_rd16(node + NODE_SZ - 2 * (ri + 1)), klen, doff;
            if (ro >= NODE_SZ - 8)
                ch_die("catalog: record offset past node %lu", (unsigned long)node_idx);
            klen = node[ro];
            doff = ro + 1 + klen + ((1 + klen) % 2);
            if (klen == 0 || ch_rd32(node + ro + 2) != parent || node[ro + 6] != nlen || ro + 7 + nlen > NODE_SZ ||
                doff >= NODE_SZ || (node[doff] != CDR_DIR && node[doff] != CDR_FILE))
                continue;
            for (k = 0; k < nlen && hfs_name_order[node[ro + 7 + k]] == hfs_name_order[(uint8_t)name[k]]; k++)
                ;
            if (k == nlen)
                return 1;
        }
    }
    return 0;
}

/* ---- entry point ------------------------------------------------------------------------------- */

/* hmount: mount read-write and open the catalog held in *ct. */
static void vol_mount(hc_vol *volp, hc_tree *cat, ch_buf *img, const ch_hfs *v, ch_buf *ct, uint8_t *m)
{
    hc_vol vol;
    ch_buf xt;

    memset(&vol, 0, sizeof(vol));
    vol.img = img;
    vol.v = v;
    vol.mdb = m;
    vol.atrb = ch_rd16(m + 10);
    vol.nmfls = ch_rd16(m + 12);
    vol.allocptr = ch_rd16(m + 16);
    vol.nmalblks = ch_rd16(m + 18);
    vol.alblksiz = ch_rd32(m + 20);
    vol.nxtcnid = ch_rd32(m + 30);
    vol.freebks = ch_rd16(m + 34);
    vol.wrcnt = ch_rd32(m + 70);
    vol.filcnt = ch_rd32(m + 84);
    if (vol.alblksiz == 0 || vol.alblksiz % 512 != 0)
        ch_die("bad volume allocation block size");
    vol.clump_blocks = ch_rd32(m + 24) / vol.alblksiz;
    if (vol.clump_blocks == 0)
        ch_die("volume clump size is below one allocation block");
    vol.vbm_bits = ((vol.nmalblks + 4095u) / 4096u) * 4096u;
    if (v->hfs_base + (uint64_t)ch_rd16(m + 14) * 512 + vol.vbm_bits / 8 > img->len)
        ch_die("volume bitmap runs past the end of the image");
    vol.vbm = img->p + v->hfs_base + (size_t)ch_rd16(m + 14) * 512;
    if (!(vol.atrb & ATRB_UMOUNTED))
        ch_die("volume was not cleanly unmounted (hfsutils would scavenge it; not supported)");
    if (vol.atrb & ATRB_SLOCKED)
        ch_die("volume is software-locked");
    vol.atrb = (uint16_t)(vol.atrb & ~ATRB_HLOCKED);

    tree_open(cat, ct);
    ch_buf_init(&xt);
    ch_hfs_read_fork_buf(v, img, v->xt_exts, v->xt_fl_sz, &xt);
    if (xt.len < NODE_SZ || ch_rd16(xt.p + 14) + 1u > ch_rd32(xt.p + 40))
        ch_die("extents B*-tree would have to grow (not supported)");
    ch_buf_free(&xt);
    if (cat->depth + 1u > cat->free)
        ch_die("catalog B*-tree would have to grow (not supported)");

    *volp = vol;
}

/* dirVal of folder_id changed by delta; dies if the folder or its thread record is not as expected. */
static void folder_count_child(hc_tree *cat, uint32_t folder_id, int delta)
{
    hc_node n;
    uint8_t *d;
    uint32_t thd_par;
    char thd_name[32];

    tree_find(cat, folder_id, "", &n); /* the folder's thread record */
    d = rec_data(&n, 15);
    if (d[0] != CDR_DIR_THREAD)
        ch_die("bad thread record");
    thd_par = ch_rd32(d + 10);
    {
        const uint8_t *nm = d + 14;
        unsigned len = (unsigned)(nm[0] > 0 && nm[0] < 32 ? nm[0] : 0);
        (void)rec_data(&n, 15 + len);
        memcpy(thd_name, nm + 1, len);
        thd_name[len] = 0;
    }
    tree_find(cat, thd_par, thd_name, &n);
    d = rec_data(&n, 18);
    if (d[0] != CDR_DIR)
        ch_die("can't find parent directory");
    ch_wr16(d + 4, (uint16_t)(ch_rd16(d + 4) + delta)); /* dirVal; dirMdDat is restored below */
    node_put(cat, &n);
}

/* humount: the MDB is rewritten in full. */
static void vol_unmount(hc_vol *volp, uint8_t *m)
{
    hc_vol vol = *volp;
    unsigned vn_len;
    size_t i;

    vol.atrb = (uint16_t)(vol.atrb | ATRB_UMOUNTED);
    ch_wr16(m + 10, vol.atrb);
    ch_wr16(m + 12, vol.nmfls);
    ch_wr16(m + 16, vol.allocptr);
    ch_wr32(m + 30, vol.nxtcnid);
    ch_wr16(m + 34, vol.freebks);
    vn_len = m[36];
    if (vn_len == 0 || vn_len >= 28)
        vn_len = 0;
    for (i = 0; i < vn_len; i++)
        if (m[37 + i] == 0)
            break;
    vn_len = (unsigned)i;
    m[36] = (uint8_t)vn_len;
    memset(m + 37 + vn_len, 0, 27 - vn_len);
    ch_wr32(m + 70, vol.wrcnt);
    ch_wr32(m + 84, vol.filcnt);
    memset(m + 162, 0, NODE_SZ - 162);

}

void ch_hcopy_add_file(ch_buf *img, ch_hfs *v, const ch_hcopy_file *f)
{
    hc_vol vol;
    hc_tree cat;
    ch_buf ct;
    hc_fork dfork, rfork;
    uint8_t record[38 + FILE_DATA_LEN], ls_mod[4], *d, *m;
    unsigned keylen;
    uint32_t cnid, folder_md;
    size_t offs[16], n_offs, last = 0, i, name_len = strlen(f->name);
    uint64_t mdb_off = v->hfs_base + 1024, alt_off;

    if (!ch_cfmapp_answers_quit(f->data, f->data_len, f->rsrc, f->rsrc_len)) {
        fprintf(stderr, "quit guard: \"%s\" takes high-level events and does not answer them\n", f->name);
        g_quit_failures++;
    }
    if (name_len == 0 || name_len > 31 || strchr(f->name, ':'))
        ch_die("%s: invalid HFS file name", f->label);
    if (mdb_off + NODE_SZ > img->len)
        ch_die("image too small for its MDB");
    m = img->p + mdb_off;
    if (ch_rd16(m) != 0x4244)
        ch_die("not an HFS volume");

    /* The frozen tool saves the folder dirMdDat and drLsMod before running hfsutils. */
    ch_buf_init(&ct);
    ch_hfs_read_fork_buf(v, img, v->ct_exts, v->ct_fl_sz, &ct);
    if (!folder_mddat_offsets(&ct, f->folder_id, offs, sizeof(offs) / sizeof(offs[0]), &last))
        ch_die("folder record of %s not found", f->label);
    folder_md = ch_rd32(ct.p + last + 14);
    memcpy(ls_mod, m + 6, 4);

    vol_mount(&vol, &cat, img, v, &ct, m);

    /* hfs_create: new CNID, catalog record, folder valence. The record goes in with its final
     * contents (the later rewrite changes only its data, in place). */
    vol_dirty(&vol); /* the first catalog node write marks the volume in use */
    cnid = vol.nxtcnid++;
    memset(&dfork, 0, sizeof(dfork));
    memset(&rfork, 0, sizeof(rfork));

    /* the forks are written before the record's final rewrite; allocation does not depend on the
     * catalog, so they are laid out first and the record built once */
    fork_write(&vol, &dfork, f->data, f->data_len);
    fork_trunc(&vol, &dfork);
    fork_write(&vol, &rfork, f->rsrc, f->rsrc_len);
    fork_trunc(&vol, &rfork);

    keylen = key_make(record, f->folder_id, f->name);
    d = record + keylen;
    memset(d, 0, FILE_DATA_LEN);
    d[0] = CDR_FILE;
    memcpy(d + 4, f->type, 4);
    memcpy(d + 8, f->creator, 4);
    ch_wr16(d + 12, f->finder_flags);
    ch_wr32(d + 20, cnid);
    ch_wr16(d + 24, dfork.ext[0]);
    ch_wr32(d + 26, dfork.lglen);
    ch_wr32(d + 30, dfork.pylen);
    ch_wr16(d + 34, rfork.ext[0]);
    ch_wr32(d + 36, rfork.lglen);
    ch_wr32(d + 40, rfork.pylen);
    ch_wr32(d + 44, f->cr_dat);
    ch_wr32(d + 48, f->md_dat);
    for (i = 0; i < 6; i++) {
        ch_wr16(d + 74 + 2 * i, dfork.ext[i]);
        ch_wr16(d + 86 + 2 * i, rfork.ext[i]);
    }
    tree_insert(&cat, record, keylen + FILE_DATA_LEN);

    vol.filcnt++;
    if (f->folder_id == ROOT_FOLDER_ID)
        vol.nmfls++;
    folder_count_child(&cat, f->folder_id, 1);
    tree_close(&cat);

    vol_unmount(&vol, m);

    /* the frozen restore: folder dirMdDat, then drLsMod (primary, and the alternate MDB if HFS) */
    n_offs = folder_mddat_offsets(&ct, f->folder_id, offs, sizeof(offs) / sizeof(offs[0]), NULL);
    for (i = 0; i < n_offs; i++)
        ch_wr32(ct.p + offs[i] + 14, folder_md);
    ch_hfs_write_fork(v, img, v->ct_exts, ct.p, ct.len);
    ch_buf_free(&ct);
    memcpy(m + 6, ls_mod, 4);
    alt_off = v->hfs_base + (uint64_t)v->hfs_part_secs * 512 - 1024;
    if (alt_off + 10 <= img->len && img->p[alt_off] == 'B' && img->p[alt_off + 1] == 'D')
        memcpy(img->p + alt_off + 6, ls_mod, 4);
    memcpy(v->mdb, m, sizeof(v->mdb));
}

static void delete_file(ch_buf *img, ch_hfs *v, ch_buf *ct, const ch_hfs_file *ent, int join_left)
{
    hc_vol vol;
    hc_tree cat;
    uint64_t mdb_off = v->hfs_base + 1024, alt_off;
    size_t rec = (size_t)ent->leaf_node * NODE_SZ + ent->data_off;
    size_t offs[16], n_offs, i;
    uint32_t held, folder_md;
    uint16_t ext[2][6];
    uint8_t *m, ls_mod[4], thread;
    const uint8_t *key;
    char name[32];
    int f, k;

    if (mdb_off + NODE_SZ > img->len || rec + FILE_DATA_LEN > ct->len || ct->p[rec] != CDR_FILE ||
        ch_rd32(ct->p + rec + 20) != ent->cnid)
        ch_die("%s: not a file record of this volume", ent->name);
    m = img->p + mdb_off;
    /* the name as the catalog holds it (Mac Roman), from the record's key */
    key = ct->p + (size_t)ent->leaf_node * NODE_SZ + ent->record_off;
    if (key[6] == 0 || key[6] > 31)
        ch_die("%s: unexpected catalog key", ent->name);
    memcpy(name, key + 7, key[6]);
    name[key[6]] = 0;
    thread = (uint8_t)(ct->p[rec + 2] & 0x02u);
    for (f = 0; f < 2; f++) {
        for (k = 0; k < 6; k++)
            ext[f][k] = ch_rd16(ct->p + rec + (f ? 86u : 74u) + 2u * (unsigned)k);
        held = (uint32_t)ext[f][1] + ext[f][3] + ext[f][5];
        if ((uint64_t)held * ch_rd32(m + 20) != ch_rd32(ct->p + rec + (f ? 40u : 30u)))
            ch_die("%s: a fork is not held by three extents; not removed", ent->name);
    }
    if (!folder_mddat_offsets(ct, ent->par_id, offs, sizeof(offs) / sizeof(offs[0]), &i))
        ch_die("%s: its folder record is not there", ent->name);
    folder_md = ch_rd32(ct->p + i + 14);
    memcpy(ls_mod, m + 6, 4);

    vol_mount(&vol, &cat, img, v, ct, m);
    cat.join_left = join_left;
    vol_dirty(&vol);
    for (f = 0; f < 2; f++)
        for (k = 0; k < 3; k++)
            if (ext[f][2 * k + 1] != 0)
                vol_free(&vol, ext[f][2 * k], ext[f][2 * k + 1]);
    tree_remove(&cat, ent->par_id, name);
    if (thread)
        tree_remove(&cat, ent->cnid, "");
    vol.filcnt--;
    if (ent->par_id == ROOT_FOLDER_ID)
        vol.nmfls--;
    folder_count_child(&cat, ent->par_id, -1);
    tree_close(&cat);
    vol_unmount(&vol, m);

    /* dates as before: the folder's, and drLsMod (as ch_hcopy_add_file) */
    n_offs = folder_mddat_offsets(ct, ent->par_id, offs, sizeof(offs) / sizeof(offs[0]), NULL);
    for (i = 0; i < n_offs; i++)
        ch_wr32(ct->p + offs[i] + 14, folder_md);
    ch_hfs_write_fork(v, img, v->ct_exts, ct->p, ct->len);
    memcpy(m + 6, ls_mod, 4);
    alt_off = v->hfs_base + (uint64_t)v->hfs_part_secs * 512 - 1024;
    if (alt_off + 10 <= img->len && img->p[alt_off] == 'B' && img->p[alt_off + 1] == 'D')
        memcpy(img->p + alt_off + 6, ls_mod, 4);
    memcpy(v->mdb, m, sizeof(v->mdb));
}

void ch_hcopy_delete_file(ch_buf *img, ch_hfs *v, ch_buf *ct, const ch_hfs_file *ent)
{
    delete_file(img, v, ct, ent, 0);
}

void ch_hcopy_delete_file_joining(ch_buf *img, ch_hfs *v, ch_buf *ct, const ch_hfs_file *ent)
{
    delete_file(img, v, ct, ent, 1);
}

void ch_hcopy_grow_data_fork(ch_buf *img, ch_hfs *v, ch_buf *ct, const ch_hfs_file *ent, const uint8_t *data,
                             size_t len)
{
    hc_vol vol;
    hc_tree cat;
    hc_fork fk;
    uint64_t mdb_off = v->hfs_base + 1024;
    size_t rec = (size_t)ent->leaf_node * NODE_SZ + ent->data_off;
    uint32_t held = 0, need;
    uint8_t *m, *d;
    int i;

    if (mdb_off + NODE_SZ > img->len || rec + FILE_DATA_LEN > ct->len || ct->p[rec] != CDR_FILE)
        ch_die("%s: not a file record of this volume", ent->name);
    m = img->p + mdb_off;
    vol_mount(&vol, &cat, img, v, ct, m);
    tree_close(&cat); /* the tree itself does not change: one record's data is rewritten in place */
    for (i = 0; i < 3; i++)
        held += ent->d_exts[2 * i + 1];
    if ((uint64_t)held * vol.alblksiz != ent->d_py_len)
        ch_die("%s: its data fork is not held by three extents; not grown", ent->name);
    need = (uint32_t)((len + vol.alblksiz - 1u) / vol.alblksiz);
    if (need > vol.freebks)
        ch_die("%s: the volume has no room for the larger file", ent->name);

    memset(&fk, 0, sizeof fk);
    fork_write(&vol, &fk, data, len); /* new blocks first: the old ones are free only afterwards */
    fork_trunc(&vol, &fk);
    for (i = 0; i < 3; i++)
        if (ent->d_exts[2 * i + 1] != 0)
            vol_free(&vol, ent->d_exts[2 * i], ent->d_exts[2 * i + 1]);

    d = ct->p + rec;
    ch_wr16(d + 24, fk.ext[0]);
    ch_wr32(d + 26, fk.lglen);
    ch_wr32(d + 30, fk.pylen);
    for (i = 0; i < 6; i++)
        ch_wr16(d + 74 + 2 * i, fk.ext[i]);
    vol_unmount(&vol, m);
    ch_hfs_write_fork(v, img, v->ct_exts, ct->p, ct->len);
    memcpy(v->mdb, m, sizeof(v->mdb));
}

uint32_t ch_hcopy_add_folder(ch_buf *img, ch_hfs *v, uint32_t parent_id, const char *name, uint32_t cr_dat,
                             uint32_t md_dat)
{
    hc_vol vol;
    hc_tree cat;
    ch_buf ct;
    uint8_t record[38 + DIR_DATA_LEN], ls_mod[4], *d, *m;
    unsigned keylen;
    uint32_t cnid, parent_md;
    size_t offs[16], n_offs, last = 0, i, name_len = strlen(name);
    uint64_t mdb_off = v->hfs_base + 1024, alt_off;

    if (name_len == 0 || name_len > 31 || strchr(name, ':'))
        ch_die("%s: invalid HFS folder name", name);
    if (mdb_off + NODE_SZ > img->len)
        ch_die("image too small for its MDB");
    m = img->p + mdb_off;
    if (ch_rd16(m) != 0x4244)
        ch_die("not an HFS volume");
    ch_buf_init(&ct);
    ch_hfs_read_fork_buf(v, img, v->ct_exts, v->ct_fl_sz, &ct);
    if (!folder_mddat_offsets(&ct, parent_id, offs, sizeof(offs) / sizeof(offs[0]), &last))
        ch_die("folder record of the parent of %s not found", name);
    parent_md = ch_rd32(ct.p + last + 14);
    memcpy(ls_mod, m + 6, 4);

    vol_mount(&vol, &cat, img, v, &ct, m);
    if (cat.depth + 2u > cat.free) /* two records, each may split a path of nodes */
        ch_die("catalog B*-tree would have to grow (not supported)");
    vol_dirty(&vol);
    cnid = vol.nxtcnid++;

    keylen = key_make(record, parent_id, name);
    d = record + keylen;
    memset(d, 0, DIR_DATA_LEN);
    d[0] = CDR_DIR;
    ch_wr32(d + 6, cnid);
    ch_wr32(d + 10, cr_dat);
    ch_wr32(d + 14, md_dat);
    tree_insert(&cat, record, keylen + DIR_DATA_LEN);

    keylen = key_make(record, cnid, "");
    d = record + keylen;
    memset(d, 0, THREAD_DATA_LEN);
    d[0] = CDR_DIR_THREAD;
    ch_wr32(d + 10, parent_id);
    d[14] = (uint8_t)name_len;
    memcpy(d + 15, name, name_len);
    tree_insert(&cat, record, keylen + THREAD_DATA_LEN);

    ch_wr32(m + 88, ch_rd32(m + 88) + 1); /* drDirCnt */
    if (parent_id == ROOT_FOLDER_ID)
        ch_wr16(m + 82, (uint16_t)(ch_rd16(m + 82) + 1)); /* drNmRtDirs */
    folder_count_child(&cat, parent_id, 1);
    tree_close(&cat);
    vol_unmount(&vol, m);

    n_offs = folder_mddat_offsets(&ct, parent_id, offs, sizeof(offs) / sizeof(offs[0]), NULL);
    for (i = 0; i < n_offs; i++)
        ch_wr32(ct.p + offs[i] + 14, parent_md);
    ch_hfs_write_fork(v, img, v->ct_exts, ct.p, ct.len);
    ch_buf_free(&ct);
    memcpy(m + 6, ls_mod, 4);
    alt_off = v->hfs_base + (uint64_t)v->hfs_part_secs * 512 - 1024;
    if (alt_off + 10 <= img->len && img->p[alt_off] == 'B' && img->p[alt_off + 1] == 'D')
        memcpy(img->p + alt_off + 6, ls_mod, 4);
    memcpy(v->mdb, m, sizeof(v->mdb));
    return cnid;
}
