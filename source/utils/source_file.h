// source/utils/source_file.h
// Reads source files for the parser, the one place it touches the file system
// https://github.com/is-nobody/sinter-language
// MIT license

#ifndef SOURCE_FILE_H
#define SOURCE_FILE_H

#include <stddef.h>

// reads a whole source file as null terminated text
// returns a malloc'd buffer (free it with free), or null if the file cannot be read
// out_length, when not null, receives the number of bytes before the terminator
char* source_file_read(const char* path, size_t* out_length);

#endif // SOURCE_FILE_H
