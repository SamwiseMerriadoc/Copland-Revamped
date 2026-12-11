/*
 * json.h — libcoplandhost: a small strict JSON (RFC 8259) reader for the project's manifests
 * (the JSON files in config/pef). Objects keep their key order. Not meant for untrusted or huge input.
 */
#ifndef COPLANDHOST_JSON_H
#define COPLANDHOST_JSON_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { CJ_NULL, CJ_FALSE, CJ_TRUE, CJ_NUMBER, CJ_STRING, CJ_ARRAY, CJ_OBJECT } cj_type;

typedef struct cj_value {
    cj_type type;
    double number;       /* CJ_NUMBER */
    int is_integer;      /* CJ_NUMBER written without fraction or exponent */
    char *string;        /* CJ_STRING (UTF-8, NUL-terminated) */
    size_t count;        /* CJ_ARRAY / CJ_OBJECT */
    char **keys;         /* CJ_OBJECT: count keys */
    struct cj_value *items;
} cj_value;

/* Parse text (len bytes). On error returns NULL and writes a message to err. */
cj_value *cj_parse(const char *text, size_t len, char *err, size_t errlen);
void cj_free(cj_value *v);

/* Object member by key (the last one if a key repeats, as Python's json does), or NULL. */
const cj_value *cj_get(const cj_value *obj, const char *key);
/* String value or NULL (also NULL for JSON null). */
const char *cj_str(const cj_value *v);

#ifdef __cplusplus
}
#endif
#endif
