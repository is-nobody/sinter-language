// source/parser/parser_builtins.c
// Implementation of Parser builtins for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license

#include "parser_internal.h"

// forward declarations

static const BuiltinSig BUILTINS[] = {
    {"os.output",            1, 1, TYPE_ANY}, {"os.input",            1, 1, TYPE_ANY},
    {"os.wait",           1, 1, TYPE_NUMBER}, {"os.exit",          1, 1, TYPE_NUMBER},
    {"os.current_folder",    0, 0, TYPE_ANY}, {"os.change_folder", 1, 1, TYPE_STRING},
    {"os.terminate",      1, 1, TYPE_NUMBER}, {"os.execute",       1, 1, TYPE_STRING},
    {"os.read",           1, 1, TYPE_STRING}, {"os.write",         2, 2, TYPE_STRING},
    {"os.append",         2, 2, TYPE_STRING}, {"os.exists",        1, 1, TYPE_STRING},
    {"os.is_file",        1, 1, TYPE_STRING}, {"os.is_folder",     1, 1, TYPE_STRING},
    {"os.size",           1, 1, TYPE_STRING}, {"os.create_file",   1, 1, TYPE_STRING},
    {"os.create_folder",  1, 1, TYPE_STRING}, {"os.delete",        1, 1, TYPE_STRING},
    {"os.rename",         2, 2, TYPE_STRING}, {"os.move",          2, 2, TYPE_STRING},
    {"os.copy",           2, 2, TYPE_STRING}, {"os.list_folder",   0, 1, TYPE_STRING},
    {"os.parent_folder",  1, 1, TYPE_STRING}, {"os.access",        2, 2, TYPE_STRING},
    {"os.args",              0, 0, TYPE_ANY}, {"os.print",            1, 1, TYPE_ANY},
    {"os.input_hidden",      1, 1, TYPE_ANY},

    {"sys.platform",   0, 0, TYPE_ANY}, {"sys.architecture",    0, 0, TYPE_ANY},
    {"sys.host",       0, 0, TYPE_ANY}, {"sys.user",            0, 0, TYPE_ANY},
    {"sys.home",       0, 0, TYPE_ANY}, {"sys.sinter_version",    0, 0, TYPE_ANY},
    {"sys.executable", 0, 0, TYPE_ANY}, {"sys.disk",         0, 0, TYPE_STRING},
    {"sys.temp",       0, 0, TYPE_ANY}, {"sys.is_terminal",     1, 1, TYPE_ANY},
    {"sys.process_id", 0, 0, TYPE_ANY}, {"sys.environment",     0, 0, TYPE_ANY},

    
    {"math.abs",             1, 1, TYPE_NUMBER}, { "math.round_down", 1, 1, TYPE_NUMBER},
    {"math.round_up",        1, 1, TYPE_NUMBER}, {"math.round",       1, 2, TYPE_NUMBER},
    {"math.sqrt",            1, 1, TYPE_NUMBER}, {"math.exponent",    1, 1, TYPE_NUMBER},
    {"math.log",             1, 2, TYPE_NUMBER}, {"math.sin",         1, 1, TYPE_NUMBER},
    {"math.cos",             1, 1, TYPE_NUMBER}, {"math.tan",         1, 1, TYPE_NUMBER},
    {"math.asin",            1, 1, TYPE_NUMBER}, {"math.acos",        1, 1, TYPE_NUMBER},
    {"math.atan",            1, 1, TYPE_NUMBER}, {"math.pi",             0, 0, TYPE_ANY},
    {"math.e",                  0, 0, TYPE_ANY}, {"math.inf",            0, 0, TYPE_ANY},
    {"math.is_nan",          1, 1, TYPE_NUMBER}, {"math.is_inf",      1, 1, TYPE_NUMBER},
    {"math.drop_decimal",    1, 1, TYPE_NUMBER}, {"math.power",       2, 2, TYPE_NUMBER},
    {"math.atan2",           2, 2, TYPE_NUMBER}, {"math.radians",     1, 1, TYPE_NUMBER},
    {"math.degrees",         1, 1, TYPE_NUMBER}, {"math.gcd",         2, 2, TYPE_NUMBER},
    {"math.hypotenuse",      2, 2, TYPE_NUMBER}, {"math.factorial",   1, 1, TYPE_NUMBER},
    {"math.max_number",         0, 0, TYPE_ANY},

    {"string.length",  1, 1, TYPE_STRING}, {"string.lower",  1, 1, TYPE_STRING},
    {"string.upper",   1, 1, TYPE_STRING}, {"string.slice",  3, 3, TYPE_STRING},
    {"string.split",   2, 2, TYPE_STRING}, {"string.join",    2, 2, TYPE_TABLE},
    {"string.trim",    1, 1, TYPE_STRING}, {"string.find",   2, 2, TYPE_STRING},
    {"string.replace", 3, 3, TYPE_STRING}, {"string.repeat", 2, 2, TYPE_STRING},

    {"table.remove", 2, 2, TYPE_TABLE}, {"table.has",   2, 2, TYPE_TABLE},
    {"table.size",   1, 1, TYPE_TABLE}, {"table.keys",  1, 1, TYPE_TABLE},
    {"table.values", 1, 1, TYPE_TABLE}, {"table.clear", 1, 1, TYPE_TABLE},
    {"table.copy",   1, 1, TYPE_TABLE}, {"table.merge", 2, 2, TYPE_TABLE},

    {"random.float",          0, 0, TYPE_ANY}, {"random.integer",     2, 2, TYPE_NUMBER},
    {"random.choice",       1, 1, TYPE_TABLE}, {"random.shuffle",      1, 1, TYPE_TABLE},
    {"random.sample",       2, 2, TYPE_TABLE}, {"random.normal",      2, 2, TYPE_NUMBER},
    {"random.seed",        0, 1, TYPE_NUMBER}, {"random.triangular",  0, 3, TYPE_NUMBER},
    {"random.expovariate", 1, 1, TYPE_NUMBER}, {"random.betavariate", 2, 2, TYPE_NUMBER},

    {"json.decode", 1, 1, TYPE_STRING}, {"json.encode", 1, 1, TYPE_ANY},
    
    {"xml.decode", 1, 1, TYPE_STRING}, {"xml.encode",  1, 1, TYPE_TABLE},
    
    {"csv.decode", 1, 1, TYPE_STRING}, {"csv.encode",  1, 1, TYPE_TABLE},
    
    {"base.encode_64",     1, 1, TYPE_STRING}, {"base.decode_64",     1, 1, TYPE_STRING},
    {"base.encode_64url",  1, 1, TYPE_STRING}, {"base.decode_64url",  1, 1, TYPE_STRING},
    {"base.encode_16",     1, 1, TYPE_STRING}, {"base.decode_16",     1, 1, TYPE_STRING},
    {"base.encode_32",     1, 1, TYPE_STRING}, {"base.decode_32",     1, 1, TYPE_STRING},
    {"base.encode_32hex",  1, 1, TYPE_STRING}, {"base.decode_32hex",  1, 1, TYPE_STRING},
    {"base.encode_62",     1, 1, TYPE_STRING}, {"base.decode_62",     1, 1, TYPE_STRING},
    {"base.encode_85",     1, 1, TYPE_STRING}, {"base.decode_85",     1, 1, TYPE_STRING},

    {"regex.find_all", 2, 3, TYPE_STRING}, {"regex.replace", 3, 4, TYPE_STRING},
    {"regex.split",    2, 3, TYPE_STRING}, {"regex.search",  2, 3, TYPE_STRING},

    {"crypto.md5",            1, 1, TYPE_STRING}, {"crypto.sha1",            1, 1, TYPE_STRING},
    {"crypto.sha256",         1, 1, TYPE_STRING}, {"crypto.sha384",          1, 1, TYPE_STRING},
    {"crypto.sha512",         1, 1, TYPE_STRING},
    {"crypto.hmac_md5",       2, 2, TYPE_STRING}, {"crypto.hmac_sha1",       2, 2, TYPE_STRING},
    {"crypto.hmac_sha256",    2, 2, TYPE_STRING}, {"crypto.hmac_sha384",     2, 2, TYPE_STRING},
    {"crypto.hmac_sha512",    2, 2, TYPE_STRING},
    {"crypto.pbkdf2_md5",     4, 4, TYPE_STRING}, {"crypto.pbkdf2_sha1",     4, 4, TYPE_STRING},
    {"crypto.pbkdf2_sha256",  4, 4, TYPE_STRING}, {"crypto.pbkdf2_sha384",   4, 4, TYPE_STRING},
    {"crypto.pbkdf2_sha512",  4, 4, TYPE_STRING},
    {"crypto.aes128_encrypt", 2, 3, TYPE_STRING}, {"crypto.aes128_decrypt",  2, 3, TYPE_STRING},
    {"crypto.aes192_encrypt", 2, 3, TYPE_STRING}, {"crypto.aes192_decrypt",  2, 3, TYPE_STRING},
    {"crypto.aes256_encrypt", 2, 3, TYPE_STRING}, {"crypto.aes256_decrypt",  2, 3, TYPE_STRING},
    {"crypto.random_hex",     1, 1, TYPE_NUMBER}, {"crypto.compare_strings", 2, 2, TYPE_STRING},
    {"crypto.random_integer", 1, 1, TYPE_NUMBER}, {"crypto.random_float",       0, 0, TYPE_ANY},

    {"zip.pack", 1, 1, TYPE_STRING}, {"zip.unpack", 1, 1, TYPE_STRING},

    {"datetime.now",              0, 0, TYPE_ANY}, {"datetime.local",          0, 0, TYPE_ANY},
    {"datetime.timestamp",        0, 0, TYPE_ANY}, {"datetime.from_timestamp", 1, 1, TYPE_NUMBER},
    {"datetime.to_timestamp",   1, 1, TYPE_TABLE}, {"datetime.parse",          1, 1, TYPE_STRING},
    {"datetime.format",         2, 2, TYPE_TABLE}, {"datetime.add",            3, 3, TYPE_TABLE},
    {"datetime.diff",           3, 3, TYPE_TABLE},

    {"network.http_get",         1, 2, TYPE_ANY}, {"network.http_post",       2, 3, TYPE_ANY},
    {"network.http",             2, 3, TYPE_ANY}, {"network.download",        2, 2, TYPE_ANY},
    {"network.upload",           2, 3, TYPE_ANY}, {"network.resolve",          1, 1, TYPE_STRING},
    {"network.ping",             1, 2, TYPE_ANY}, {"network.local_ip",         0, 0, TYPE_ANY},
    {"network.url_encode",       1, 1, TYPE_STRING}, {"network.url_decode",     1, 1, TYPE_STRING},

// lifecycle / window management
    {"ui.init",             0, 1, TYPE_ANY},      {"ui.shutdown",         0, 0, TYPE_ANY},
    {"ui.set_title",        1, 1, TYPE_STRING},   {"ui.window_size",      0, 0, TYPE_ANY},
    {"ui.fullscreen",       0, 1, TYPE_ANY},
    {"ui.set_zoom",         1, 1, TYPE_ANY},
    // render loop / event pump
    {"ui.render",           1, 1, TYPE_ANY},      {"ui.next_event",       0, 0, TYPE_ANY},
    {"ui.run",              1, 1, TYPE_FUNCTION},
    // native pickers
    {"ui.open_file",        0, 1, TYPE_ANY},      {"ui.open_folder",      0, 1, TYPE_ANY},
    {"ui.save_as",          1, 2, TYPE_ANY},
    // overlays / menus / chrome
    {"ui.dialog",           1, 1, TYPE_ANY},      {"ui.notification",     1, 1, TYPE_ANY},
    {"ui.menubar",          0, 1, TYPE_ANY},      {"ui.context_menu",     0, 3, TYPE_ANY},
    {"ui.statusbar",        0, 1, TYPE_ANY},
    // layout containers
    {"ui.vbox",             1, 2, TYPE_ANY},      {"ui.hbox",             1, 2, TYPE_ANY},
    {"ui.panel",            1, 2, TYPE_ANY},      {"ui.vscroll",          1, 2, TYPE_ANY},
    {"ui.hscroll",          1, 2, TYPE_ANY},      {"ui.spacer",           0, 2, TYPE_ANY},
    // static display widgets
    {"ui.text",             1, 2, TYPE_ANY},      {"ui.heading",          1, 2, TYPE_ANY},
    {"ui.separator",        0, 1, TYPE_ANY},
    // input / form controls
    {"ui.button",           1, 2, TYPE_ANY},      {"ui.checkbox",         2, 3, TYPE_ANY},
    {"ui.input",            1, 2, TYPE_ANY},      {"ui.number_input",     1, 2, TYPE_ANY},
    {"ui.text_area",        1, 2, TYPE_ANY},      {"ui.dropdown",         2, 3, TYPE_ANY},
    // data views
    {"ui.table",            2, 3, TYPE_ANY},      {"ui.tree",             1, 2, TYPE_ANY},
    {"ui.tabs",             1, 2, TYPE_ANY},
    // icons
    {"ui.icon",             1, 2, TYPE_STRING},   {"ui.icon_names",       0, 0, TYPE_ANY},
    // constants
    {"ui.key",              0, 0, TYPE_ANY},

    {"number", 1, 1, TYPE_ANY}, {"string", 1, 1, TYPE_ANY}, {"type", 1, 1, TYPE_ANY}
};

