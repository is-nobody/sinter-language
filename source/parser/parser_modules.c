// source/parser/parser_modules.c
// Implementation of Parser modules for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license

#include "parser_internal.h"

// resolves a path to its canonical absolute form so two spellings of the same file
void canonicalize_module_path(const char* in, char* out, size_t out_size) {
    if (!out || out_size == 0) return;
#ifdef _WIN32
    if (_fullpath(out, in, out_size) != NULL) return;
#else
    if (realpath(in, out) != NULL) return;
#endif
    out[out_size - 1] = '\0';
    size_t in_len = strlen(in);
    if (in_len >= out_size) in_len = out_size - 1;
    memcpy(out, in, in_len);
    out[in_len] = '\0';
}

// frees a module cache and every entry inside it
void module_cache_destroy(ModuleCache* cache) {
    if (!cache) return;
    CachedModule* m = cache->head;
    while (m) {
        CachedModule* next_m = m->next;
        CachedModuleSymbol* s = m->symbols;
        while (s) {
            CachedModuleSymbol* next_s = s->next;
            free(s->name);
            free(s);
            s = next_s;
        }
        free(m->canonical_path);
        free(m);
        m = next_m;
    }
    free(cache);
}

// finds a module entry by canonical path, or NULL
CachedModule* module_cache_find(ModuleCache* cache, const char* canonical) {
    if (!cache || !canonical) return NULL;
    for (CachedModule* m = cache->head; m; m = m->next) {
        if (strcmp(m->canonical_path, canonical) == 0) return m;
    }
    return NULL;
}

// inserts a fresh in-progress entry, returns it (or NULL on OOM)
CachedModule* module_cache_insert(ModuleCache* cache, const char* canonical) {
    if (!cache) return NULL;
    CachedModule* m = (CachedModule*)calloc(1, sizeof(CachedModule));
    if (!m) return NULL;
    m->canonical_path = strdup(canonical);
    if (!m->canonical_path) { free(m); return NULL; }
    m->state = 0;                                  // in progress
    m->symbols = NULL;
    m->next = cache->head;
    cache->head = m;
    return m;
}

// sets the source directory for module resolution
void parser_set_source_dir(Parser* parser, const char* filename) {
    parser->source_dir = (char*)malloc(PATH_MAX); // allocate path buffer
    if (!parser->source_dir) return;              // allocation failed
    
    if (!filename || filename[0] == '\0' ||
        strcmp(filename, "stdin") == 0 || strcmp(filename, "<interpolation>") == 0) {
        strcpy(parser->source_dir, ".");           // default to current directory
        return;
    }
    
    parser->source_dir[PATH_MAX - 1] = '\0';       // ensure null termination
    size_t fn_len = strlen(filename);
    if (fn_len >= PATH_MAX) fn_len = PATH_MAX - 1;
    memcpy(parser->source_dir, filename, fn_len);
    parser->source_dir[fn_len] = '\0';

    char* last_sep = strrchr(parser->source_dir, '/');  // unix path separator
    char* last_sep_win = strrchr(parser->source_dir, '\\');  // windows path separator
    
    if (last_sep_win && (!last_sep || last_sep_win > last_sep)) {
        last_sep = last_sep_win;                   // prefer windows separator
    }
    
    if (last_sep) {
        *last_sep = '\0';                          // trim to directory
    } else {
        strcpy(parser->source_dir, ".");           // no separator, use current
    }
}
