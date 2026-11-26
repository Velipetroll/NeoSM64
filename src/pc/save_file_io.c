#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "save_file_io.h"
#include "platform.h"
#include "fs/fs.h"

#ifdef TARGET_WEB
#include <emscripten.h>
#endif

#define PC_SAVE_FILE_SIZE 512

int pc_save_file_exists(void) {
    return 1;
}

int pc_save_file_read(size_t offset, void *buffer, size_t nbytes) {
    uint8_t content[PC_SAVE_FILE_SIZE];
    int ret = -1;

    if (buffer == NULL || offset > PC_SAVE_FILE_SIZE || nbytes > PC_SAVE_FILE_SIZE - offset) {
        return -1;
    }

#ifdef TARGET_WEB
    if (EM_ASM_INT({
        var s = localStorage.sm64_save_file;
        if (s && s.length === 684) {
            try {
                var binary = atob(s);
                if (binary.length === 512) {
                    for (var i = 0; i < 512; i++) {
                        HEAPU8[$0 + i] = binary.charCodeAt(i);
                    }
                    return 1;
                }
            } catch (e) {
            }
        }
        return 0;
    }, content)) {
        memcpy(buffer, content + offset, nbytes);
        ret = 0;
    }
#else
    fs_file_t *fp = fs_open(SAVE_FILENAME);
    if (fp == NULL) {
        return -1;
    }
    if (fs_read(fp, content, PC_SAVE_FILE_SIZE) == PC_SAVE_FILE_SIZE) {
        memcpy(buffer, content + offset, nbytes);
        ret = 0;
    }
    fs_close(fp);
#endif
    return ret;
}

int pc_save_file_write(size_t offset, const void *buffer, size_t nbytes) {
    uint8_t content[PC_SAVE_FILE_SIZE] = { 0 };
    int ret;

    if (buffer == NULL || offset > PC_SAVE_FILE_SIZE || nbytes > PC_SAVE_FILE_SIZE - offset) {
        return -1;
    }

    if (offset != 0 || nbytes != PC_SAVE_FILE_SIZE) {
        pc_save_file_read(0, content, PC_SAVE_FILE_SIZE);
    }
    memcpy(content + offset, buffer, nbytes);

#ifdef TARGET_WEB
    EM_ASM({
        var str = "";
        for (var i = 0; i < 512; i++) {
            str += String.fromCharCode(HEAPU8[$0 + i]);
        }
        localStorage.sm64_save_file = btoa(str);
    }, content);
    ret = 0;
#else
    FILE *fp = fopen(fs_get_write_path(SAVE_FILENAME), "wb");
    if (fp == NULL) {
        return -1;
    }
    ret = fwrite(content, 1, PC_SAVE_FILE_SIZE, fp) == PC_SAVE_FILE_SIZE ? 0 : -1;
    fclose(fp);
#endif
    return ret;
}
