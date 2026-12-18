// QuadWarp -- the two arguments that never open a window: --help and --version.
#ifndef QW_CLI_H
#define QW_CLI_H

#ifndef QW_VERSION
#define QW_VERSION "dev"
#endif

// Prints the line for --help / --version (and exits 0) or reports an unknown option
// (exits 2). Returns true when the caller should exit with *code.
bool qwCliInfo(int argc, char** argv, int* code);

#endif
