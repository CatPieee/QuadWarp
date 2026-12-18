// QuadWarp -- --help and --version, shared by all three front ends.
#include <cstdio>
#include <cstring>

#include "qw_cli.h"

bool qwCliInfo(int argc, char** argv, int* code) {
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        if (std::strcmp(a, "--version") == 0 || std::strcmp(a, "-v") == 0) {
            std::printf("QuadWarp %s\n", QW_VERSION);
            *code = 0;
            return true;
        }
        if (std::strcmp(a, "--help") == 0 || std::strcmp(a, "-h") == 0) {
            std::printf(
                "QuadWarp %s -- warp a photo by clicking four corners onto a rectangle\n"
                "\n"
                "usage: quadwarp [options] [image-or-folder ...]\n"
                "\n"
                "options:\n"
                "  -h, --help              show this text\n"
                "  -v, --version           show the version\n"
                "      --lang en|zh        interface language\n"
                "      --theme auto|light|dark\n"
                "      --detect <image>    print the detected corners and exit\n"
                "\n"
                "An image or a folder on the command line is opened on start; a folder\n"
                "begins a batch. Keys: 1-4 place or move a corner, Enter warps, R clears,\n"
                "Cmd/Ctrl+O opens, Cmd/Ctrl+V pastes, Cmd/Ctrl+N starts a new task.\n",
                QW_VERSION);
            *code = 0;
            return true;
        }
    }
    return false;
}
