// source/parser/parser_symbols.c
// Implementation of Parser symbols for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license

#include "parser_internal.h"

// djb2 hash function for fast string lookup in symbol hash table
static unsigned int hash_string_parser(const char* str) {
    unsigned int hash = 5381;                      // djb2 initial seed
    int c;
    while ((c = *str++)) {
        hash = ((hash << 5) + hash) + c;           // hash * 33 + char
    }
    return hash;                                   // return computed hash
}

// initializes the string arena for symbol name allocation
void arena_init(StringArena* arena) {
    arena->first = NULL;                           // no blocks yet
    arena->current = NULL;                         // no current block
}

// creates a new arena block with the given capacity
static StringArenaBlock* arena_new_block(size_t capacity) {
    StringArenaBlock* block = (StringArenaBlock*)malloc(sizeof(StringArenaBlock));  // allocate block struct
    block->data = (char*)malloc(capacity);         // allocate block buffer
    block->used = 0;                               // nothing used yet
    block->capacity = capacity;                    // store capacity
    block->next = NULL;                            // no next block yet
    return block;                                  // return new block
}

// duplicates a string into the arena, allocating new blocks as needed
static char* arena_strdup(StringArena* arena, const char* str) {
    size_t len = strlen(str) + 1;                  // include null terminator
    
    if (!arena->first) {                           // no blocks allocated yet
        arena->first = arena_new_block(64 * 1024); // create first 64KB block
        arena->current = arena->first;             // use it as current
    }
    
    if (arena->current->used + len > arena->current->capacity) {  // not enough space in current block
        size_t new_capacity = 64 * 1024;           // default new block size
        if (len > new_capacity) {                  // string larger than default block
            new_capacity = len;                    // ensure block is big enough
        }
        arena->current->next = arena_new_block(new_capacity);  // link new block
        arena->current = arena->current->next;     // use new block as current
    }
    
    char* result = arena->current->data + arena->current->used;  // allocate from current block
    memcpy(result, str, len);                      // copy string into block
    arena->current->used += len;                   // advance used pointer
    return result;                                 // return allocated string (stable pointer)
}

// frees all arena blocks and resets the arena
void arena_destroy(StringArena* arena) {
    StringArenaBlock* block = arena->first;        // start with first block
    while (block) {                                // iterate all blocks
        StringArenaBlock* next = block->next;      // save next block before freeing
        free(block->data);                         // free block buffer
        free(block);                               // free block struct
        block = next;                              // move to next block
    }
    arena->first = NULL;                           // clear first pointer
    arena->current = NULL;                         // clear current pointer
}

// allocates a hash entry from the pool, creating new pool if needed
static SymbolHashEntry* pool_alloc(Parser* parser) {
    HashEntryPool* pool = parser->symbols.entry_pool;  // get current pool
    if (!pool || pool->count >= 1024) {            // no pool or full
        HashEntryPool* new_pool = (HashEntryPool*)malloc(sizeof(HashEntryPool));  // create new pool
        new_pool->count = 0;                       // reset count
        new_pool->next = pool;                     // link to previous pool
        parser->symbols.entry_pool = new_pool;     // set as current pool
        pool = new_pool;                           // use new pool
    }
    return &pool->entries[pool->count++];          // return next free entry
}

// frees all hash entry pools
void pool_destroy(HashEntryPool* pool) {
    while (pool) {                                 // iterate all pools
        HashEntryPool* next = pool->next;          // save next pool
        free(pool);                                // free current pool
        pool = next;                               // move to next
    }
}

// sets or clears a symbol's constant value
void parser_symbol_set_const(Parser* parser, int idx, bool known, double value) {
    if (idx < 0) return;                           // invalid index
    parser->symbols.const_known[idx] = known;      // mark known state
    parser->symbols.const_values[idx] = value;     // store value
}

void parser_symbol_clear_const(Parser* parser, int idx) {
    parser_symbol_set_const(parser, idx, false, 0.0);  // clear constant
}

// marks or clears the async flag on a declared function symbol
void parser_symbol_set_async(Parser* parser, int idx, bool is_async) {
    if (idx < 0) return;                           // invalid index
    parser->symbols.is_async[idx] = is_async;      // store async flag
}

// grows the symbol table when capacity is reached
static void symbols_grow(Parser* parser) {
    if (parser->symbols.count < parser->symbols.capacity) return;  // enough space
    parser->symbols.capacity = parser->symbols.capacity == 0 ? 16 : parser->symbols.capacity * 2;  // double or init
    ParserSymbolTable* s = &parser->symbols;
    s->names = (char**)realloc(s->names, sizeof(char*) * s->capacity);  // grow name array
    s->scope_levels = (int*)realloc(s->scope_levels, sizeof(int) * s->capacity);  // grow scope array
    s->kinds = (ParserSymbolKind*)realloc(s->kinds, sizeof(ParserSymbolKind) * s->capacity);  // grow kind array
    s->types = (ValueType*)realloc(s->types, sizeof(ValueType) * s->capacity);  // grow type array
    s->param_counts = (int*)realloc(s->param_counts, sizeof(int) * s->capacity);  // grow param count
    s->const_known = (bool*)realloc(s->const_known, sizeof(bool) * s->capacity);  // grow const flags
    s->const_values = (double*)realloc(s->const_values, sizeof(double) * s->capacity);  // grow const values
    s->is_constant = (bool*)realloc(s->is_constant, sizeof(bool) * s->capacity);  // grow is_constant flags
    s->is_async = (bool*)realloc(s->is_async, sizeof(bool) * s->capacity);        // grow is_async flags
    s->decl_lines = (int*)realloc(s->decl_lines, sizeof(int) * s->capacity);      // grow decl_lines array
}