// djb2 hash function for fast string lookup in builtin hash table
static unsigned int hash_string(const char* str) {
    unsigned int hash = 5381;                      // djb2 initial seed
    int c;
    while ((c = *str++)) {
        hash = ((hash << 5) + hash) + c;           // hash * 33 + char
    }
    return hash;                                   // return computed hash
}

// static hash table initialized once for O(1) lookup
static BuiltinHashEntry* builtin_hash_table[BUILTIN_HASH_SIZE] = {NULL};

// fills the builtin hash table; exactly one thread runs this, via the platform once-primitive below
static void builtin_hash_build(void) {
    for (size_t i = 0; i < sizeof(BUILTINS) / sizeof(BUILTINS[0]); i++) {
        unsigned int h = hash_string(BUILTINS[i].name) & BUILTIN_HASH_MASK;  // compute bucket

        BuiltinHashEntry* entry = (BuiltinHashEntry*)malloc(sizeof(BuiltinHashEntry));
        entry->name = BUILTINS[i].name;
        entry->sig = &BUILTINS[i];
        entry->next = builtin_hash_table[h];        // prepend to bucket chain
        builtin_hash_table[h] = entry;
    }
}

#ifdef _WIN32
static INIT_ONCE g_builtin_hash_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK builtin_hash_once_cb(PINIT_ONCE o, PVOID p, PVOID* c) {
    (void)o; (void)p; (void)c;
    builtin_hash_build();
    return TRUE;
}
static void ensure_builtin_hash(void) {
    InitOnceExecuteOnce(&g_builtin_hash_once, builtin_hash_once_cb, NULL, NULL);
}
#else
static pthread_once_t g_builtin_hash_once = PTHREAD_ONCE_INIT;
static void builtin_hash_once_cb(void) {
    builtin_hash_build();
}
static void ensure_builtin_hash(void) {
    pthread_once(&g_builtin_hash_once, builtin_hash_once_cb);
}
#endif