// finds a symbol index in a specific scope using hash table for O(1) lookup
int symbol_index_in_scope(Parser* parser, const char* name, int scope) {
    unsigned int h = hash_string_parser(name) & (parser->symbols.hash_size - 1);  // compute bucket
    
    for (SymbolHashEntry* entry = parser->symbols.hash_table[h]; entry; entry = entry->next) {
        if (entry->symbol_index >= 0 &&            // skip entries marked as invalid
            entry->scope_level == scope && 
            strcmp(entry->name, name) == 0) {      // matching scope and name
            return entry->symbol_index;            // return symbol index
        }
    }
    
    return -1;                                     // not found in this scope
}

// finds a symbol by name searching from innermost to outermost scope
int symbol_index_recursive(Parser* parser, const char* name) {
    for (int scope = parser->symbols.current_scope; scope >= 0; scope--) {
        int idx = symbol_index_in_scope(parser, name, scope);  // search this scope
        if (idx >= 0) return idx;                  // found in current or outer scope
    }
    return -1;                                     // not found in any scope
}

// exits the current lexical scope, removing all symbols declared there
void parser_exit_scope(Parser* parser) {
    int scope = parser->symbols.current_scope;     // capture scope being exited
    
    // remove hash entries for this scope
    for (int bucket = 0; bucket < parser->symbols.hash_size; bucket++) {
        SymbolHashEntry* prev = NULL;              // previous entry in chain
        SymbolHashEntry* entry = parser->symbols.hash_table[bucket];  // current entry
        
        while (entry) {
            SymbolHashEntry* next = entry->next;   // save next before unlinking
            if (entry->scope_level == scope) {     // entry belongs to exited scope
                if (prev) {
                    prev->next = next;             // unlink from middle of chain
                } else {
                    parser->symbols.hash_table[bucket] = next;  // unlink from head of chain
                }
            } else {
                prev = entry;                      // keep entry, move prev forward
            }
            entry = next;                          // move to next entry
        }
    }
    
    // compact symbols array by removing symbols from this scope
    int write = 0;                                 // write index for compaction
    for (int read = 0; read < parser->symbols.count; read++) {
        if (parser->symbols.scope_levels[read] != scope) {  // keep symbol from other scope
            if (write != read) {                   // need to shift
                parser->symbols.names[write] = parser->symbols.names[read];
                parser->symbols.scope_levels[write] = parser->symbols.scope_levels[read];
                parser->symbols.kinds[write] = parser->symbols.kinds[read];
                parser->symbols.types[write] = parser->symbols.types[read];
                parser->symbols.param_counts[write] = parser->symbols.param_counts[read];
                parser->symbols.const_known[write] = parser->symbols.const_known[read];
                parser->symbols.const_values[write] = parser->symbols.const_values[read];
                parser->symbols.is_constant[write] = parser->symbols.is_constant[read];
                parser->symbols.is_async[write] = parser->symbols.is_async[read];
                parser->symbols.decl_lines[write] = parser->symbols.decl_lines[read];
            }
            write++;                               // advance write index
        }
    }
    parser->symbols.count = write;                 // update symbol count
    
    // mark hash entries pointing to removed symbols as invalid
    for (int bucket = 0; bucket < parser->symbols.hash_size; bucket++) {
        for (SymbolHashEntry* entry = parser->symbols.hash_table[bucket]; entry; entry = entry->next) {
            if (entry->symbol_index >= write) {    // index was compacted away
                entry->symbol_index = -1;          // mark as invalid
            }
        }
    }
    
    parser->symbols.current_scope--;               // decrement scope depth
}

// declares a new symbol in the current scope
bool parser_declare_symbol(Parser* parser, const char* name, ParserSymbolKind kind,
                           ValueType type, int param_count, int line, int column) {
    (void)column;                                  // unused
    
    int existing = symbol_index_in_scope(parser, name, parser->symbols.current_scope);
    if (existing >= 0) {
        return false;                              // already declared in this scope
    }
    
    symbols_grow(parser);                          // ensure capacity
    int i = parser->symbols.count++;               // allocate new slot
    parser->symbols.names[i] = arena_strdup(&parser->symbols.name_arena, name);  // copy name from arena
    parser->symbols.scope_levels[i] = parser->symbols.current_scope;  // current scope
    parser->symbols.kinds[i] = kind;               // store symbol kind
    parser->symbols.types[i] = type;               // store type
    parser->symbols.param_counts[i] = param_count; // store param count for functions
    parser->symbols.const_known[i] = false;        // not a known constant yet
    parser->symbols.const_values[i] = 0.0;         // default value
    parser->symbols.is_constant[i] = (kind == PARSER_SYM_CONSTANT);  // mark constants
    parser->symbols.is_async[i] = false;           // not async until marked
    parser->symbols.decl_lines[i] = line;          // remember declaration line for duplicate check
    unsigned int h = hash_string_parser(name) & (parser->symbols.hash_size - 1);  // compute bucket
    SymbolHashEntry* entry = pool_alloc(parser);   // allocate from pool
    entry->name = parser->symbols.names[i];
    entry->symbol_index = i;
    entry->scope_level = parser->symbols.current_scope;
    entry->next = parser->symbols.hash_table[h];   // prepend to bucket chain
    parser->symbols.hash_table[h] = entry;
    
    return true;                                   // success
}

// checks if a symbol is declared in any accessible scope
bool parser_is_declared(Parser* parser, const char* name) {
    return symbol_index_recursive(parser, name) >= 0;  // search all scopes
}