// looks up a built-in function signature by name using hash table
const BuiltinSig* lookup_builtin(const char* name) {
    ensure_builtin_hash();                         // one-time thread-safe init

    unsigned int h = hash_string(name) & BUILTIN_HASH_MASK;  // compute bucket

    for (BuiltinHashEntry* entry = builtin_hash_table[h]; entry; entry = entry->next) {
        if (strcmp(entry->name, name) == 0) {        // found matching name
            return entry->sig;
        }
    }

    return NULL;                                     // not a builtin
}

// checks if a name is a known built-in module root using first-char switch
bool parser_is_known_builtin_module(const char* name) {
    switch (name[0]) {
        case 'o':
            return strcmp(name, "os") == 0;        // os module
        case 's':
            return strcmp(name, "sys") == 0 ||     // sys module
                   strcmp(name, "string") == 0;    // string module
        case 'm':
            return strcmp(name, "math") == 0;      // math module
        case 't':
            return strcmp(name, "table") == 0;     // table module
        case 'r':
            return strcmp(name, "random") == 0 ||  // random module
                   strcmp(name, "regex") == 0;     // regex module
        case 'c':
            return strcmp(name, "csv") == 0 ||     // csv module
                   strcmp(name, "crypto") == 0;    // crypto module
        case 'j':
            return strcmp(name, "json") == 0;      // json module
        case 'x':
            return strcmp(name, "xml") == 0;       // xml module
        case 'b':
            return strcmp(name, "base") == 0;      // base module
        case 'z':
            return strcmp(name, "zip") == 0;       // zip module
        case 'd':
            return strcmp(name, "datetime") == 0;  // datetime module
        case 'n':
            return strcmp(name, "network") == 0;  // network module
        case 'u':
            return strcmp(name, "ui") == 0;        // ui module
        default:
            return false;                          // no builtin module matches
    }
}
